// MCEntityActor.cpp — vanilla-style PMC entity rendering for MCUnreal.
//
// Per-vertex pipeline (every step verified against decompiled MC 26.4 client,
// <java-source>/c264/net/minecraft/client/):
//   1. v_m = M_row * v_box — per-part chain in model units (1 unit = 1/16 block):
//      M_row = M_parent * T(pivot) * Rx(InitRotX) * Ry(InitRotY + headDelta*isHead) * Rz(InitRotZ)
//      (geom/ModelPart.java:164-173 translateAndRotate; root M_parent = S(ModelScale),
//      MeshTransformer scale — villager 0.9375).
//   2. v_m = Rx(Pitch) * v_m — global body pitch about the model origin. Vanilla applies xRot
//      per-part around the entity origin; model-origin rotation is the settled approximation
//      (quadruped origin y=0 sits mid-body, so pitch pivots around the body, not the feet).
//   3. v_b = v_m / 16 + (0, -1.501, 0) — ModelPart.Vertex /16 (geom/ModelPart.java:391-401);
//      LivingEntityRenderer.java:89 T(0,-1.501,0) drops the feet to y=0 (Steve check:
//      feet pos.y+0.001, head top pos.y+2.001).
//   4. v_s = (-v_b.x, -v_b.y, v_b.z) — LivingEntityRenderer.java:87 S(-1,-1,1), Java Y-down
//      to UE Y-up (also flips X; the R_Y below re-faces the model).
//   5. v_w = Ry(180 - Yaw) * v_s — LivingEntityRenderer.setupRotations R_Y(180-bodyRot) (:161).
//      MC yaw 0=south(+Z), 90=west(-X); verified: pig yaw 90 faces west.
//   6. v_w is model-space about the entity origin (the renderer chain's T(pos) lives on the
//      ACTOR transform instead: UpdatePose SetActorLocation(MCPos*100)), so UE local =
//      (v_w.x, -v_w.z, v_w.y) * 100 with NO MCPos subtraction. (Subtracting MCPos here made the
//      actor translation cancel exactly, piling every entity mesh at the UE world origin.)
// Head yaw: delta = wrap(HeadYaw - Yaw) applied as model-space Ry(delta) on rows whose PartId
// prefix (before the first '.' or '#') == "head" (pig head#0/#1, cow head#0/head#1/
// head.right_horn/head.left_horn; wolf real_head*/villager hat/nose/zombie hat inherit via
// parent "head"). Derivation: model fwd (0,0,-1) ->Ry(delta)-> (-sin delta,0,-cos delta)
// ->S(-1,-1,1)-> (sin delta,0,-cos delta) ->R_Y(180-yaw)-> (-sin(yaw+delta),0,cos(yaw+delta))
// = MC facing at yaw+delta. Check: Yaw=0, HeadYaw=90 -> head faces west.
//
// UV: exact ModelPart.Cube texel layout (geom/ModelPart.java:288-292: u22 = texU+d+2w at :290,
// u3 = texU+2d+w :291, u4 = texU+2d+2w :292), face polys :297-319, Polygon remap :359-364
// (us=vs=0). Normalization u/(TexW*ScaleU), v/(TexH*ScaleV) via CubeDefinition.bake (:71-89,
// xTexSize = texScaleX*texScale.u()) + LayerDefinition.bakeRoot (:19). UE V-flip:
// ImportBufferAsTexture2D samples V=0 at the BOTTOM row (Run-27, MCChunkActor.cpp:320-324),
// MC texel rows are top-down -> V = 1 - v/(TexH*ScaleV). Mirror flag already baked into the
// extractor data (minX/maxX swapped); runtime Mirror only affects winding (TwoSided -> ignored).
//
// Material (VIS2 JOB C): per-texture runtime UMaterial, MD_Surface / MSM_Unlit / TwoSided /
// BLEND_Masked clip 0.5, wired like the chunk's proven -game path (MCChunkActor.cpp MakeBlockMaterial,
// TEXA4 T2): a runtime UTexture2D created from Content/MCUnreal/Textures/entity/<name>.raw via
// MCCreateTextureFromBGRA (rows flipped so V=0 = image bottom row, matching NV = 1 - v/SV with
// top-down MC texel rows; bEotf=true -> SRGB=0 -> shader tex value = byte/255 raw sRGB, TF_Nearest /
// TMGS_NoMipmaps via MCApplyTexProps — vanilla GL_NEAREST entity skins). Material (VIS4 JOB B):
//   Emissive = pow(Mul(Tex.RGB, VertexColor.RGB), 2.2), BaseColor = Mul, OpacityMask = ComponentMask(Tex.A)
//   — the pow(2.2) round-trips the gamma-only tonemap so the screen shows the exact sRGB-byte product
//   (same rule as the chunk material; see MCChunkActor.cpp MakeBlockMaterial).
// Vertex colors (VIS4 JOB D): tint * vanilla entity face light * lightmap as plain sRGB fractions —
// entity.vsh:63 minecraft_mix_light(L0, L1, Normal, Color) x entity.fsh:53 lightMapColor; the hurt-time
// red flash (LivingEntityRenderer.java:280 overlay approximated as a linear multiply) is the tint.
// MSM_Unlit base pass adds ONLY EmissiveColor to final color (BasePassPixelShader.usf:1342-1356
// DiffuseColor=0, :1662 Emissive=GetMaterialEmissive, :1723 Color+=Emissive — Run-40).
#include "Entity/MCEntityActor.h"
#include "Render/MCLook.h"
#include "Entity/MCGpuModels.h"
#include "Net/MCPackAtlas.h"
#include "Gui/MCProfiler.h" // FMCZone
#include "World/MCPackItems.h"
#include "MCUnreal.h"
#include "Render/MCOutline.h"
#include "Gui/MCRichText.h"
#include "Render/MCHidden.h"
#include "Render/MCSectionGraph.h" // MCView_CullFrustum
#include "Entity/MCBabyDims.h"
#include "Util/MCLogThrottle.h" // PERF PENDING MERGE 2: ENT BAKEPROBE rate-limit
#include "Public/Generated/MCEntityModels.generated.h"
#include "Public/Generated/MCItemIcons.generated.h"
#include "World/MCItemModels.h"
#include "Entity/MCVisualCtx.h"
#include "Entity/MCVehicleVisual.h"
#include "Entity/MCObjectVisual.h"
#include "Entity/MCHangingVisual.h"
#include "Entity/MCDisplayVisual.h" // Q85: block/item/text displays (FMCDisplayVisual)
#include "Entity/MCCushionVisual.h" // Q136: cushion entity (FMCCushionVisual, CushionRenderer.java:31-47)
#include "Entity/MCFishingLine.h" // Q92: MCFishing_Emit, the bobber quad + the 16 line segments
#include "World/MCVaultItem.h" // Q93: MCOminousSpawner_Emit, the ominous item spawner cluster
#include "Entity/MCEntityShadow.h"
#include "Entity/MCFlatEntities.h"
#include "Entity/MCNameTagMesh.h"
#include "Entity/MCRiders.h"
#include "Entity/MCLeashLines.h"
#include "Entity/MCEyeHeight.h"    // Q485b: MCEntity_TypeEyeHeight — EntityTypes eye height table
#include "Entity/MCEntityDecals.h"
#include "Entity/MCEntityFlames.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Gui/MCHud.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCTooltip.h" // Q95: MCLang / MCLang_ItemName — entity type descriptions (EntityType.java:265-267) and item hover names
#include "Player/MCActions.h"
#include "Player/MCPhysics.h" // GMCPlayer: the own player's position when LeashHolder == JoinGamePlayerId
#include "Player/MCUnrealPlayerController.h" // GMCameraType: 0 = first person (MCUnrealPlayerController.h:22, MCPart_Magic.cpp:35 precedent)
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h" // MCSoundManager::Play: the lightning thunder/impact local sounds (LightningBolt.java:81-88)
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Net/MCServerPacks.h" // Q269: MCGMCPackTextureFind / FMCGPackTexture — pack textures/entity/** overrides
#include "ProceduralMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/Engine.h" // GEngine->GameViewport (MCFishingLine.cpp:5 precedent)
#include "Engine/GameViewportClient.h" // UGameViewportClient definition (Engine.h only forward-declares it, Engine.h:52); GetWorld/Viewport->GetSizeXY at MCEntityActor.cpp:371-381
#include "HAL/IConsoleManager.h" // mc.fov console variable (MCGuiDraw.cpp:7 precedent)
#include "Render/MCChunkActor.h"
#include "World/MCEnvironment.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Render/MCTextureUtil.h"
#include "World/MCWorldManager.h" // VIS4 JOB D: entity lightmap — sky/block light at the entity pos

// Q290 (defined in Entity/MCEntityStore.cpp): Entity.viewScale set every frame (LevelExtractor.java:262) + the per-type shouldRenderAtSqrDistance port.
void MCEntity_UpdateViewScale();
bool MCEntity_ShouldRenderAtSqrDistance(const FMCEntityRecord& R, const FString& ShortType, double DistanceSqr, int32 TickCount);

using namespace MCEntityModels; // FMCEntityModel / FMCEntityPart / GEntityModels

namespace
{
	// Shared CPU-side texel bakes + materials (one per texture name, created once per process).
	struct FEntTexBake
	{
		int32 W = 0;
		int32 H = 0;
		TArray<FColor> Px; // top-down rows, RGBA8 as written by Tools/build_entity_textures.py
	};
	TMap<FString, FEntTexBake> GEntityTexBakes;
	TMap<FString, TObjectPtr<UMaterialInterface>> GEntityMaterials;

	const FEntTexBake* GetEntityTexBake(const FString& TexName)
	{
		if (GEntityTexBakes.Contains(TexName)) return &GEntityTexBakes.FindChecked(TexName);
		// Q269: a pack picture of textures/entity/<name>.png wins over the generated .raw sidecar — vanilla loads
		// the skin through the resource stack (EntityTexture -> texture manager), so every pack overrides it.
		if (const FMCGPackTexture* OT = MCGMCPackTextureFind(TEXT("textures/entity/") + TexName + TEXT(".png")))
		{
			FEntTexBake B;
			B.W = OT->W; B.H = OT->H;
			if (B.W <= 0 || B.H <= 0 || OT->BGRA.Num() < B.W * B.H * 4) return nullptr;
			B.Px.SetNum(B.W * B.H);
			for (int32 i = 0; i < B.W * B.H; ++i) { const uint8* P = OT->BGRA.GetData() + i * 4; B.Px[i] = FColor(P[2], P[1], P[0], P[3]); } // FMCGPackTexture.BGRA is top-down B,G,R,A; FEntTexBake.Px is RGBA
			GEntityTexBakes.Add(TexName, MoveTemp(B));
			return &GEntityTexBakes.FindChecked(TexName);
		}
		const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("MCUnreal/Textures/entity"), TexName + TEXT(".raw"));
		TArray<uint8> Raw;
		if (!FFileHelper::LoadFileToArray(Raw, *Path) || Raw.Num() < 8)
		{
			UE_LOG(LogMCUnreal, Error, TEXT("ENT BAKE cannot read %s"), *Path);
			return nullptr;
		}
		FEntTexBake B;
		B.W = *(const int32*)Raw.GetData();
		B.H = *(const int32*)(Raw.GetData() + 4);
		if (B.W <= 0 || B.H <= 0 || Raw.Num() < 8 + B.W * B.H * 4)
		{
			UE_LOG(LogMCUnreal, Error, TEXT("ENT BAKE bad header %s (%dx%d, %d bytes)"), *Path, B.W, B.H, Raw.Num());
			return nullptr;
		}
		B.Px.SetNum(B.W * B.H);
		for (int32 i = 0; i < B.W * B.H; ++i)
		{
			const uint8* P = Raw.GetData() + 8 + i * 4;
			B.Px[i] = FColor(P[0], P[1], P[2], P[3]);
		}
		GEntityTexBakes.Add(TexName, MoveTemp(B));
		return &GEntityTexBakes.FindChecked(TexName);
	}

	// VIS2 JOB C: runtime UTexture2D per entity skin (VIS2 JOB C replaces the vertex-color texel
	// bake with real nearest-filtered texture sampling, exactly like the chunk atlas). Source is
	// the <name>.raw sidecar already parsed by GetEntityTexBake (every mob png has a raw; items
	// has raw only). BGRA conversion + row flip: the .raw rows are top-down MC texel order, the
	// mesher emits NV = 1 - v/SV (v top-down), and UE samples buffer row 0 at V=0 — so buffer row
	// r must hold image row H-1-r (same flip MCLoadBlockAtlas documents, MCTextureUtil.h:26-28).
	// bEotf=true: RGB bytes pre-decoded sRGB->linear on the CPU, SRGB=0, shader tex = byte/255
	// (matches the old EOTF'd VC bake byte-for-byte on screen via the unlit OETF).
	TMap<FString, TObjectPtr<UTexture2D>> GEntityTextures;

	UTexture2D* GetEntityTexture(const FString& TexName)
	{
		if (const TObjectPtr<UTexture2D>* Cached = GEntityTextures.Find(TexName))
		{
			if (IsValid(*Cached)) return *Cached;
			GEntityTextures.Remove(TexName); // WORLD GW1: transient-package texture was collected
		}
		const FEntTexBake* Bake = GetEntityTexBake(TexName);
		if (!Bake || Bake->W <= 0 || Bake->H <= 0) return nullptr;
		const int32 W = Bake->W, H = Bake->H;
		TArray<uint8> Flipped;
		Flipped.SetNumUninitialized(W * H * 4);
		for (int32 r = 0; r < H; ++r)
		{
			const FColor* SrcRow = &Bake->Px[(H - 1 - r) * W];
			uint8* Dst = Flipped.GetData() + r * W * 4;
			for (int32 c = 0; c < W; ++c)
			{
				const FColor& P = SrcRow[c];
				Dst[c * 4 + 0] = P.B;
				Dst[c * 4 + 1] = P.G;
				Dst[c * 4 + 2] = P.R;
				Dst[c * 4 + 3] = P.A;
			}
		}
		UTexture2D* Tex = MCCreateTextureFromBGRA(*TexName, MCVecTexPathFromCVar(),
			Flipped.GetData(), W, H, /*bEotf=*/true);
		if (Tex) Tex->AddToRoot(); // WORLD GW1 pattern: root the shared texture like the atlas
		GEntityTextures.Add(TexName, Tex);
		return Tex;
	}

	UMaterialInterface* GetEntityMaterial(const FString& TexName, UTexture2D* Tex)
	{
		if (const TObjectPtr<UMaterialInterface>* Cached = GEntityMaterials.Find(TexName))
		{
			if (IsValid(*Cached)) return *Cached;
			GEntityMaterials.Remove(TexName); // WORLD GW1: transient-package material was collected
		}
		UMaterialInterface* Mat = MCMakeWorldMaterial(*FString::Printf(TEXT("MC_EntityMat_%s"), *TexName), Tex, false, true);
		GEntityMaterials.Add(TexName, Mat);
		return Mat;
	}

	// Row-vector rotation matrices (UE FMatrix convention: v' = v * M).
	// UE 5.9 FMatrix stores M as a flat T M[4][4] (engine Math/Matrix.h:50),
	// so rows are assigned elementwise, not as FPlane rows.
	FMatrix McRotX(float Deg) // y' = y cos - z sin ; z' = y sin + z cos
	{
		const float Rad = FMath::DegreesToRadians(Deg);
		const float C = FMath::Cos(Rad), S = FMath::Sin(Rad);
		FMatrix M = FMatrix::Identity;
		M.M[1][1] = C;  M.M[1][2] = S;
		M.M[2][1] = -S; M.M[2][2] = C;
		return M;
	}
	FMatrix McRotY(float Deg) // x' = x cos + z sin ; z' = -x sin + z cos
	{
		const float Rad = FMath::DegreesToRadians(Deg);
		const float C = FMath::Cos(Rad), S = FMath::Sin(Rad);
		FMatrix M = FMatrix::Identity;
		M.M[0][0] = C;  M.M[0][2] = -S;
		M.M[2][0] = S;  M.M[2][2] = C;
		return M;
	}
	FMatrix McRotZ(float Deg) // x' = x cos - y sin ; y' = x sin + y cos
	{
		const float Rad = FMath::DegreesToRadians(Deg);
		const float C = FMath::Cos(Rad), S = FMath::Sin(Rad);
		FMatrix M = FMatrix::Identity;
		M.M[0][0] = C;  M.M[0][1] = S;
		M.M[1][0] = -S; M.M[1][1] = C;
		return M;
	}

	int32 FindPartIndex(const FMCEntityModel* Model, const FString& PartId)
	{
		for (uint32 i = 0; i < Model->PartCount; ++i)
		{
			if (PartId == Model->Parts[i].PartId) return (int32)i;
		}
		return INDEX_NONE;
	}

	// Head rows: PartId prefix before the first '.' or '#' == "head".
	bool IsHeadRow(const char* PartId)
	{
		const FString Id(PartId);
		int32 Cut = Id.Len();
		int32 Dot = INDEX_NONE;
		int32 Hash = INDEX_NONE;
		if (Id.FindChar(TEXT('.'), Dot)) Cut = FMath::Min(Cut, Dot);
		if (Id.FindChar(TEXT('#'), Hash)) Cut = FMath::Min(Cut, Hash);
		return Id.Left(Cut) == TEXT("head");
	}

	float MCWrapDegrees(float D)
	{
		D = FMath::Fmod(D, 360.0f);
		if (D > 180.0f) D -= 360.0f;
		if (D < -180.0f) D += 360.0f;
		return D;
	}

	// VIS4 JOB D — vanilla entity light, ported from the client jar
	// assets/minecraft/shaders/include/light.glsl + core/entity.vsh:56-64 and
	// com/mojang/blaze3d/platform/Lighting.java:17-18,54 (LEVEL entry):
	//   L0 = normalize(0.2, 1.0, -0.7), L1 = normalize(-0.2, 1.0, 0.7)   (MC world: x east, y UP, z south)
	//   accum = min(1, (max(0,dot(L0,n)) + max(0,dot(L1,n))) * 0.6 + 0.4)
	//   (MINECRAFT_LIGHT_POWER 0.6, MINECRAFT_AMBIENT_LIGHT 0.4, light.glsl:4-5,16-20)
	// entity.vsh bakes vertexColor = tint * accum with the per-face normal (ModelPart.java:327
	//
	// entity.fsh:98 color *= faceVertexColor then :53 color *= lightMapColor.
	// NMC = the face normal in MC world space after the same chain the vertices take
	// (part rotation -> pitch -> S(-1,-1,1) -> Ry(180-yaw)); see RebuildMesh.
	float McEntityFaceLight(const FVector& NMC)
	{
		const FVector L0 = FVector(0.2, 1.0, -0.7).GetSafeNormal();
		const FVector L1 = FVector(-0.2, 1.0, 0.7).GetSafeNormal();
		const float D0 = FMath::Max(0.0f, FVector::DotProduct(L0, NMC));
		const float D1 = FMath::Max(0.0f, FVector::DotProduct(L1, NMC));
		return FMath::Min(1.0f, (D0 + D1) * 0.6f + 0.4f);
	}

	// Light coordinates (block, sky) x 16 at the entity; the material samples the live lightmap with them.
	FVector2D McEntityLightCoords(const UWorld* World, const FVector& MCPos)
	{
		const UMCWorldManager* WM = World ? World->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM) return FVector2D(0, 240);
		const int32 X = FMath::FloorToInt32(MCPos.X), Y = FMath::FloorToInt32(MCPos.Y + 1.0), Z = FMath::FloorToInt32(MCPos.Z);
		return FVector2D(WM->GetBlockLight(X, Y, Z) * 16, FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(X, Y, Z) * 16 : 0);
	}
}

// Q269: the pack stack changed (ApplyPackTextures reaches it through MCGui_ReloadPackTextures) — drop the
// entity texel bakes, textures and materials; the next GetEntityTexBake/GetEntityTexture rebuilds them,
// picking up the textures/entity/** overrides of GMCServerPackTextures (or the .raw sidecars again when the
// pack map is empty, i.e. after popping every pack). External linkage: MCGuiDraw.cpp declares and calls it.
void MCEntity_ReloadPackTextures()
{
	GEntityTexBakes.Empty();
	GEntityTextures.Empty();
	GEntityMaterials.Empty();
}

// An entity that is not living: Entity's old and new position and rotation, and the class that draws the type.
struct FMCThingVisual
{
	TUniquePtr<FMCVehicleVisual> Vehicle; TUniquePtr<FMCObjectVisual> Object; TUniquePtr<FMCHangingVisual> Hanging; TUniquePtr<FMCDisplayVisual> Display; TUniquePtr<FMCCushionVisual> Cushion; bool bOrb = false, bFishing = false, bOminous = false; FString Type;
	FVector Pos = FVector::ZeroVector, PosO = FVector::ZeroVector; float Yaw = 0, YawO = 0, Pitch = 0, PitchO = 0, EyeHeight = 0, ShadowRadius = 0; int32 Age = 0, Sections = 0; bool bFirst = true;
	MCGpuModels::FKept Kept; uint32 KeptKey = 0; double KeptUntil = 0; TArray<FString> Glints; FVector BoxLo = FVector::ZeroVector, BoxHi = FVector::ZeroVector; uint32 BoxOf = 0; bool bBox = false; // item frames and paintings: Glints = its pictures that shine, Box = all that was built, blocks of the world

	static TSharedPtr<FMCThingVisual> Create(const FString& FullType)
	{
		const FString T = FullType.Replace(TEXT("minecraft:"), TEXT("")); TSharedPtr<FMCThingVisual> V = MakeShared<FMCThingVisual>(); V->Type = T;
		if (T == TEXT("fishing_bobber")) V->bFishing = true; // MCFishing_Emit draws the bobber quad itself (MCFishingLine.cpp:16-22); FMCObjectVisual::Handles also claims it (MCObjectVisual.cpp:18)
		else if (T == TEXT("ominous_item_spawner")) V->bOminous = true; // OminousItemSpawner.java:38 submit via MCOminousSpawner_Emit (MCVaultItem.cpp:95)
		else if (FMCDisplayVisual::Handles(T)) V->Display = MakeUnique<FMCDisplayVisual>(); // Q85: block/item/text displays
		else if (FMCVehicleVisual::Handles(T)) V->Vehicle = MakeUnique<FMCVehicleVisual>(); else if (FMCObjectVisual::Handles(T)) V->Object = MakeUnique<FMCObjectVisual>(); else if (FMCHangingVisual::Handles(T)) V->Hanging = MakeUnique<FMCHangingVisual>(); else if (FMCCushionVisual::Handles(T)) V->Cushion = MakeUnique<FMCCushionVisual>(); else if (T == TEXT("experience_orb")) V->bOrb = true; // lightning bolts: AMCWeatherActor draws them; Q136: cushion Handles == "cushion" (MCCushionVisual.cpp:5-8)
		else return nullptr;
		V->EyeHeight = V->Hanging ? 0.0f : T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")) ? 0.5625f : T.EndsWith(TEXT("arrow")) || T == TEXT("trident") ? 0.13f : T.EndsWith(TEXT("wind_charge")) ? 0.0f : T == TEXT("tnt") ? 0.15f : T == TEXT("leash_knot") ? 0.0625f : MCEntity_TypeEyeHeight(T); // EntityTypes: eyeHeight(...), else 0.85 of the height; Q485b MCEyeHeight.cpp table
		if (T == TEXT("falling_block")) V->EyeHeight = 0.98f; // FallingBlockRenderer lights it at the top of the box
		V->ShadowRadius = MCEntityShadow_Radius(T, false, 1.0f); return V;
	}
	void Tick(const FMCEntityRecord& R, const FMCPhysWorld& W)
	{
		PosO = Pos; YawO = Yaw; PitchO = Pitch; Pos = R.GetRenderPos(); Yaw = R.GetRenderYaw(); Pitch = R.GetRenderPitch(); if (bFirst) { PosO = Pos; YawO = Yaw; PitchO = Pitch; bFirst = false; } ++Age;
		while (Yaw - YawO < -180.0f) YawO -= 360.0f; while (Yaw - YawO >= 180.0f) YawO += 360.0f; while (Pitch - PitchO < -180.0f) PitchO -= 360.0f; while (Pitch - PitchO >= 180.0f) PitchO += 360.0f;
		if (Vehicle) Vehicle->Tick(R, &W); if (Display) Display->Tick(R); if (Object) { for (const uint8 E : R.Events) Object->Event(E); Object->Tick(R); }
	}
};

namespace
{
	const FMCPhysWorld& McWorldView()
	{
		static FMCPhysWorld W; if (!W.GetState)
		{
			W.GetState = [](int32 X, int32 Y, int32 Z) -> uint32 { const UMCConnection* C = MCSound_Connection(); return C ? C->GetBlockStateAt(X, Y, Z) : 0; };
			W.IsChunkLoaded = [](int32 CX, int32 CZ) { const UMCConnection* C = MCSound_Connection(); return C && C->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };
		}
		return W;
	}
}

// Q92 fishing hook: the owner's client-side swing + body yaw, replicated here because FMCLivingVisual's
// SwingTime/Attack/Body
// Same math as MCEntityRender.cpp:120-121, :126, :130, :146-152, :195, stepped once per game tick.
namespace
{
	struct FMCFishOwnerAnim
	{
		int32 SwingSeen = 0, SwingTime = 0, SwingDur = 6; float Attack = 0.0f, AttackO = 0.0f, Body = 0.0f, BodyO = 0.0f, YRot = 0.0f;
		FVector Pos = FVector::ZeroVector, PosO = FVector::ZeroVector; bool bSwinging = false, bFirst = true; int64 LastTick = -1;
		void Step(const FMCEntityRecord& R)
		{
			if (R.SwingSerial != SwingSeen) { SwingSeen = R.SwingSerial; if (!bSwinging || SwingTime > SwingDur / 2 || SwingTime <= 0) { if (!bSwinging || SwingDur != R.SwingTicks) Attack = 0.0f; SwingTime = 0; SwingDur = R.SwingTicks; bSwinging = true; } } // LivingEntity.SwingState, as in MCEntityRender.cpp
			AttackO = Attack; if (bSwinging) { if (SwingDur > 0) Attack = FMath::Min((float)SwingTime / SwingDur, 1.0f); if (SwingTime++ > SwingDur) { bSwinging = false; Attack = 0.0f; } } else Attack = 0.0f;
			PosO = Pos; Pos = R.GetRenderPos(); BodyO = Body; YRot = R.GetRenderYaw(); // :126 yBodyRotO = yBodyRot; yBodyRot = head yaw
			if (bFirst) { bFirst = false; PosO = Pos; Body = BodyO = YRot; } // :130 first Tick: body snaps to head yaw
			const FVector D = Pos - PosO; const double Flat = D.X * D.X + D.Z * D.Z;
			float Target = Body; // :148-151 LivingEntity.tick body easing, player branch (the hook owner is always a player)
			if (Flat > 0.0025000002f) { const float Walk = (float)FMath::RadiansToDegrees(FMath::Atan2(D.Z, D.X)) - 90.0f, Diff = FMath::Abs(MCWrapDegrees(YRot) - Walk); Target = Diff > 95.0f && Diff < 265.0f ? Walk - 180.0f : Walk; }
			if (Attack > 0.0f) Target = YRot;
			Body += MCWrapDegrees(Target - Body) * 0.3f; const float HD = MCWrapDegrees(YRot - Body); if (FMath::Abs(HD) > 50.0f) Body += HD - FMath::Sign(HD) * 50.0f;
		}
		void TickTo(const FMCEntityRecord& R) { const int64 GT = FMCEnvironment::Get().GetGameTime(); if (LastTick < 0) LastTick = GT - 1; while (LastTick < GT) { ++LastTick; Step(R); } } // step exactly once per game tick however many frames draw
		float Swing(float Pt) const { float D = Attack - AttackO; if (D < 0.0f) D += 1.0f; return AttackO + D * Pt; } // :195 getSwingAnimation
	};
	TMap<int32, FMCFishOwnerAnim> GFishOwner; // one per hook owner eid; the anim state is client-side (MCEntityRender.h:46-48)

	// getPlayerHandPos (FishingHookRenderer.java:70-94) with the synced record + replicated owner anim;
	// the generic maths is MCFishing_HandPos (MCLeashLines.cpp:187-214), same call shape as MCFishingLine.cpp:88-89.
	FVector MCFish_HandPos(const FMCEntityRecord& Owner, FMCFishOwnerAnim& Anim, bool bOwnFirstPerson, float Partial, float Fov)
	{
		// Eye height of the pose times Scale (Entity.java:3493-3496 pose -> refreshDimensions :3507-3512; Avatar.java:21-37):
		// crouching 1.27, falling flying / swimming / spin attack 0.4, else standing 1.62; getEyePosition :2038-2043.
		const FMCMetaValue* PoseV = Owner.Metadata.Find(MCKey::Entity::DATA_POSE); const int32 Pose = PoseV ? PoseV->IntVal : 0; // pose ordinal, MCEntityRender.cpp:54
		const float Eye = Pose == 5 ? 1.27f : (Pose == 1 || Pose == 3 || Pose == 4) ? 0.4f : 1.62f;
		FVector EyePos = FMath::Lerp(Anim.PosO, Anim.Pos, (double)Partial) + FVector(0, Eye * Owner.Scale(), 0); // getEyePosition(partialTicks); the own first person takes the camera itself below
		const bool bCrouching = Pose == 5; // FishingHookRenderer.java:90 owner.isCrouching()
		int32 MainArm = 1; if (const FMCMetaValue* HandV = Owner.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MAIN_HAND)) MainArm = HandV->IntVal; // Avatar.java:14,48 default RIGHT
		const bool bFishingRod = !Owner.Equip[0].IsEmpty() && Owner.Equip[0].ItemId == MCItemModels::IdOf(TEXT("fishing_rod"));
		const bool bRightArm = bFishingRod ? MainArm == 1 : MainArm != 1; // getHoldingArm (:66-68): rod in the main hand -> main arm
		FVector CamFwd(0, 0, 1), CamLeft(-1, 0, 0), CamUp(0, 1, 0); double AspectRatio = 16.0 / 9.0; // camera basis + aspect, MCFishingLine.cpp:71-86
		const UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
		if (const UWorld* ViewWorld = Viewport ? Viewport->GetWorld() : nullptr)
			if (const APlayerController* ViewPC = ViewWorld->GetFirstPlayerController())
				if (ViewPC->PlayerCameraManager)
				{
					const FRotator Rot = ViewPC->PlayerCameraManager->GetCameraRotation();
					const FVector F = Rot.Vector(), R = Rot.RotateVector(FVector(0, 1, 0)), U = Rot.RotateVector(FVector(0, 0, 1));
					if (bOwnFirstPerson) { const FVector C = ViewPC->PlayerCameraManager->GetCameraLocation() / 100.0; EyePos = FVector(C.X, C.Z, C.Y); }
					CamFwd = FVector(F.X, F.Z, F.Y); CamLeft = FVector(-R.X, -R.Z, -R.Y); CamUp = FVector(U.X, U.Z, U.Y);
				}
		if (Viewport && Viewport->Viewport) { const FVector2D VSize = Viewport->Viewport->GetSizeXY(); if (VSize.Y > 0.0) AspectRatio = VSize.X / VSize.Y; }
		const float Swing = Anim.Swing(Partial);
		// :144-146 swing2 = Mth.sin(Mth.sqrt(swing) * PI) is what getPlayerHandPos takes; the generic lerps BodyO/Body itself (:84).
		return MCFishing_HandPos(EyePos, Anim.BodyO, Anim.Body, Partial, bCrouching, bRightArm, bOwnFirstPerson, Fov, FMath::Sin(FMath::Sqrt(Swing) * UE_PI), Owner.Scale(), CamFwd, CamLeft, CamUp, 0.05f, AspectRatio);
	}
}

AMCEntityActor::AMCEntityActor()
{
	PrimaryActorTick.bCanEverTick = false;
	MeshComp = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("EntityMesh")); MeshComp->TranslucencySortPriority = -3; // before water and glass, as in Java
	RootComponent = MeshComp;
	MeshComp->SetCastShadow(false);
}

// P4 debug: log rebuilt mesh local bbox once per Init (scale/offset verification).
static bool bDebugMeshLog = false;
static FAutoConsoleVariableRef CVarDebugEntityMesh(
	TEXT("mc.debug.entitymesh"), bDebugMeshLog,
	TEXT("1 = log entity mesh local bbox on rebuild (P4 scale gate)."));

// P4 E1 bisect #3: one-shot per-actor render-state dump; mc.debug.matnull 1 also drops the
// runtime material so the section falls back to the engine default (opaque) material.
static bool bDebugEntityDiag = false;
static bool bDebugMatNull = false;
static FAutoConsoleVariableRef CVarDebugEntityDiag(
	TEXT("mc.debug.entitydiag"), bDebugEntityDiag,
	TEXT("1 = one-shot render-state dump per entity actor."));
static FAutoConsoleVariableRef CVarDebugMatNull(
	TEXT("mc.debug.matnull"), bDebugMatNull,
	TEXT("1 = null entity section material (default material fallback test)."));
static TSet<int32> bDiagDone;

// P4 MOBS variant cvars (TASK-MOBS): server entity metadata (villager profession, horse marking,
// slime size) arrives via SET_ENTITY_DATA / entity-data entries the synth path does not parse yet
// (see QWEN4-REPORT MOBS entry for the 3-line MCConnection.cpp hook). Cvar-driven remap instead.
static FString GEntVillagerProf;
static FAutoConsoleVariableRef CVarEntVillagerProf(
	TEXT("mc.ent.villagerprof"), GEntVillagerProf,
	TEXT("Villager profession variant: '' | farmer | librarian | priest | smith | butcher."));
static FString GEntHorseMark;
static FAutoConsoleVariableRef CVarEntHorseMark(
	TEXT("mc.ent.horsemark"), GEntHorseMark,
	TEXT("Horse marking texture variant: '' | white | blackdots | whitedots | whitefield."));
static int32 GEntSlimeSize = 1;
static FAutoConsoleVariableRef CVarEntSlimeSize(
	TEXT("mc.ent.slimesize"), GEntSlimeSize,
	TEXT("Slime size multiplier 1-3 (vanilla Slime size field scales the whole model)."));

// P4 MOBS MB3: actor-side ENT ANIM epsilon log for non-pig mobs. The P4F original
// (MCUnrealPlayerController.cpp TickEntities) is pig-only and Player/** is not owned this
// task; this mirror logs the identical QuadrupedModel.java:68-71 / HumanoidModel.java:222
// check (applied setupAnim leg xRot vs cos(pos*0.6662)*1.4*speed) once per 20Hz anim tick
// per actor while the cvar is 1.
static int32 GEntAnimLogMobs = 0;
static FAutoConsoleVariableRef CVarEntAnimLogMobs(
	TEXT("mc.ent.animlogmobs"), GEntAnimLogMobs,
	TEXT("1 = log ENT ANIM epsilon lines for non-pig mob actors at 20Hz (MB3)."));

bool AMCEntityActor::InitEntity(int32 InEid, const FString& InTypeName)
{
	Eid = InEid; ShortType = InTypeName; ShortType.RemoveFromStart(TEXT("minecraft:"));
	Visual = FMCLivingVisual::Create(InTypeName);
	if (Visual) return true;
	Thing = FMCThingVisual::Create(InTypeName); if (Thing) return true;
	FString Name = InTypeName;
	Name.RemoveFromStart(TEXT("minecraft:"));

	// P4 MOBS: villager profession variant — remap to the villager_<prof> model (geometry is the
	// villager body; texture is the profession robe composite baked by Tools/build_entity_textures.py).
	if (Name == TEXT("villager") && !GEntVillagerProf.IsEmpty())
	{
		Name = FString::Printf(TEXT("villager_%s"), *GEntVillagerProf);
	}

	const FMCEntityModel* Found = nullptr;
	for (uint32 i = 0; i < MCEntityModels::GEntityModelCount; ++i)
	{
		if (Name == MCEntityModels::GEntityModels[i]->ModelName)
		{
			Found = MCEntityModels::GEntityModels[i];
			break;
		}
	}
	if (!Found)
	{
		UE_LOG(LogMCUnreal, Log, TEXT("ENT MODEL none eid=%d type=%s (no extracted model; actor kept meshless)"),
			Eid, *Name);
		return false;
	}
	Model = Found;
	ModelName = FString(Found->ModelName);

	// Texture: the player model uses steve.png (TASK-P4 mc.debug.playermodel); everything else
	// uses <model>.png. Extractor: Tools/build_entity_textures.py (writes <name>.png verbatim
	// plus the <name>.raw RGBA sidecar the mesher bakes into vertex colors).
	FString TexName = (ModelName == TEXT("player")) ? TEXT("steve") : ModelName;
	// P4 MOBS: horse marking variant — texture-only swap (jar horse_markings_*.png are complete
	// 64x64 coats; the model stays "horse"). Marking enum arrives via SET_ENTITY_DATA (unparsed).
	if (ModelName == TEXT("horse") && !GEntHorseMark.IsEmpty())
	{
		TexName = FString::Printf(TEXT("horse_markings_%s"), *GEntHorseMark);
	}
	// VIS2 JOB C: real texture sampling (MCCreateTextureFromBGRA from the .raw sidecar) instead
	// of the P4-era vertex-color texel bake; the bake is still read for dims/logging only.
	const FEntTexBake* Bake = GetEntityTexBake(TexName);
	UTexture2D* Tex = GetEntityTexture(TexName);
	UMaterialInterface* Mat = (Tex && MeshComp) ? GetEntityMaterial(TexName, Tex) : nullptr;
	if (Mat && MeshComp)
	{
		MeshComp->SetMaterial(0, MCLook_For(Mat, true));
	}
	// P4 debug: which texture + material is actually bound to this actor.
	UE_LOG(LogMCUnreal, Log, TEXT("ENT BIND eid=%d texname=%s raw=%dx%d tex=%s mat=%s"),
		Eid, *TexName, Bake ? Bake->W : 0, Bake ? Bake->H : 0,
		Tex ? *Tex->GetName() : TEXT("null"), Mat ? *Mat->GetName() : TEXT("null"));

	// Resolve the parent chain + head flags once. All 11 extracted models resolve ParentId by
	// exact PartId match (cow horns are root rows with the head pose baked in by the extractor;
	// wolf real_head parents "head"; villager hat_rim parents "hat"; chicken beak parents "head").
	ParentIndices.SetNum(Found->PartCount);
	HeadFlags.SetNum(Found->PartCount);
	for (uint32 i = 0; i < Found->PartCount; ++i)
	{
		HeadFlags[i] = IsHeadRow(Found->Parts[i].PartId) ? 1 : 0;
		const char* ParentId = Found->Parts[i].ParentId;
		ParentIndices[i] = (ParentId[0] == '\0') ? INDEX_NONE : FindPartIndex(Found, FString(ParentId));
		if (ParentIndices[i] == INDEX_NONE && ParentId[0] != '\0')
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("ENT MODEL %s: part %s parent '%s' unresolved -> root"),
				*ModelName, *FString(Found->Parts[i].PartId), *FString(ParentId));
		}
	}
	UE_LOG(LogMCUnreal, Log, TEXT("ENT MODEL init eid=%d type=%s tex=%s parts=%u"),
		Eid, *Name, *TexName, Found->PartCount);
	return true;
}

#include "Entity/MCEntityMotion.h"
#include "Entity/MCBabyDims.h"
FMCEntityFluid MCEntity_Fluid(const FMCEntityRecord& R) // Entity.isInWater / isInLava / isUnderWater of the client copy
{
	const FVector2f Size = MCEntity_Box(R); const FVector P = R.GetRenderPos(); FMCMotionFluid W, L; const float EyeH = MCEntity_EyeHeight(R); FMCEntityFluid F; F.SurfaceY = FMath::FloorToDouble(P.Y); // no water block: the block of the entity, whose fluid is empty
	const FMCEntityRecord* V = nullptr; if (R.Vehicle) if (const UMCConnection* C = MCSound_Connection()) V = C->EntityStore.Find(R.Vehicle);
	if (V && (V->TypeName.EndsWith(TEXT("boat")) || V->TypeName.EndsWith(TEXT("raft"))) && !MCEntity_Fluid(*V).bUnderWater) // AbstractBoat.modifyPassengerFluidInteractionBox (:802-814): only what rises above the boat
	{
		const double Top = V->GetRenderPos().Y + MCEntity_Box(*V).Y; const FVector Half(Size.X * 0.5, 0.0, Size.X * 0.5), M(0.001); FBox3d B(P - Half + M, P + FVector(Half.X, Size.Y, Half.Z) - M); if (Top >= B.Max.Y) return F;
		B.Min.Y = FMath::Max(B.Min.Y, Top); MCMotion_FluidsInBox(McWorldView(), B, P.Y, P + FVector(0.0, EyeH, 0.0), W, L);
	}
	else MCMotion_UpdateFluids(McWorldView(), P, Size.X, Size.Y, W, L, EyeH);
	if (W.bPresent) F.SurfaceY = W.SurfaceY; F.bInWater = W.bPresent; F.bInLava = L.bPresent; F.bUnderWater = W.bEyesInside; F.WaterHeight = (float)W.Height; return F;
}

void AMCEntityActor::TickVisual(const FMCEntityRecord& R) { if (Visual) Visual->Tick(R); else if (Thing) Thing->Tick(R, McWorldView()); }

void AMCEntityActor::Shadow(const FVector& At, float Radius, float Strength, FMCItemMeshes& Out) const
{
	if (GMCOptions.Get(TEXT("entityShadows")) < 0.5 || MCLook_On()) return; // the realistic look has real shadows
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr; const UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (Radius <= 0.0f || !WM || !PC || !PC->PlayerCameraManager) return;
	const FVector C = PC->PlayerCameraManager->GetCameraLocation() / 100.0; const bool bSky = FMCEnvironment::Get().HasSkyLight(); TArray<FMCShadowQuad> Q;
	MCEntityShadow_Build(At, Radius, Strength, FVector::DistSquared(FVector(C.X, C.Z, C.Y), At), McWorldView().GetState, [&](int32 X, int32 Y, int32 Z) { return FMath::Max((int32)WM->GetBlockLight(X, Y, Z), bSky ? (int32)WM->GetSkyLight(X, Y, Z) : 0); }, Q);
	if (!Q.Num()) return; FMCModelMesh& M = Out.FindOrAdd(TEXT("misc/shadow|a"));
	for (FMCShadowQuad& S : Q)
	{
		// The shadow texture is clamped at its edge, which is clear: only the part of the quad inside 0..1 shows.
		FVector2D Lo = S.UV[0], Hi = S.UV[0]; FVector PLo = S.P[0], PHi = S.P[0]; for (int32 i = 1; i < 4; ++i) { Lo = FVector2D::Min(Lo, S.UV[i]); Hi = FVector2D::Max(Hi, S.UV[i]); }
		if (Hi.X <= 0 || Hi.Y <= 0 || Lo.X >= 1 || Lo.Y >= 1 || Hi.X <= Lo.X || Hi.Y <= Lo.Y) continue;
		const FVector2D U0 = S.UV[0]; const FVector P0 = S.P[0]; double DX = 0, DZ = 0; for (int32 i = 1; i < 4; ++i) { if (S.UV[i].X != U0.X) DX = (S.P[i].X - P0.X) / (S.UV[i].X - U0.X); if (S.UV[i].Y != U0.Y) DZ = (S.P[i].Z - P0.Z) / (S.UV[i].Y - U0.Y); }
		for (int32 i = 0; i < 4; ++i) { S.UV[i].X = FMath::Clamp(S.UV[i].X, 0.0, 1.0); S.UV[i].Y = FMath::Clamp(S.UV[i].Y, 0.0, 1.0); S.P[i] = FVector(P0.X + (S.UV[i].X - U0.X) * DX, P0.Y + 0.004, P0.Z + (S.UV[i].Y - U0.Y) * DZ); }
		MCVis_Quad(M, S.P, S.UV, FVector(0, 1, 0), FColor(255, 255, 255, (uint8)(FMath::Clamp(S.Alpha, 0.0f, 1.0f) * 255.0f)), FVector2D(240, 240), false);
	}
}

// Q278: per-entity flame component. In Java the flames are NOT part of the glow outline: submitFlame goes to the
// solid phase (SubmitNodeCollection.java:225-227) while only submitModel geometry feeds the outline phase (:260-266,
// with the outlineColor from EntityRenderer.java:241-242). MCOutline_Set marks the whole MeshComp (McOutlineOf below),
// so the fire quads get their own attached component. The header is not in this card's WRITE list: a file-static map keyed by Eid.
static TMap<int32, TWeakObjectPtr<UProceduralMeshComponent>> GMCFlameComps;

static UProceduralMeshComponent* MCFlame_Comp(int32 Eid, UPrimitiveComponent* Owner, bool bCreate)
{
	if (!bCreate) { const TWeakObjectPtr<UProceduralMeshComponent>* Have = GMCFlameComps.Find(Eid); return Have ? Have->Get() : nullptr; }
	TWeakObjectPtr<UProceduralMeshComponent>& Slot = GMCFlameComps.FindOrAdd(Eid);
	UProceduralMeshComponent* C = Slot.Get();
	if (!C && bCreate && Owner) // created on first use like MaskComp (DrawThing) and LeashComp (DrawLeash)
	{
		C = NewObject<UProceduralMeshComponent>(Owner->GetOwner());
		C->SetupAttachment(Owner); C->SetCastShadow(false); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->RegisterComponent();
		Slot = C;
	}
	return C;
}

static UProceduralMeshComponent* MCFlame_Find(int32 Eid) { return MCFlame_Comp(Eid, nullptr, false); }

// Q278: the fire quads upload to the flame component; at most two sections, fire_0 and fire_1 (FlameFeatureRenderer.java:21-22, :45).
static void MCFlame_Upload(int32 Eid, UPrimitiveComponent* Owner, const FMCItemMeshes& FM)
{
	if (UProceduralMeshComponent* C = MCFlame_Comp(Eid, Owner, FM.Num() > 0)) MCItemModels::Upload(C, FM, 2);
}

// Q278 Visual path: FMCLivingVisual::Render uploads the fire quads into MeshComp with the body (MCEntityRender.cpp:566-575);
// move them to FlameComp so the glow stencil never covers the fire. The fire sections of MeshComp are the ones whose material
// is a fire texture (Upload assigns one material per texture key, MCItemModels.cpp:106-116, pointers cached MCModelDraw.cpp:65-72).
static void MCFlame_Split(AMCEntityActor* A, int32 Eid, UProceduralMeshComponent* MeshComp, const FVector& At)
{
	const UMCConnection* Conn = MCSound_Connection(); const FMCEntityRecord* R = Conn ? Conn->EntityStore.Find(Eid) : nullptr; if (!R || !MeshComp) return;
	FMCVisualCtx FX; FX.R = R; FX.Type = R->TypeName; FX.Type.RemoveFromStart(TEXT("minecraft:")); FX.At = At; // the ctx header of MCEntityRender.cpp:568; At in MC block units (SetActorLocation in DrawFrame)
	FMCItemMeshes FM;
	const APlayerController* PC = A->GetWorld() ? A->GetWorld()->GetFirstPlayerController() : nullptr;
	if (MCFlame_Display(FX) && PC && PC->PlayerCameraManager) // the EntityRenderDispatcher.java:167-168 gate of MCEntityRender.cpp:566
	{
		UMaterialInterface* const F0 = MCWorldTextureMaterial(TEXT("block/fire_0"), false); UMaterialInterface* const F1 = MCWorldTextureMaterial(TEXT("block/fire_1"), false);
		const int32 N = MeshComp->GetNumSections(); for (int32 i = 0; i < N; ++i) { const UMaterialInterface* Mat = MeshComp->GetMaterial(i); if (Mat && (Mat == F0 || Mat == F1)) MeshComp->ClearMeshSection(i); }
		const FVector2f Box = MCEntity_Box(*R); // state.boundingBoxWidth/Height = getBbWidth/getBbHeight (EntityRenderer.java:169-170)
		MCFlame_Emit(FX, Box.X, Box.Y, PC->PlayerCameraManager->GetCameraRotation().Yaw - 90.0f, FM); // MC camera yaw = UE yaw - 90 (MCEntityRender.cpp:572)
	}
	MCFlame_Upload(Eid, MeshComp, FM);
}

void AMCEntityActor::DrawThing(float Pt)
{
	FMCThingVisual& T = *Thing; const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr; const UMCConnection* Conn = MCSound_Connection(); if (T.bFirst || !PC || !PC->PlayerCameraManager || !Conn) return;
	FMCVisualCtx X; X.R = Conn->EntityStore.Find(Eid); if (!X.R) return;
	X.Type = T.Type; X.At = T.PosO + (T.Pos - T.PosO) * Pt; X.YRot = T.YawO + (T.Yaw - T.YawO) * Pt; X.XRot = T.PitchO + (T.Pitch - T.PitchO) * Pt; X.Age = T.Age + Pt; X.Partial = Pt; X.World = &McWorldView(); if (T.Hanging) X.At = T.Hanging->Position(*X.R);
	if (FMCMinecartStep Cart; T.Vehicle && Conn->EntityStore.CartAt(*X.R, Pt, Cart)) { X.At = Cart.Pos; X.YRot = Cart.YRot; X.XRot = Cart.XRot; }
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation() / 100.0; const FRotator Rot = PC->PlayerCameraManager->GetCameraRotation(); X.CameraPos = FVector(Cam.X, Cam.Z, Cam.Y);
	X.Camera = FQuat(FVector(0, 1, 0), UE_DOUBLE_PI - FMath::DegreesToRadians(Rot.Yaw - 90.0)) * FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Rot.Pitch));
	SetActorLocation(FVector(X.At.X, X.At.Z, X.At.Y) * 100.0);
	X.Light = McEntityLightCoords(GetWorld(), X.At + FVector(0, T.EyeHeight - 1.0, 0));
	if (MCFlame_IsBurning(X)) X.Light.X = 240.0; // EntityRenderer.java:58-60 getBlockLightLevel: a burning entity's block light is 15 (240 = 15 x 16)
	if (T.Hanging) // hangs there and does not change: hundreds of them, each built anew for every picture, took three quarters of the time on a server full of maps (2026-12-28). Built again when something about it changes, and twice a second in any case (a map that has arrived, the light beside a painting)
	{
		uint32 K = HashCombineFast(HashCombineFast(X.R->MetaSerial, GetTypeHash(X.At)), GetTypeHash(X.Light)); K = HashCombineFast(HashCombineFast(K, (uint32)MCLook_Version() * 4 + (MCGpuModels::On() ? 2 : 0) + (MeshComp->bRenderCustomDepth ? 1 : 0)), HashCombineFast((uint32)MCPacks_Version(), GetTypeHash(MeshComp->GetVisibleFlag())));
		const double Now = FPlatformTime::Seconds(); bool bShines = true; if (K == T.KeptKey) for (const FString& G : T.Glints) bShines &= MCItemModels::AskGlint(G); if (K == T.KeptKey && Now < T.KeptUntil && bShines && MCGpuModels::Play(T.Kept, GetActorLocation())) { FMCZone Zt(TEXT("nameTag")); DrawNameTag(*X.R, X.At, X.YRot); return; }
		T.KeptKey = K; T.KeptUntil = Now + 0.45 + (Eid & 15) * 0.01;
	}
	FMCZone Zb(TEXT("build"));
	FMCItemMeshes M;
	if (T.Vehicle) T.Vehicle->Emit(X, M);
	else if (T.Display) T.Display->Emit(X, M); // Q85: DisplayRenderer submit (MCDisplayVisual.h:43)
	else if (T.bOminous) MCOminousSpawner_Emit(X, M); // Q93: OminousItemSpawner.java:38-49 via MCVaultItem.cpp:95
	else if (T.bFishing)
	{
		// The owner is the ADD_ENTITY object data (the hook's owner id); the own player's record is Conn->Self (MCConnection.cpp:2953 precedent).
		const bool bSelf = X.R->ObjectData == Conn->JoinGamePlayerId;
		const FMCEntityRecord* Own = bSelf ? &Conn->Self : Conn->EntityStore.Find(X.R->ObjectData);
		FVector HandPos = X.At + FVector(0, 0.25, 0); // owner == null: lineOriginOffset = Vec3.ZERO (FishingHookRenderer.java:141-142), offset 0 from the :146-148 anchor
		if (Own)
		{
			FMCFishOwnerAnim& Anim = GFishOwner.FindOrAdd(X.R->ObjectData); Anim.TickTo(*Own);
			const IConsoleVariable* FovCv = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.fov")); // options.fov (:73), the cvar's default is 70 (MCUnrealPlayerController.cpp:102)
			HandPos = MCFish_HandPos(*Own, Anim, bSelf && GMCameraType == 0, Pt, FovCv ? FovCv->GetFloat() : 70.0f);
		}
		MCFishing_Emit(X, HandPos, M); // the bobber quad + the 16 line segments (MCFishingLine.h:15)
	}
	else if (T.Object) T.Object->Emit(X, M); else if (T.Hanging) T.Hanging->Emit(X, M);
	else if (T.Cushion) T.Cushion->Emit(X, M); // Q136: CushionRenderer.java:31-47 submit (MCCushionVisual.cpp:10)
	else // ExperienceOrbRenderer
	{
		static const int32 Steps[] = { 3, 7, 17, 37, 73, 149, 307, 617, 1237, 2477 }; const int32 V = X.Int(MCKey::ExperienceOrb::DATA_VALUE); int32 Icon = 0; for (const int32 S : Steps) if (V >= S) ++Icon;
		TArray<FMCFlatQuad> Q; int32 Boost = 0; MCOrb_Build(Icon, X.Age, X.Camera, Q, Boost); FMCModelMesh& O = M.FindOrAdd(TEXT("mob/experience/experience_orb|a"));
		for (const FMCFlatQuad& F : Q) MCVis_Quad(O, F.P, F.UV, F.N, FColor((uint8)(F.Color >> 16), (uint8)(F.Color >> 8), (uint8)F.Color, (uint8)(F.Color >> 24)), FVector2D(FMath::Min(X.Light.X + Boost * 16, 240.0), X.Light.Y), true);
	}
	Shadow(X.At, T.ShadowRadius, T.bOrb ? 0.75f : 1.0f, M);
	FMCItemMeshes FM; // Q278: the fire quads go to their own component, out of MeshComp's glow stencil (Java: flames are solid-phase submits, SubmitNodeCollection.java:225-227; only submitModel feeds the outline phase :260-266)
	if (MCFlame_Display(X)) // EntityRenderDispatcher.java:167-168: submitFlame when renderState.displayFireAnimation
	{
		const FVector2f Box = MCEntity_Box(*X.R); // state.boundingBoxWidth/Height = getBbWidth/getBbHeight (EntityRenderer.java:169-170)
		MCFlame_Emit(X, Box.X, Box.Y, Rot.Yaw - 90.0f, FM); // MC camera yaw = UE yaw - 90 (the X.Camera header :484)
	}
	if (T.Hanging)
	{
		static const TSet<int32> Turning = { MCItemModels::IdOf(TEXT("clock")), MCItemModels::IdOf(TEXT("compass")), MCItemModels::IdOf(TEXT("recovery_compass")) }; const FMCMetaValue* It = X.R->Metadata.Find(MCKey::ItemFrame::DATA_ITEM);
		bool bStill = !FM.Num() && !(It && It->ItemCount > 0 && Turning.Contains(It->ItemId)); T.Glints.Reset(); for (const auto& KV : M) if (KV.Key.StartsWith(TEXT("glint/"))) { bStill &= MCItemModels::AskGlint(KV.Key); T.Glints.Add(KV.Key); } else bStill &= !KV.Key.EndsWith(TEXT("|g")); // the glint moves in its picture (MCItemModels::TickGlint), the mesh stands still
		FBox B(ForceInit); for (const auto& KV : M) for (const FVector& P : KV.Value.P) B += P; T.bBox = B.IsValid != 0; T.BoxLo = X.At + FVector(B.Min.X, B.Min.Z, B.Min.Y) / 100.0; T.BoxHi = X.At + FVector(B.Max.X, B.Max.Z, B.Max.Y) / 100.0; T.BoxOf = X.R->MetaSerial;
		MCGpuModels::Keep(&T.Kept); T.Kept.bGood = bStill;
	}
	FMCZone Zu(TEXT("upload")); const FVector Here = GetActorLocation(); T.Sections = MCItemModels::Upload(MeshComp, M, T.Sections, 0, MCGpuModels::On() && !MeshComp->bRenderCustomDepth ? &Here : nullptr); MCGpuModels::Keep(nullptr);
	MCFlame_Upload(Eid, MeshComp, FM);
	if (T.Vehicle && T.Vehicle->WaterPatch)
	{
		if (!MaskComp) { MaskComp = NewObject<UProceduralMeshComponent>(this); MaskComp->SetupAttachment(MeshComp); MaskComp->SetCastShadow(false); MaskComp->SetCollisionEnabled(ECollisionEnabled::NoCollision); MaskComp->bRenderInMainPass = false; MaskComp->bRenderInDepthPass = false; MaskComp->bRenderCustomDepth = true; MaskComp->CustomDepthStencilValue = 1; MaskComp->RegisterComponent(); }
		FMCModelMesh K; T.Vehicle->EmitWaterMask(X, K); if (!K.P.Num()) MaskComp->ClearAllMeshSections(); else { MaskComp->CreateMeshSection(0, K.P, K.T, K.N, K.UV, K.C, TArray<FProcMeshTangent>(), false); MaskComp->SetMaterial(0, MCWorldTextureMaterial(TEXT("mob/") + T.Vehicle->Texture, false)); }
	}
	DrawNameTag(*X.R, X.At, X.YRot); DrawLeash(*X.R, X.At, X.YRot, Pt); // Q54c: tag + leash at the interpolated position of this frame
}

// Q54c/Q95: name tag on the extra TagComp for every entity. Show gates by renderer class:
// LivingEntityRenderer.shouldShowName:208,225 + teams for living; ItemFrameRenderer:105-111 for frames
// (framed item's hover name, only while looked at); ArmorStandRenderer:80-82 drops the crosshair clause;
// base EntityRenderer.shouldShowName:113-115 + the 64-block extractNameTags gate :247,254 for the rest.
// Text: getDisplayName — profile name, custom name, the dropped item's name for item entities
// (ItemEntity.java:351-355), or the translatable type name (Entity.getName:3058-3062), all with the team's
// prefix/suffix/colour (PlayerTeam.formatNameForTeam, Entity.java:3406-3408). Mannequins get the description
// line instead of the scoreboard (ClientMannequin.java:79-81).
void AMCEntityActor::DrawNameTag(const FMCEntityRecord& R, const FVector& At, float YRot)
{
	if (Thing && Thing->Hanging && GMCHud.TargetEid != Eid) { if (TagComp && TagComp->GetNumSections()) TagComp->ClearAllMeshSections(); return; } // a frame shows its name only under the crosshair: hundreds of them asked for camera and light in every picture
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation() / 100.0;
	const FRotator Rot = PC->PlayerCameraManager->GetCameraRotation();
	FMCVisualCtx X; // same camera header DrawThing builds (MCEntityActor.cpp:478-479)
	X.R = &R; X.Type = R.TypeName; X.Type.RemoveFromStart(TEXT("minecraft:"));
	X.At = At; X.YRot = YRot;
	X.CameraPos = FVector(Cam.X, Cam.Z, Cam.Y);
	X.Camera = FQuat(FVector(0, 1, 0), UE_DOUBLE_PI - FMath::DegreesToRadians(Rot.Yaw - 90.0)) * FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Rot.Pitch));
	X.Light = McEntityLightCoords(GetWorld(), At);
	const FMCMetaValue* VName = R.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME);        // Entity.java:269, present == hasCustomName (:3422)
	const FMCMetaValue* VVis = R.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME_VISIBLE); // Entity.java:272 BOOLEAN -> IntVal
	const FMCMetaValue* VFlags = R.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID);
	const bool bIsPlayer = R.TypeName.EndsWith(TEXT("player")); // Player.java:1614-1616 shouldShowName true
	// Invisible bit 0x20 of the shared flags (MCConnection.cpp:2869 precedent); crosshairPickEntity is not synched -> false.
	const FMCTabList::FEntry* Prof = bIsPlayer ? GMCHud.Tab.Known(R.Uuid) : nullptr; // the player list carries the profile names
	const FString Holder = Prof ? Prof->Name : R.Uuid.ToString(EGuidFormats::DigitsWithHyphensLower); // getScoreboardName
	const bool bDiscrete = X.Int(MCKey::Entity::DATA_POSE) == 5, bInvis = VFlags && (VFlags->IntVal & 0x20) != 0; const UMCConnection* Conn = MCSound_Connection();
	// Q95: gate family by renderer class. Living entities keep the LivingEntityRenderer gates; frames use
	// ItemFrameRenderer.shouldShowName (:105-107); everything else (items, boats, minecarts, arrows,
	// falling blocks) uses the base EntityRenderer.shouldShowName (:113-115) — no team/vehicle/invisible/discrete clauses.
	const bool bLiving = R.IsLiving(); // FMCEntityStore.h:119
	const bool bFrame = X.Type == TEXT("item_frame") || X.Type == TEXT("glow_item_frame");
	const bool bArmorStand = X.Type == TEXT("armor_stand");
	bool bNoTag = false, bSeen = !bInvis;
	if (bFrame) bNoTag = GMCHud.bHidden; // ItemFrameRenderer.java:106 — the frame's only hide gate
	else if (bArmorStand) bSeen = true; // ArmorStandRenderer.shouldShowName:80-82 = isCustomNameVisible() only: no hud, team, vehicle, invisible or discrete cull gate
	else if (bLiving)
	{
		bNoTag = GMCHud.bHidden || R.Passengers.Num() > 0 || (bDiscrete && FVector::DistSquared(X.CameraPos, At) >= 1024.0); // LivingEntityRenderer.shouldShowName:208,225
		if (const FMCPlayerTeam* Team = GMCHud.Score.TeamOf(Holder); Team && Conn)
		{
			const FMCPlayerTeam* Mine = GMCHud.Score.TeamOf(Conn->GetUsername()); const bool bAllied = Mine == Team;
			if (bInvis && bAllied && Team->bSeeFriendlyInvisibles) bSeen = true; // Entity.isInvisibleTo (Entity.java:2842-2848)
			bNoTag = (bDiscrete && FVector::DistSquared(X.CameraPos, At) >= 1024.0) || Team->NameTagVisibility == 1 || (Mine && Team->NameTagVisibility == 2 && !bAllied) || (Mine && Team->NameTagVisibility == 3 && bAllied); // :209-223
		}
	}
	else bSeen = true; // the base EntityRenderer.shouldShowName:113-115 (boats, items, minecarts, arrows, falling blocks) has no invisibility clause — only LivingEntityRenderer adds it (:208,225)
	// ArmorStandRenderer.java:80-82 replaces the base expression with isCustomNameVisible() only — drops the crosshair clause.
	const bool bCross = GMCHud.TargetEid == Eid && X.Type != TEXT("armor_stand");
	const double Dist2 = FVector::DistSquared(X.CameraPos, At); // FVector::DistSquared returns T = double (Vector.h:1042)
	// LivingEntityRenderer.extractNameTags (:301-305): living entities gate on the synced attributes name_tag_distance
	// (id 27, default 64.0, Attributes.java:80-82) and below_name_distance (id 6, default 10.0, :22-24); everything
	// else keeps the fixed EntityRenderer.extractNameTags distances 64.0 / 10.0 (EntityRenderer.java:247), compared
	// squared (:254,261). The attribute values ride in FMCEntityRecord::Attr (MCEntityStore.h:89-90, MCConnection.cpp:2751).
	const double TagDist = bLiving ? R.AttrOr(27, 64.0) : 64.0;
	const double BelowDist = bLiving ? R.AttrOr(6, 10.0) : 10.0;
	// Frames show the name only while looked at and only for a RENAMED item (ItemFrameRenderer.java:106-107 getCustomName() != null).
	// Q156: the framed stack's custom_name rides in the ITEM_STACK metadata (MCEntityStore.cpp case 7 -> V.Str).
	const FMCMetaValue* VFrameStack = bFrame ? R.Metadata.Find(MCKey::ItemFrame::DATA_ITEM) : nullptr;
	const bool bFrameNamed = VFrameStack && !VFrameStack->Str.IsEmpty();
	const bool bShow = bFrame
		? bFrameNamed && !GMCHud.bHidden && GMCHud.TargetEid == Eid && Dist2 < 4096.0 // Mth.square(64.0): frames are non-living, the fixed EntityRenderer.extractNameTags distance (EntityRenderer.java:247,254)
		: !bNoTag && MCNameTag_Shows(VName && VName->Rich, VVis && VVis->IntVal != 0, bIsPlayer, bDiscrete, !bSeen, bCross, Dist2, TagDist * TagDist);
	// extractNameTags gates the name and the score line independently inside shouldShowName (EntityRenderer.java:253-266):
	// nameTag needs distance < nameTagDistance², scoreText only distance < belowNameDistance². The synced attributes can make
	// name_tag_distance smaller than below_name_distance (LivingEntityRenderer.java:301-305), then only the score line shows.
	const bool bShowScore = bFrame
		? bFrameNamed && !GMCHud.bHidden && GMCHud.TargetEid == Eid // the 4096 name gate is implied: the fixed score distance is 10² (EntityRenderer.java:247,261)
		: !bNoTag && MCNameTag_Shows(VName && VName->Rich, VVis && VVis->IntVal != 0, bIsPlayer, bDiscrete, !bSeen, bCross, Dist2, TNumericLimits<double>::Max());
	if (!bShow && !bShowScore)
	{
		if (TagComp) TagComp->ClearAllMeshSections();
		return;
	}
	FMCRichText Name;
	if (bShow) // state.nameTag stays null beyond the name distance gate, only the score line is submitted then (EntityRenderer.java:255-256,264)
	{
		if (bFrame)
		{
			// getNameTag = entity.getItem().getHoverName() (ItemFrameRenderer.java:109-111), ItemFrame DATA_ITEM key 9 (MCEntityKeys.generated.h:63).
			const FMCMetaValue* VItem = VFrameStack;
			if (!VItem || VItem->ItemId <= 0) { if (TagComp) TagComp->ClearAllMeshSections(); return; }
			Name = VItem->Str.IsEmpty() ? MCPlainText(MCLang_ItemName(VItem->ItemId)) : MCRichText_FromLegacy(VItem->Str, FMCTextRun()); /* its colours are kept as section signs */ // Q156: renamed frame shows the custom name
		}
		else if (bIsPlayer)
		{
			if (!Prof) { if (TagComp) TagComp->ClearAllMeshSections(); return; }
			Name = GMCHud.Score.NameWithTeam(Holder, MCPlainText(Prof->Name));
		}
		else if (VName && VName->Rich) Name = GMCHud.Score.NameWithTeam(Holder, *VName->Rich);
		else
		{
			// ItemEntity.getName (ItemEntity.java:351-355): with no custom name the dropped item's name shows.
			const FMCMetaValue* VDrop = X.Type == TEXT("item") ? R.Metadata.Find(MCKey::ItemEntity::DATA_ITEM) : nullptr; // key 8 (MCEntityKeys.generated.h:62), serializer 7 fills ItemId (MCEntityStore.cpp:456-462)
			if (VDrop && VDrop->ItemId > 0) Name = GMCHud.Score.NameWithTeam(Holder, MCPlainText(MCLang_ItemName(VDrop->ItemId)));
			else Name = GMCHud.Score.NameWithTeam(Holder, MCPlainText(MCLang(*FString::Printf(TEXT("entity.minecraft.%s"), *X.Type)))); // Entity.getName:3058-3062 -> getTypeName -> EntityType.getDescription:265-267; Entity.getDisplayName:3406-3408 wraps every name in PlayerTeam.formatNameForTeam
		}
	}
	if (!TagComp) // created on first use like MaskComp (DrawThing)
	{
		TagComp = NewObject<UProceduralMeshComponent>(this); TagComp->TranslucencySortPriority = -3; TagComp->SetupAttachment(MeshComp);
		TagComp->SetCastShadow(false); TagComp->SetCollisionEnabled(ECollisionEnabled::NoCollision); TagComp->RegisterComponent();
	}
	// Q70: score text below the name — Entity.belowNameDisplay (Entity.java:3433-3445), gated by
	// EntityRenderer.extractNameTags belowNameDistance 10 -> squared < 100 (EntityRenderer.java:247,261);
	// the shouldShowName gate is the MCNameTag_Shows check above (same gate wraps scoreText, :253-266).
	FMCRichText Score;
	bool bHasScore = false;
	if (bShowScore && Dist2 < BelowDist * BelowDist) // Mth.square(belowNameDistance), EntityRenderer.java:261; BelowDist = the synced below_name_distance attribute for living entities
	{
	// ClientMannequin.belowNameDisplay (ClientMannequin.java:79-81) replaces the scoreboard line with the
	// mannequin description: DATA_DESCRIPTION key 19 OPTIONAL_COMPONENT (Mannequin.java:33-35), default
	// "entity.minecraft.mannequin.label" (Mannequin.java:47, defined at :77 — synched only when it differs
	// from the default, so a missing key is the default); hide_description stores Optional.empty
	// (Mannequin.java:111-113) -> key present without Rich -> no line.
	if (X.Type.EndsWith(TEXT("mannequin")))
	{
		const FMCMetaValue* VDesc = R.Metadata.Find(MCKey::Mannequin::DATA_DESCRIPTION);
		if (!VDesc) { Score = MCPlainText(MCLang(TEXT("entity.minecraft.mannequin.label"))); bHasScore = true; }
		else if (VDesc->Rich) { Score = *VDesc->Rich; bHasScore = true; }
	}
	else if (const FString* ObjName = GMCHud.Score.DisplayObjectives.Find(2)) // DisplaySlot.BELOW_NAME = 2 (DisplaySlot.java:10)
		if (const FMCObjective* Obj = GMCHud.Score.Objectives.Find(*ObjName)) // Scoreboard.getDisplayObjective
		{
			const TMap<FString, FMCPlayerScore>* Scores = GMCHud.Score.PlayerScores.Find(Holder); // Scoreboard.getPlayerScoreInfo (:160-163), holder = getScoreboardName
			const FMCPlayerScore* PS = Scores ? Scores->Find(*ObjName) : nullptr;
			// Entity.java:3437-3444: no score entry for this holder -> getPlayerScoreInfo returns null ->
			// belowNameDisplay returns null: no score line at all, not "0 <objective>".
			if (PS)
			{
				// score.formatValue(objective.numberFormatOrDefault(NO_STYLE)) (Entity.java:3439): the score override wins
				// (PlayerScoreEntry.java:18-20), else the objective format; Kind 0 absent = NO_STYLE (StyledFormat.java:28).
				const FMCNumberFormat& Fmt = PS->bHasNumberFormat ? PS->NumberFormat : Obj->NumberFormat;
				Score = MC_FormatScoreValue(Fmt, PS->Value); // Entity.java:3439
				Score.Append(MCPlainText(TEXT(" "))); // Component.empty().append(formattedValue).append(CommonComponents.SPACE) (Entity.java:3440)
				Score.Append(Obj->DisplayName);       // .append(objective.getDisplayName()) (Entity.java:3440, Objective.java:61-63)
				bHasScore = true;
			}
		}
	}
	// AvatarRenderer.java:142-149: the name offset is -10 font px when showExtraEars, else 0. showExtraEars =
	// the profile name is "deadmau5" (AbstractClientPlayer.java:24-27), not synched — the player list carries the
	// profile names. ClientMannequin never shows ears (ClientMannequin.java:89-91). Background opacity = the 0.25
	// default option (SubmitNodeCollection.java:138).
	const bool bDeadmau5 = bIsPlayer && Prof && Prof->Name == TEXT("deadmau5");
	FMCItemMeshes M;
	MCNameTag_Mesh(Name, bHasScore ? &Score : nullptr, MCRiders_NameTag(R.TypeName, R), bDiscrete, bDeadmau5, 0.25f, X, M, M);
	TagSections = MCItemModels::Upload(TagComp, M, TagSections);
}

// Q54c: leash ribbon. Holder = the store record, or the own player (GMCPlayer position) when
// LeashHolder == JoinGamePlayerId (the own player is not in EntityStore). MCDecal_LeashStates is the
// EntityRenderer.java:187-235 leash block; MCDecal_Leash turns the states into the 100-vert strip
// (LeashFeatureRenderer.java:25-44) with light (block*16, sky*16) per vertex (MCEntityDecals.cpp:47).
void AMCEntityActor::DrawLeash(const FMCEntityRecord& R, const FVector& At, float YRot, float Partial)
{
	if (LeashComp && R.LeashHolder == 0) LeashComp->ClearAllMeshSections();
	const UMCConnection* Conn = MCSound_Connection();
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!Conn || !PC || !PC->PlayerCameraManager || R.LeashHolder == 0) return;
	const bool bSelfHolder = R.LeashHolder == Conn->JoinGamePlayerId;
	const FMCEntityRecord* H = bSelfHolder ? &Conn->Self : Conn->EntityStore.Find(R.LeashHolder);
	if (!H) { if (LeashComp) LeashComp->ClearAllMeshSections(); return; } // EntityRenderer.java:187 getLeashHolder() == null -> leashStates null (:236)
	FVector HolderAt; float HolderYaw; FString HolderType;
	if (bSelfHolder) { HolderAt = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial); HolderYaw = GMCPlayer.YRot; HolderType = TEXT("minecraft:player"); } // the own player's position lives in GMCPlayer
	else { HolderAt = H->GetRenderPos(); HolderYaw = H->GetRenderYaw(); HolderType = H->TypeName; }
	// The own player holder: LocalPlayer.getRopeHoldPosition (c264 LocalPlayer.java:1204-1214) overrides Player.java:1887-1914.
	FVector SelfRopeHoldV = FVector::ZeroVector, SelfEyeV = FVector::ZeroVector;
	const FVector* SelfRopeHold = nullptr; const FVector* SelfEyeAt = nullptr;
	if (bSelfHolder)
	{
		const FMCPlayerPhysics& PP = GMCPlayer;
		const FVector PPos = FMath::Lerp(PP.PrevPos, PP.Pos, (double)Partial); // getPosition(partialTickTime) (Player.java:1890 area)
		int32 MainArm = 1; if (const FMCMetaValue* HV = Conn->Self.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MAIN_HAND)) MainArm = HV->IntVal; // Avatar.java:38,48,53-55, default RIGHT (Avatar.java:14)
		const double XOff = 0.22 * (MainArm == 1 ? -1.0 : 1.0); // Player.java:1888 getMainArm() == RIGHT ? -1 : 1
		const float XR = PP.XRot * (float)(UE_DOUBLE_PI / 180.0), YR = PP.YRot * (float)(UE_DOUBLE_PI / 180.0); // xRot/yRot radians (:1889-1890); the project keeps old = new (MCEntityDecals.cpp:184)
		auto RX = [](const FVector& V, float A) { const float C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X, V.Y * C + V.Z * S, V.Z * C - V.Y * S); }; // Vec3.xRot (Vec3.java:236-243)
		auto RY = [](const FVector& V, float A) { const float C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X * C + V.Z * S, V.Y, V.Z * C - V.X * S); }; // Vec3.yRot (:245-252)
		auto RZ = [](const FVector& V, float A) { const float C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X * C + V.Y * S, V.Y * C - V.X * S, V.Z); }; // Vec3.zRot (:254-261)
		SelfEyeV = PPos + FVector(0, PP.EyeHeight(), 0); // roper.getEyePosition (Entity.java:2038-2043), sampled for the end light (EntityRenderer.java:192,194)
		SelfRopeHold = &SelfRopeHoldV; SelfEyeAt = &SelfEyeV;
		if (GMCameraType == 0) // first person: options.getCameraType().isFirstPerson() (LocalPlayer.java:1205)
		{
			const FVector Off = RY(RX(FVector(0.39 * (MainArm == 1 ? -1.0 : 1.0), -0.6, 0.3), -XR), -YR); // handDir RIGHT ? -1 : 1 (:1208), offset.xRot(-xRot).yRot(-yRot) (:1209-1210)
			SelfRopeHoldV = SelfEyeV + Off;
		}
		else
		{
			const FMCMetaValue* LFlags = Conn->Self.Metadata.Find(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS);
			const bool bSpin = PP.bFallFlying || (LFlags && (LFlags->IntVal & 4) != 0); // isFallFlying() || isAutoSpinAttack() (Player.java:1891); flag bit 4 = auto spin (LivingEntity.java:3257-3258)
			if (bSpin)
			{
				const FVector Look(-FMath::Sin(YR) * FMath::Cos(XR), -FMath::Sin(XR), FMath::Cos(YR) * FMath::Cos(XR)); // getViewVector (:1892)
				const FVector Mv(PP.Delta.X, PP.Delta.Y, PP.Delta.Z); // getDeltaMovement (:1893)
				const double SpeedLen = Mv.X * Mv.X + Mv.Z * Mv.Z, LookLen = Look.X * Look.X + Look.Z * Look.Z; // horizontalDistanceSqr (:1894-1895)
				float ZR = 0.0f;
				if (SpeedLen > 0.0 && LookLen > 0.0)
				{
					const double Dot = (Mv.X * Look.X + Mv.Z * Look.Z) / FMath::Sqrt(SpeedLen * LookLen); // :1898
					const double Sign = Mv.X * Look.Z - Mv.Z * Look.X; // :1899
					ZR = (float)(FMath::Sign(Sign) * FMath::Acos((float)FMath::Clamp(Dot, -1.0, 1.0))); // Math.signum(sign) * Math.acos(dot) (:1900)
				}
				SelfRopeHoldV = PPos + RY(RX(RZ(FVector(XOff, -0.11, 0.85), -ZR), -XR), -YR); // :1905 .zRot(-zRot).xRot(-xRot).yRot(-yRot)
			}
			else if (PP.Pose == EMCPose::Swimming || (PP.Pose == EMCPose::FallFlying && !PP.bFallFlying)) // isVisuallySwimming (LivingEntity.java:3641-3643, Entity.java:2813-2815)
				SelfRopeHoldV = PPos + RY(RX(FVector(XOff, 0.2, -0.15), -XR), -YR); // :1908
			else
			{
				const double YOff = PP.Height() - 1.0; // :1911 getBoundingBox().getYsize() - 1.0, the height carries the SCALE attribute (MCPhysics.cpp PoseSize)
				const double ZOff = PP.bCrouching ? -0.2 : 0.07; // :1912
				SelfRopeHoldV = PPos + RY(FVector(XOff, (float)YOff, (float)ZOff), -YR); // :1913
			}
		}
	}
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation() / 100.0;
	const FRotator Rot = PC->PlayerCameraManager->GetCameraRotation();
	FMCVisualCtx X;
	X.R = &R; X.Type = R.TypeName; X.Type.RemoveFromStart(TEXT("minecraft:"));
	X.At = At; X.YRot = YRot; X.CameraPos = FVector(Cam.X, Cam.Z, Cam.Y);
	X.Camera = FQuat(FVector(0, 1, 0), UE_DOUBLE_PI - FMath::DegreesToRadians(Rot.Yaw - 90.0)) * FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Rot.Pitch));
	// LightAt returns raw 0-15 levels at the floored eye positions (EntityRenderer.java:191-196); MCDecal_Leash packs *16.
	const UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	auto LightAt = [WM](const FVector& P)
	{
		if (!WM) return FVector2D(0.0, 15.0);
		const int32 LX = FMath::FloorToInt32(P.X), LY = FMath::FloorToInt32(P.Y), LZ = FMath::FloorToInt32(P.Z);
		return FVector2D((double)WM->GetBlockLight(LX, LY, LZ), (double)(FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(LX, LY, LZ) : 0));
	};
	FMCLeashState States[4];
	const int32 Count = MCDecal_LeashStates(X, HolderType, HolderAt, HolderYaw, LightAt, States, SelfRopeHold, SelfEyeAt);
	if (Count <= 0) return;
	if (bSelfHolder) // EntityRenderer.java:59 getBlockLightLevel: entity.isOnFire() -> 15, at the roper eye sampled at :194
	{
		const FMCMetaValue* SF = Conn->Self.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID);
		if (SF && (SF->IntVal & 1) != 0) for (int32 SI = 0; SI < Count; ++SI) States[SI].EndBlockLight = 15; // shared flag bit 0 = on fire client-side (Entity.java:2752-2755); a player is never fire immune
	}
	FMCModelMesh M; MCDecal_Leash(At, States, Count, M);
	if (!M.P.Num()) return;
	if (!LeashComp) // extra mesh component, created on first use like MaskComp
	{
		LeashComp = NewObject<UProceduralMeshComponent>(this); LeashComp->SetupAttachment(MeshComp);
		LeashComp->SetCastShadow(false); LeashComp->SetCollisionEnabled(ECollisionEnabled::NoCollision); LeashComp->RegisterComponent();
	}
	// UV1 carries the light (block*16, sky*16) from M.L; opaque white with vertex colours, two-sided (MCMakeWorldMaterial
	// via MCModelDraw.cpp:51), so both faces of the strip show.
	LeashComp->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false);
	LeashComp->SetMaterial(0, MCWorldTextureMaterial(TEXT("misc/white"), false));
}

extern const int32 MC_TeamColorRgb[16];

// EntityRenderer.java:240-242: outlineColor = the team colour while the entity glows (shared flag 6), white without a team; a display can override it (Display.getTeamColor).
static void McOutlineOf(int32 Eid, UPrimitiveComponent* Mesh, const APlayerController* PC)
{
	const UMCConnection* Conn = MCSound_Connection(); const FMCEntityRecord* R = Conn ? Conn->EntityStore.Find(Eid) : nullptr; if (!R) return;
	const FMCMetaValue* Flags = R->Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID); const bool bGlowFlag = Flags && (Flags->IntVal & 0x40); int32 Rgb = 0xFFFFFF;
	// Q365d: Minecraft.java:2850-2853 shouldEntityAppearGlowing second term — spectator (player != null &&
	// isSpectator), keySpectatorOutlines HELD (isDown, default unbound Options.java:698), entity.is(PLAYER).
	const FKey OutlineKey = MCBoundKey(TEXT("key.spectatorOutlines")); // MCOptions.h:45; Invalid for unknown never matches (KeyMapping.java:118-120)
	const bool bSpecOutline = PC && GMCPlayer.bSpectator && OutlineKey != EKeys::Invalid
		&& PC->IsInputKeyDown(OutlineKey) && R->TypeName.EndsWith(TEXT("player")); // entity.is(EntityTypes.PLAYER), :2852
	const bool bGlow = bGlowFlag || bSpecOutline;
	if (bGlow)
	{
		const FMCTabList::FEntry* Prof = R->TypeName.EndsWith(TEXT("player")) ? GMCHud.Tab.Known(R->Uuid) : nullptr;
		if (const FMCPlayerTeam* Team = GMCHud.Score.TeamOf(Prof ? Prof->Name : R->Uuid.ToString(EGuidFormats::DigitsWithHyphensLower)); Team && Team->ColorId >= 0 && Team->ColorId < 16) Rgb = MC_TeamColorRgb[Team->ColorId];
		if (R->TypeName.EndsWith(TEXT("_display"))) if (const FMCMetaValue* Own = R->Metadata.Find(MCKey::Display::DATA_GLOW_COLOR_OVERRIDE_ID); Own && Own->IntVal != -1) Rgb = Own->IntVal;
	}
	MCOutline_Set(Mesh, bGlow, Rgb);
}

// Renderer.getBoundingBoxForCulling: the entity's box at the interpolated position plus what the type's renderer adds. At = that position; an entity
// with a box of its own shape (shulker, frame, painting) is moved by At - its tick position.
static void MCCull_Box(const FMCEntityRecord& R, const FString& T, const FVector& At, FVector& Lo, FVector& Hi)
{
	if (T.EndsWith(TEXT("_display"))) // Display.updateCulling (:458-468): width and height of the synched data
	{
		const FMCMetaValue* W = R.Metadata.Find(MCKey::Display::DATA_WIDTH_ID); const FMCMetaValue* H = R.Metadata.Find(MCKey::Display::DATA_HEIGHT_ID);
		const double Half = W && W->Floats.Num() ? W->Floats[0] * 0.5f : 0.0f; Lo = At - FVector(Half, 0, Half); Hi = At + FVector(Half, H && H->Floats.Num() ? H->Floats[0] : 0.0f, Half); return;
	}
	if ((T == TEXT("shulker") || T == TEXT("painting") || T.EndsWith(TEXT("item_frame"))) && MCEntity_WorldBox(R, Lo, Hi)) { const FVector D = At - R.GetRenderPos(); Lo += D; Hi += D; if (T != TEXT("shulker")) return; }
	else { const FVector2f B = MCEntity_Box(R, T); const double Half = B.X * 0.5f; Lo = At - FVector(Half, 0, Half); Hi = At + FVector(Half, B.Y, Half); }
	if (T.EndsWith(TEXT("minecart"))) // AbstractMinecartRenderer (:162-165): a shown block stretches the box by its offset
	{
		const FMCMetaValue* Custom = R.Metadata.Find(MCKey::AbstractMinecart::DATA_ID_CUSTOM_DISPLAY_BLOCK); const FMCMetaValue* Offs = R.Metadata.Find(MCKey::AbstractMinecart::DATA_ID_DISPLAY_OFFSET);
		if (T != TEXT("minecart") || (Custom && Custom->IntVal != 0)) { const float D = (Offs ? Offs->IntVal : T == TEXT("chest_minecart") ? 8 : T == TEXT("hopper_minecart") ? 1 : 6) * 0.75f / 16.0f; (D < 0 ? Lo.Y : Hi.Y) += D; }
		return;
	}
	if (!R.Equip[5].IsEmpty()) { static const int32 DragonHead = MCItemModels::IdOf(TEXT("dragon_head")); if (R.Equip[5].ItemId == DragonHead) { Lo -= FVector(0.5); Hi += FVector(0.5); } } // LivingEntityRenderer (:64-72)
	if (T == TEXT("happy_ghast")) Lo.Y -= (Hi.Y - Lo.Y) / 2.0; // HappyGhastRenderer (:43-47)
	else if (T == TEXT("illusioner")) { Lo -= FVector(3, 0, 3); Hi += FVector(3, 0, 3); } // IllusionerRenderer (:79-81)
	else if (T == TEXT("sniffer")) { Lo -= FVector((double)0.6f); Hi += FVector((double)0.6f); } // SnifferRenderer (:36-38)
	else if (T == TEXT("trident")) { Lo -= FVector(1.5); Hi += FVector(1.5); } // ThrownTridentRenderer (:44-46)
}

FVector AMCEntityActor::LerpAt(const FMCEntityRecord& R, float Pt) const
{
	return Visual ? Visual->LerpAt(Pt) : Thing && !Thing->bFirst ? Thing->PosO + (Thing->Pos - Thing->PosO) * Pt : bItemPlaced ? ItemPosO + (ItemPos - ItemPosO) * Pt : R.GetRenderPos();
}

// EntityRenderer.shouldRender (c264 EntityRenderer.java:62-89) with the overrides of the renderers: the distance rule of the entity first, then the types that
// ignore the frustum, the box inflated by 0.5 against the camera's cull frustum, and last what may still show an entity whose box is out of view.
bool AMCEntityActor::ShouldRender(const FMCEntityRecord& R, float Pt, const FMCCullFrustum& Cull) const
{
	const FString& T = ShortType;
	if (!MCEntity_ShouldRenderAtSqrDistance(R, T, FVector::DistSquared(Cull.Eye, R.GetRenderPos()), Thing ? Thing->Age : 0)) return false; // Entity.shouldRender (:2085-2091): getX, getY, getZ are the client's own position, not interpolated
	const UMCConnection* Conn = MCSound_Connection();
	if (T == TEXT("fishing_bobber")) // FishingHookRenderer (:30-32, :152-154): no frustum test, but it needs an owner who is a player (FishingHook.java:540-542)
	{
		if (R.ObjectData == 0 || !Conn) return false; if (R.ObjectData == Conn->JoinGamePlayerId) return true;
		const FMCEntityRecord* Own = Conn->EntityStore.Find(R.ObjectData); return Own && Own->TypeName.EndsWith(TEXT("player"));
	}
	if (T == TEXT("ender_dragon") || T == TEXT("lightning_bolt")) return true; // affectedByCulling false: EnderDragonRenderer.java:217-219, LightningBoltRenderer.java:127-129
	if (T == TEXT("end_crystal")) if (const FMCMetaValue* Beam = R.Metadata.Find(MCKey::EndCrystal::DATA_BEAM_TARGET); Beam && Beam->IntVal != 0) return true; // EndCrystalRenderer.java:69
	FVector Lo, Hi; MCCull_Box(R, T, LerpAt(R, Pt), Lo, Hi);
	if (Thing && Thing->Display && (Lo.X == Hi.X || Lo.Y == Hi.Y)) return true; // Display.affectedByCulling (:265-267): no width or height, no culling
	Lo -= FVector(0.5); Hi += FVector(0.5);
	if (Lo.ContainsNaN() || Hi.ContainsNaN()) { Lo = R.GetRenderPos() - FVector(2.0); Hi = R.GetRenderPos() + FVector(2.0); } // :72-74; the box can not be empty after the inflation
	if (Cull.IsVisible(Lo, Hi)) return true;
	if (R.LeashHolder != 0 && Conn) // :80-86 the holder's own box, or the box around both
	{
		FVector HLo, HHi; bool bHolder = false;
		if (R.LeashHolder == Conn->JoinGamePlayerId) { const FBox3d B = GMCPlayer.Bounds(); const FVector D = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Pt) - GMCPlayer.Pos; HLo = B.Min + D; HHi = B.Max + D; bHolder = true; }
		else if (const FMCEntityRecord* H = Conn->EntityStore.Find(R.LeashHolder)) { MCCull_Box(*H, H->TypeName.StartsWith(TEXT("minecraft:")) ? H->TypeName.Mid(10) : H->TypeName, H->GetRenderPos(), HLo, HHi); bHolder = true; }
		if (bHolder && (Cull.IsVisible(HLo, HHi) || Cull.IsVisible(FVector::Min(Lo, HLo), FVector::Max(Hi, HHi)))) return true;
	}
	if (T == TEXT("guardian") || T == TEXT("elder_guardian")) // GuardianRenderer.java:39-54: the box from its eye to the middle of its target, both at the tick position
	{
		const FMCMetaValue* At = R.Metadata.Find(MCKey::Guardian::DATA_ID_ATTACK_TARGET); if (!At || At->IntVal == 0 || !Conn) return false;
		const bool bSelf = At->IntVal == Conn->JoinGamePlayerId; const FMCEntityRecord* Target = bSelf ? nullptr : Conn->EntityStore.Find(At->IntVal); if (!bSelf && !Target) return false;
		const FVector To = bSelf ? GMCPlayer.Pos + FVector(0, GMCPlayer.Height() * 0.5, 0) : Target->GetRenderPos() + FVector(0, MCEntity_Box(*Target).Y * 0.5, 0), From = R.GetRenderPos() + FVector(0, MCEntity_EyeHeight(R), 0);
		return Cull.IsVisible(FVector::Min(From, To), FVector::Max(From, To));
	}
	if (T == TEXT("shulker") && Visual) // ShulkerRenderer.java:33-50, only while it jumps to another block. getRenderPosition is an offset, so Java's box starts next to the world's origin
	{
		FVector From; if (!Visual->ShulkerRenderPosition(From)) return false; const FVector2f Size = FMCGameplayData::Get().EntitySize(T); const FVector P = R.GetRenderPos(), Half(Size.X / 2.0f, Size.Y / 2.0f, Size.X / 2.0f);
		From.Y += Half.Y; const FVector To(FMath::FloorToDouble(P.X) + 0.5, FMath::FloorToDouble(P.Y) + Half.Y, FMath::FloorToDouble(P.Z) + 0.5); return Cull.IsVisible(FVector::Min(From, To) - Half, FVector::Max(From, To) + Half);
	}
	return false;
}

static uint64 GEntityShownFrame = 0; static int32 GEntityShownNow = 0, GEntityShownLast = 0;
static void MCEntity_CountShown(bool bShow) { if (GEntityShownFrame != GFrameCounter) { GEntityShownFrame = GFrameCounter; GEntityShownLast = GEntityShownNow; GEntityShownNow = 0; } GEntityShownNow += bShow ? 1 : 0; }
int32 MCEntity_ShownCount() { return GFrameCounter > GEntityShownFrame + 1 ? 0 : GEntityShownFrame == GFrameCounter ? GEntityShownLast : GEntityShownNow; }

// The box for MCHidden, or false: it may show something outside of its box or through walls (name tags, glowing, leashes, beams, models of packs, fire).
bool AMCEntityActor::HideBox(const FMCEntityRecord& R, float Pt, FVector& Lo, FVector& Hi) const
{
	if (GMCHud.TargetEid == Eid || !MeshComp || MeshComp->bRenderCustomDepth || R.LeashHolder != 0 || R.Passengers.Num()) return false; const FString& T = ShortType;
	if (const FMCMetaValue* F = R.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID); F && (F->IntVal & 0x41)) return false; // burns, glows
	if (Thing && Thing->Hanging) { if (!Thing->bBox || Thing->BoxOf != R.MetaSerial) return false; Lo = Thing->BoxLo; Hi = Thing->BoxHi; return true; } // what was built last, a model of a pack may be far bigger than the frame
	if (const FMCMetaValue* V = R.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME_VISIBLE); V && V->IntVal) return false;
	static const TSet<FString> Never = { TEXT("player"), TEXT("mannequin"), TEXT("ender_dragon"), TEXT("lightning_bolt"), TEXT("fishing_bobber"), TEXT("end_crystal"), TEXT("guardian"), TEXT("elder_guardian"), TEXT("evoker_fangs"), TEXT("wither"), TEXT("warden"), TEXT("shulker"), TEXT("giant"), TEXT("ominous_item_spawner"), TEXT("block_display"), TEXT("item_display"), TEXT("text_display") }; if (Never.Contains(T)) return false;
	for (const FMCEquipItem& E : R.Equip) if (!E.IsEmpty() && E.Pack) return false; if (const FMCMetaValue* I = R.Metadata.Find(MCKey::ItemEntity::DATA_ITEM); I && T == TEXT("item") && I->Pack) return false;
	MCCull_Box(R, T, LerpAt(R, Pt), Lo, Hi); if (Lo.ContainsNaN() || Hi.ContainsNaN()) return false; const FVector More(Visual ? 0.5 : 0.15); Lo -= More; Hi += More; return true; // heads and tails reach out of the box, Java adds half a block for them as well
}

void AMCEntityActor::DrawFrame(float Partial)
{
	// LevelExtractor.extractVisibleEntities (:264-296): shouldRender, or the player rides on it, and the chunk section it stands in is there and faded in to 0.3
	// (LevelRenderer.java:108, :1350-1359); outside of the build height there is no section to ask. A hidden entity is not built at all this frame.
	const UMCConnection* ConnG = MCSound_Connection(); const APlayerController* PCG = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (const FMCEntityRecord* RG = ConnG ? ConnG->EntityStore.Find(Eid) : nullptr; RG && PCG && PCG->PlayerCameraManager)
	{
		static uint64 ScaleFrame = MAX_uint64; if (ScaleFrame != GFrameCounter) { ScaleFrame = GFrameCounter; MCEntity_UpdateViewScale(); } // :262 once per frame
		bool bShow = ShouldRender(*RG, Partial, MCView_CullFrustum(PCG)) || ConnG->EntityStore.PlayerRideChain.Contains(Eid); // hasIndirectPassenger(player)
		if (bShow)
		{
			const FVector P = RG->GetRenderPos(); const FMCEnvironment& Env = FMCEnvironment::Get(); const int32 BY = FMath::FloorToInt32(P.Y);
			if (UMCWorldManager* WM = BY >= Env.MinY() && BY < Env.MinY() + Env.Height() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr)
			{
				bShow = WM->ChunkVisibility(UMCWorldManager::ChunkKey(FMath::FloorToInt32(P.X) >> 4, FMath::FloorToInt32(P.Z) >> 4)) >= 0.3f; // no such chunk = a section that was not compiled
			}
		}
		if (bShow && GMCameraType == 0 && GMCPlayer.CameraEntityId == Eid && Eid != 0) // :268: the entity whose eyes the camera uses is drawn only while it sleeps
		{
			const FMCMetaValue* Pose = RG->Metadata.Find(MCKey::Entity::DATA_POSE); bShow = Pose && Pose->IntVal == 2;
		}
		MCEntity_CountShown(bShow); // like Java: what only stands behind a wall still counts
		if (bShow) { FVector Lo, Hi; if (HideBox(*RG, Partial, Lo, Hi) && MCHidden::Is((uint64)(uint32)Eid, Lo, Hi)) bShow = false; }
		if (MeshComp && MeshComp->GetVisibleFlag() != bShow) MeshComp->SetVisibility(bShow);
		if (UProceduralMeshComponent* FC = MCFlame_Find(Eid); FC && FC->GetVisibleFlag() != bShow) FC->SetVisibility(bShow); // Q278: SetVisibility does not reach attached components
		if (MaskComp && MaskComp->GetVisibleFlag() != bShow) MaskComp->SetVisibility(bShow);
		if (!bShow)
		{
			if (TagComp) TagComp->ClearAllMeshSections();
			if (LeashComp) LeashComp->ClearAllMeshSections();
			return;
		}
	}
	McOutlineOf(Eid, MeshComp, GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr); // Q365d: PC for the keySpectatorOutlines isDown check
	if (Thing && MeshComp) { FMCZone Zt(TEXT("things")); DrawThing(Partial); return; }
	if (!Visual && ItemStackId > 0 && MeshComp && bItemPlaced)
	{
		DrawItem(Partial);
		// Q95: item entities render through DrawItem, but vanilla tags them via EntityRenderer.extractNameTags
		// like everything else (Entity.shouldShowName:3484-3486 = isCustomNameVisible); same interpolated pos as DrawItem.
		if (const UMCConnection* Conn = MCSound_Connection()) if (const FMCEntityRecord* R = Conn->EntityStore.Find(Eid))
			DrawNameTag(*R, ItemPosO + (ItemPos - ItemPosO) * Partial, R->GetRenderYaw());
		return;
	}
	if (!Visual || !MeshComp) return;
	const FVector At = Visual->Render(MeshComp, Partial, McEntityLightCoords(GetWorld(), LastDrawn));
	LastDrawn = At; SetActorLocation(FVector(At.X * 100.0, At.Z * 100.0, At.Y * 100.0));
	MCFlame_Split(this, Eid, MeshComp, At); // Q278: move the fire quads Render uploaded into MeshComp to the flame component, out of the glow stencil
	// Q54c: name tag + leash from the synched record at the interpolated position DrawFrame just drew.
	if (const UMCConnection* Conn = MCSound_Connection()) if (const FMCEntityRecord* R = Conn->EntityStore.Find(Eid))
	{
		DrawNameTag(*R, At, R->GetRenderYaw());
		DrawLeash(*R, At, R->GetRenderYaw(), Partial);
	}
}

void AMCEntityActor::UpdatePose(const FVector& MCPos, float YawDeg, float PitchDeg, float HeadYawDeg,
	const FMCEntityAnimState* Anim, int32 InHurtTime)
{
	if (Visual || Thing) return;
	// Actor location = MC pos mapped (X, -Z, Y) * 100. Yaw/pitch/head-yaw are baked into the
	// vertices by RebuildMesh; the actor carries no rotation.
	SetActorLocation(FVector(MCPos.X * 100.0, MCPos.Z * 100.0, MCPos.Y * 100.0));
	if (Anim)
	{
		AnimState = *Anim;
		bHasAnim = true;
		// P4 MOBS MB3: one ENT ANIM epsilon line per 20Hz anim tick (AgeTicks gate),
		// non-pig mobs only — pig has the P4F original in MCUnrealPlayerController.
		if (GEntAnimLogMobs && Anim->AgeTicks != LastAnimLogAge && !ModelName.Contains(TEXT("pig")))
		{
			LastAnimLogAge = Anim->AgeTicks;
			const float StepDist = (float)FVector::Dist(MCPos, LastAnimLogPos);
			LastAnimLogPos = MCPos;
			TMap<FString, FMCEntityAnimRot> AnimRots;
			MCEntityAnimator::SetupAnim(ModelName, *Anim, AnimRots);
			const FMCEntityAnimRot* LegRow = AnimRots.Find(TEXT("right_hind_leg"));
			if (!LegRow) LegRow = AnimRots.Find(TEXT("right_leg"));
			const float Applied = LegRow ? LegRow->X : 0.0f;
			// QuadrupedModel.java:68-71 rightHindLeg.xRot / HumanoidModel.java:222 rightLeg.xRot
			// — same formula cos(pos*0.6662)*1.4*speed for both families.
			const float Formula = FMath::Cos(Anim->Position * 0.6662f) * 1.4f * Anim->Speed;
			UE_LOG(LogMCUnreal, Log, TEXT("ENT ANIM eid=%d model=%s speed=%.4f pos=%.4f age=%d stepDist=%.4f applied=%.6f formula=%.6f diff=%.6f"),
				Eid, *ModelName, Anim->Speed, Anim->Position, Anim->AgeTicks, StepDist, Applied, Formula,
				FMath::Abs(Applied - Formula));
		}
	}
	HurtTime = InHurtTime;
	if (ItemStackId > 0 && MeshComp)
	{
		ItemPosO = bItemPlaced ? ItemPos : MCPos; ItemPos = MCPos; bItemPlaced = true;
	}
	else if (Model && MeshComp)
	{
		RebuildMesh(MCPos, YawDeg, PitchDeg, HeadYawDeg);
	}
}

void AMCEntityActor::SetItemStack(int32 InItemId, int32 InCount)
{
	if (ItemStackId == InItemId && ItemStackCount == InCount) return;
	ItemStackId = InItemId;
	ItemStackCount = InCount;
}

void MCItemEntity_EmitDmg(int32 ItemId, int32 Damage, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose P, FMCItemMeshes& M, const FMCItemTints* Tint); // declared here (the 8-arg MCItemEntity_Emit header is not in this card's WRITE list), defined below; the stack-copy seed = item id + damage value
void MCItemEntity_EmitDmg(int32 ItemId, int32 Damage, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose P, FMCItemMeshes& M, const FMCItemTints* Tint) // ItemEntityRenderer.submit; Tint = the dropped stack's dye/potion/firework colors
{
	const FBox Bx = MCItemModels::Bounds(ItemId, EMCItemContext::Ground); const float Depth = (float)(Bx.Max.Z - Bx.Min.Z);
	P.Translate(0, FMath::Sin(Age / 10.0f + Offs) * 0.1f + 0.1f - Bx.Min.Y + 0.0625, 0); P.Rot(YP, Age / 20.0f + Offs);
	const int32 N = Count <= 1 ? 1 : Count <= 16 ? 2 : Count <= 32 ? 3 : Count <= 48 ? 4 : 5;
	uint64 Seed = ((uint64)(ItemId + Damage) ^ 0x5DEECE66Dull) & ((1ull << 48) - 1); auto Rnd = [&Seed] { Seed = (Seed * 0x5DEECE66Dull + 0xB) & ((1ull << 48) - 1); return ((int32)(Seed >> 24) * 5.9604645e-8f * 2.0f - 1.0f) * 0.15f; }; // LegacyRandomSource.nextFloat, seeded by ItemEntityRenderer.java:76 random.setSeed(state.seed) with getSeedForItemStack = Item.getId(item) + getDamageValue() (ItemClusterRenderState.java:21-23)
	auto Put = [&](const FMCPose& Q) { MCItemModels::Emit(ItemId, EMCItemContext::Ground, Q, Light, M, FVector::ZeroVector, 255, Tint); };
	if (Depth > 0.0625f) { Put(P); for (int32 i = 1; i < N; ++i) { FMCPose Q = P; const float X = Rnd(), Y = Rnd(), Z = Rnd(); Q.Translate(X, Y, Z); Put(Q); } }
	else
	{
		const float Step = Depth * 1.5f; P.Translate(0, 0, -(Step * (N - 1) / 2.0f)); Put(P); P.Translate(0, 0, Step);
		for (int32 i = 1; i < N; ++i) { FMCPose Q = P; const float X = Rnd() * 0.5f, Y = Rnd() * 0.5f; Q.Translate(X, Y, 0); Put(Q); P.Translate(0, 0, Step); }
	}
}

void MCItemEntity_Emit(int32 ItemId, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose P, FMCItemMeshes& M, const FMCItemTints* Tint)
{
	// Damage 0: this wrapper is the pickup fly copy (MCParticles.cpp:161), which carries no synced damage; the dropped
	// stack's own seed rides FMCMetaValue.LongVal into DrawItem -> MCItemEntity_EmitDmg (Q485).
	MCItemEntity_EmitDmg(ItemId, 0, Count, Age, Offs, Light, P, M, Tint);
}

void AMCEntityActor::DrawItem(float Pt)
{
	const FVector At = ItemPosO + (ItemPos - ItemPosO) * Pt; SetActorLocation(FVector(At.X, At.Z, At.Y) * 100.0);
	// The dropped stack's tint inputs from its synced metadata (FMCMetaValue, MCEntityStore.cpp case 7): Dye.java:19, Potion.java:25-26, Firework.java:26-48
	const UMCConnection* Conn0 = MCSound_Connection(); const FMCEntityRecord* R0 = Conn0 ? Conn0->EntityStore.Find(Eid) : nullptr;
	FMCItemTints Tint; int32 ItemDmg = 0; if (R0) if (const FMCMetaValue* MV = R0->Metadata.Find(MCKey::ItemEntity::DATA_ITEM)) { Tint = MCPackItem_With(MCItemModels::TintsOf(MV->Dye, MV->bHasPotion, MV->PotionColor, MV->FireworkExplosion, MV->bFoil, MV->BannerPatterns, MV->BaseColor), *MV); ItemDmg = (int32)MV->LongVal; } // bFoil the enchantment glint (FMCMetaValue, MCEntityStore.h:37); Q337 the dropped stack's own banner layers + base colour; LongVal = the stack's "minecraft:damage" folded in by the SET_ENTITY_DATA handler (MCConnection.cpp, Q485)
	FVector2D ItemLight = McEntityLightCoords(GetWorld(), At - FVector(0, 0.8, 0)); // EntityRenderer.java:50-52 getPackedLightCoords samples block+sky light at the entity
	if (R0) { FMCVisualCtx LCtx; LCtx.R = R0; LCtx.Type = R0->TypeName; LCtx.Type.RemoveFromStart(TEXT("minecraft:")); LCtx.At = At; if (MCFlame_IsBurning(LCtx)) ItemLight.X = 240.0; } // EntityRenderer.java:58-59 getBlockLightLevel returns 15 when entity.isOnFire()
	FMCItemMeshes M; MCItemEntity_EmitDmg(ItemStackId, ItemDmg, ItemStackCount, (float)AnimState.AgeTicks + Pt, AnimState.BobOffset, ItemLight, FMCPose(), M, R0 ? &Tint : nullptr); Shadow(At, 0.15f, 0.75f, M); // Q485: the copy-jitter seed = item id + damage value (ItemClusterRenderState.java:21-23)
	FMCItemMeshes FM; // Q278: Java submits the flames of every burning entity, item entities included (EntityRenderDispatcher.java:167-168 gates only on displayFireAnimation); ours had none here
	if (const FMCEntityRecord* R = R0)
	{
		FMCVisualCtx FX; FX.R = R; FX.Type = R->TypeName; FX.Type.RemoveFromStart(TEXT("minecraft:")); FX.At = At; FX.Age = (float)AnimState.AgeTicks + Pt; // the ctx header of MCEntityRender.cpp:568
		const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		if (MCFlame_Display(FX) && PC && PC->PlayerCameraManager) // EntityRenderDispatcher.java:167-168: submitFlame with the camera rotation
		{
			const FVector2f Box = MCEntity_Box(*R); // state.boundingBoxWidth/Height = getBbWidth/getBbHeight (EntityRenderer.java:169-170)
			MCFlame_Emit(FX, Box.X, Box.Y, PC->PlayerCameraManager->GetCameraRotation().Yaw - 90.0f, FM); // MC camera yaw = UE yaw - 90 (MCEntityRender.cpp:572)
		}
	}
	const FVector Here = GetActorLocation(); ItemSections = MCItemModels::Upload(MeshComp, M, ItemSections, 0, MCGpuModels::On() && !MeshComp->bRenderCustomDepth ? &Here : nullptr);
	MCFlame_Upload(Eid, MeshComp, FM);
}

void AMCEntityActor::RebuildMesh(const FVector& MCPos, float YawDeg, float PitchDeg, float HeadYawDeg)
{
	const int32 N = (int32)Model->PartCount;
	const float HeadDelta = MCWrapDegrees(HeadYawDeg - YawDeg);

	// P4F: setupAnim additive part rotations (MCEntityAnimator::SetupAnim — cited
	// formulas per family). Keyed by logical part name; rows carry "#N" cube suffixes.
	TMap<FString, FMCEntityAnimRot> AnimRots;
	if (bHasAnim)
	{
		MCEntityAnimator::SetupAnim(ModelName, AnimState, AnimRots);
	}
	auto AnimFor = [&AnimRots](const char* PartId) -> FMCEntityAnimRot
	{
		if (AnimRots.Num() == 0) return FMCEntityAnimRot{};
		FString Name(PartId);
		const int32 Hi = Name.Find(TEXT("#"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		if (Hi > 0)
		{
			Name = Name.Left(Hi);
		}
		if (const FMCEntityAnimRot* R = AnimRots.Find(FString(Name))) return *R;
		return FMCEntityAnimRot{};
	};

	// Per-row matrices: M_row = M_parent * T(pivot) * Rx * Ry(+headDelta if head) * Rz.
	// Header order guarantees parents-before-children for all models, but recurse to be safe.
	// P4 MOBS: mc.ent.slimesize (1-3) scales the slime root like the vanilla Slime size field.
	const float SlimeS = (ModelName == TEXT("slime")) ? FMath::Clamp((float)GEntSlimeSize, 1.0f, 3.0f) : 1.0f;
	TArray<FMatrix> RowMat;
	RowMat.SetNumZeroed(N);
	TArray<bool> bDone;
	bDone.Init(false, N);
	TFunction<void(int32)> ComputeRow = [&](int32 i)
	{
		if (bDone[i]) return;
		bDone[i] = true;
		const FMCEntityPart& P = Model->Parts[i];
		FMatrix M = FMatrix::Identity;
		float PivotScale = 1.0f;
		if (P.ParentId[0] != '\0')
		{
			if (ParentIndices[i] != INDEX_NONE)
			{
				ComputeRow(ParentIndices[i]);
				M = RowMat[ParentIndices[i]];
			}
			// unresolved parent -> identity (root)
		}
		else
		{
			// Root rows carry the whole-model MeshTransformer scale (villager 0.9375),
			// times the slime size cvar (P4 MOBS).
			const float RootS = Model->ModelScale * SlimeS;
			M.M[0][0] = RootS;
			M.M[1][1] = RootS;
			M.M[2][2] = RootS;
			// Vanilla scales the whole part incl. pose offsets (PartRenderer scale wrapper);
			// apply it to root pivots too when the slime size differs from 1 (other models keep
			// the proven unscaled-pivot behavior).
			if (SlimeS != 1.0f)
			{
				PivotScale = RootS;
			}
		}
		FMatrix T = FMatrix::Identity;
		T.M[3][0] = P.PivotX * PivotScale; T.M[3][1] = P.PivotY * PivotScale; T.M[3][2] = P.PivotZ * PivotScale;
		// P4F: additive setupAnim rotations (radians -> degrees) folded into the same
		// Rx*Ry*Rz chain (geom/ModelPart.java:164-173 order preserved).
		const FMCEntityAnimRot A = AnimFor(P.PartId);
		const float RyDeg = P.InitRotYDeg + (HeadFlags[i] ? HeadDelta : 0.0f)
			+ FMath::RadiansToDegrees(A.Y);
		// P4F pivot fix: vanilla pose stack is column-vector M_parent * Trans(pivot) * Rot
		// (ModelPart.java:164-173 translateAndRotate: translate THEN rotate in stack order =
		// column-vector rotate-about-origin-then-add-pivot). UE FMatrix is row-vector, so the
		// row-form product reverses: v * (Rx * Ry * Rz * T * M) applies Rx first, then adds
		// pivot via T.M[3], then the parent chain. Old order (M * T * Rx...) added the pivot
		// BEFORE rotating and, with TransformVector (w=0), dropped M[3] entirely.
		RowMat[i] = McRotX(P.InitRotXDeg + FMath::RadiansToDegrees(A.X))
			* McRotY(RyDeg)
			* McRotZ(P.InitRotZDeg + FMath::RadiansToDegrees(A.Z))
			* T * M;
	};
	for (int32 i = 0; i < N; ++i)
	{
		ComputeRow(i);
	}

	const FMatrix PitchM = McRotX(PitchDeg);       // global body pitch about the model origin
	const FMatrix YawM = McRotY(180.0f - YawDeg);  // LivingEntityRenderer R_Y(180-bodyRot) (:161)

	const float TexW = (float)Model->TexWidth;
	const float TexH = (float)Model->TexHeight;

	// VIS2 JOB C: vertex colors no longer carry a texel bake — the material samples the runtime
	// entity texture (MCCreateTextureFromBGRA from <name>.raw) through UV0 (NV = 1 - v/SV with
	// top-down texel rows + flipped upload). VC carries white + the hurt flash only.
	static bool GBakeProbeDone = false;
	if (!GBakeProbeDone)
	{
		GBakeProbeDone = true;
		UE_LOG(LogMCUnreal, Log, TEXT("ENT TEXSWITCH model=%s tex=%s (texture sampling, no VC bake)"),
			*ModelName, (ModelName == TEXT("player")) ? TEXT("steve") : *ModelName);
	}

	TArray<FVector> Positions;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FColor> Colors;

	// P4F: model space is y-DOWN (HumanoidModel.java:93-98 head box y -8..0 sits above
	// body y 0..12; QuadrupedModel.java:56-59 legs y 0..6 + pivot y 18 = feet at y 24).
	// Actor origin = MCPos = feet, so the deepest part Y (max boxY+pivotY) must land on
	// Z=0; everything else hangs below it. UE Z up => Z = (FootY - y_model) * 6.25.
	float FootY = 0.0f;
	for (int32 i = 0; i < N; ++i)
	{
		FootY = FMath::Max(FootY, Model->Parts[i].MaxY + Model->Parts[i].PivotY);
	}
	// P4 MOBS: slime size scales the model about its origin, so the feet plane scales with it.
	FootY *= SlimeS;
	const float FootUU = FootY * 6.25f;

	// VIS4 JOB D — vanilla entity light x lightmap baked into the vertex colors:
	// entity.vsh:63 vertexColor = minecraft_mix_light(L0, L1, Normal, Color) (per-face normal
	// through the part chain) and entity.fsh:53 color *= lightMapColor. The lightmap is sampled
	// once per actor at the entity's eye-height block (McEntityLightmap); the per-face
	// directional term is computed in the face loop below.
	FVector2D EntLight = McEntityLightCoords(GetWorld(), MCPos);
	if (const UMCConnection* Conn = MCSound_Connection()) if (const FMCEntityRecord* Rec = Conn->EntityStore.Find(Eid)) // EntityRenderer.java:58-59 getBlockLightLevel returns 15 when entity.isOnFire()
	{
		FMCVisualCtx LCtx; LCtx.R = Rec; LCtx.Type = Rec->TypeName; LCtx.Type.RemoveFromStart(TEXT("minecraft:")); LCtx.At = MCPos;
		if (MCFlame_IsBurning(LCtx)) EntLight.X = 240.0;
	}
	// P4F damage flash tint: vanilla red overlay while hurtTime > 0 (LivingEntityRenderer.java:280;
	// hurtDuration 10 ticks = 0.5s, LivingEntity.java:2074-2075), linear decay, max 50% red blend
	// (approximation of the vanilla overlay pass) — now a plain multiplier on the baked color.
	float TintR = 1.0f, TintGB = 1.0f;
	if (HurtTime > 0)
	{
		const float T = FMath::Min((float)HurtTime / 10.0f, 1.0f) * 0.5f;
		TintGB = 1.0f - T;
	}

	for (int32 i = 0; i < N; ++i)
	{
		const FMCEntityPart& P = Model->Parts[i];
		const float MinX = P.MinX, MinY = P.MinY, MinZ = P.MinZ;
		const float MaxX = P.MaxX, MaxY = P.MaxY, MaxZ = P.MaxZ;
		if (MinX == MaxX && MinY == MaxY && MinZ == MaxZ)
		{
			continue; // empty container part (wolf "head"/"tail"): chain node only, no mesh
		}

		// VISFIX item 4: Mirror=1 rows store MinX > MaxX (geometry mirrored at bake), so the raw
		// span was NEGATIVE and collapsed every UV rect into the texture's transparent margin:
		// left legs lost top/bottom faces and all four sides sampled the same strip (gc6_sky pig).
		const float w = FMath::Abs(MaxX - MinX), h = FMath::Abs(MaxY - MinY), d = FMath::Abs(MaxZ - MinZ);
		// ModelPart.Cube texel coords (geom/ModelPart.java:288-292).
		const float U = (float)P.TexOffsU, V = (float)P.TexOffsV;
		const float u0 = U, u1 = U + d, u2 = U + d + w, u22 = U + d + 2.0f * w;
		const float u3 = U + 2.0f * d + w, u4 = U + 2.0f * d + 2.0f * w;
		const float v0 = V, v1 = V + d, v2 = V + d + h;
		// Normalize + UE V-flip (see file header).
		const float SU = TexW * P.TexScaleU, SV = TexH * P.TexScaleV;
		auto NU = [SU](float u) { return u / SU; };
		auto NV = [SV](float v) { return 1.0f - v / SV; };

		// Box corners (ModelPart.java:260-277; Mirror already swapped X at bake).
		const FVector t0(MinX, MinY, MinZ), t1(MaxX, MinY, MinZ), t2(MaxX, MaxY, MinZ), t3(MinX, MaxY, MinZ);
		const FVector l0(MinX, MinY, MaxZ), l1(MaxX, MinY, MaxZ), l2(MaxX, MaxY, MaxZ), l3(MinX, MaxY, MaxZ);

		// Face vertex/UV tables (ModelPart.java:297-319 face polys, :359-364 Polygon remap).
		struct FFace { FVector V[4]; float U[4]; float W[4]; };
		const FFace Faces[6] = {
			{ { l1, l0, t0, t1 }, { u2,  u1, u1, u2  }, { v0, v0, v1, v1 } }, // DOWN (ModelPart.java:361-364: vertices[3]=(u1'/X,v1'/Y), u1'=u2 — was u1)
			{ { t2, t3, l3, l2 }, { u22, u2, u2, u22 }, { v1, v1, v0, v0 } }, // UP
			{ { t0, l0, l3, t3 }, { u1,  u0, u0, u1  }, { v1, v1, v2, v2 } }, // WEST
			{ { t1, t0, t3, t2 }, { u2,  u1, u1, u2  }, { v1, v1, v2, v2 } }, // NORTH
			{ { l1, t1, t2, l2 }, { u3,  u2, u2, u3  }, { v1, v1, v2, v2 } }, // EAST
			{ { l0, l1, l2, l3 }, { u4,  u3, u3, u4  }, { v1, v1, v2, v2 } }, // SOUTH
		};

		// VIS4 JOB D: face normals in MC model space (Direction.getUnitVec3f, ModelPart.java:346-360;
		// model space is y-DOWN so the UP polygon — the maxY face — carries (0,1,0)). Index-aligned
		// with Faces: DOWN, UP, WEST, NORTH, EAST, SOUTH.
		const FVector FaceDir[6] = {
			FVector(0, -1, 0), FVector(0, 1, 0), FVector(-1, 0, 0),
			FVector(0, 0, -1), FVector(1, 0, 0), FVector(0, 0, 1)
		};

		for (int32 Fi = 0; Fi < 6; ++Fi)
		{
			const FFace& F = Faces[Fi];
			const int32 Base = Positions.Num();
			// VIS4 JOB D: per-face vanilla entity light (light.glsl minecraft_mix_light). The normal
			// takes the SAME chain as the vertices minus the /16 and translation: part rotation
			// (RowMat, TransformVector drops pivots; uniform scale removed by the normalize) ->
			// global pitch -> S(-1,-1,1) (LivingEntityRenderer.java:87, baked by the pose in
			// ModelPart.java:327 pose.transformNormal) -> Ry(180-yaw). Result is MC world space
			// (x east, y UP, z south) — same frame the light directions live in.
			FVector NMC = RowMat[i].TransformVector(FaceDir[Fi]);
			NMC = PitchM.TransformVector(NMC);
			NMC = FVector(-NMC.X, -NMC.Y, NMC.Z);
			NMC = YawM.TransformVector(NMC).GetSafeNormal();
			const float FaceAccum = McEntityFaceLight(NMC);
			FVector WorldV[4];
			for (int k = 0; k < 4; ++k)
			{
				// P4F: TransformPosition (w=1) — RowMat.M[3] carries the pivot translation;
				// TransformVector (w=0, direction semantics) would drop it (UnrealMathSSE.h:2158).
				FVector Vm = PitchM.TransformPosition(RowMat[i].TransformPosition(F.V[k]));
				// MC model space: +x east, +y DOWN (feet at max Y), +z south. Actor origin
				// IS the feet (MCPos): y-down maps to UE Z up inverted, anchored at FootUU.
				FVector Vb = Vm / 16.0f;
				FVector Vs(-Vb.X, -Vb.Y, Vb.Z);
				FVector Vw = YawM.TransformVector(Vs);
				FVector VRel = Vw; // model-space about entity origin; actor transform carries MCPos
				// Final MC->UE axis swap matching the actor-location map (X, -Z, Y)*100:
				// at yaw 0 this yields UE (100x, -100z, FootUU-100y_down) for MC (x, y, z).
				// VRel.Y == -y_down/16 (McRotY preserves Y), so FootUU + VRel.Y*100
				// == (FootY - y_down) * 6.25 uu.
				WorldV[k] = FVector(VRel.X * 100.0f, VRel.Z * 100.0f, FootUU + VRel.Y * 100.0f);
				Positions.Add(WorldV[k]);
				UV0.Add(FVector2D(NU(F.U[k]), NV(F.W[k])));
				// VIS4 JOB D/B: VC = tint * face light accum * lightmap as plain sRGB fractions
				// (vanilla: entity.vsh vertexColor = tint * accum, entity.fsh color *= lightMap —
				// raw-byte product, no EOTF; the material's pow(2.2) emissive round-trips it
				// through the gamma-only tonemap exactly like the chunk path).
				Colors.Add(FColor(
					(uint8)FMath::Clamp<int32>((int32)(255.0f * TintR * FaceAccum + 0.5f), 0, 255),
					(uint8)FMath::Clamp<int32>((int32)(255.0f * TintGB * FaceAccum + 0.5f), 0, 255),
					(uint8)FMath::Clamp<int32>((int32)(255.0f * TintGB * FaceAccum + 0.5f), 0, 255),
					255));
			}
			Triangles.Add(Base + 0); Triangles.Add(Base + 1); Triangles.Add(Base + 2);
			Triangles.Add(Base + 0); Triangles.Add(Base + 2); Triangles.Add(Base + 3);
			const FVector Nrm = FVector::CrossProduct(WorldV[1] - WorldV[0], WorldV[2] - WorldV[0]).GetSafeNormal();
			for (int k = 0; k < 4; ++k) Normals.Add(Nrm);
		}
	}

	TArray<FVector2D> UV1; UV1.Init(EntLight, Positions.Num());
	MeshComp->CreateMeshSection(0, Positions, Triangles, Normals, UV0, UV1, {}, {},
		Colors, TArray<FProcMeshTangent>(), /*bUseComplexAsSimpleCollision=*/false);

	// P4 E1 bisect #3: per-actor one-shot render-state dump + null-material override.
	if (bDebugEntityDiag && !bDiagDone.Contains(Eid))
	{
		bDiagDone.Add(Eid);
		const TArray<UMaterialInterface*> Mats = MeshComp->GetMaterials();
		UE_LOG(LogMCUnreal, Log,
			TEXT("ENT DIAG eid=%d verts=%d tris=%d mats=%d mat0=%s vis=%d actorHidden=%d bounds=(%.0f,%.0f,%.0f)-(%.0f,%.0f,%.0f)"),
			Eid, Positions.Num(), Triangles.Num(), Mats.Num(),
			(Mats.Num() > 0 && Mats[0]) ? *Mats[0]->GetName() : TEXT("null"),
			MeshComp->IsVisible() ? 1 : 0, IsHidden() ? 1 : 0,
			MeshComp->Bounds.Origin.X, MeshComp->Bounds.Origin.Y, MeshComp->Bounds.Origin.Z,
			MeshComp->Bounds.BoxExtent.X, MeshComp->Bounds.BoxExtent.Y, MeshComp->Bounds.BoxExtent.Z);
		if (bDebugMatNull)
		{
			MeshComp->SetMaterial(0, nullptr);
			UE_LOG(LogMCUnreal, Log, TEXT("ENT DIAG eid=%d material nulled -> default"), Eid);
		}
	}

	if (bDebugMeshLog && !bMeshLogDone)
	{
		bMeshLogDone = true;
		FVector BMin = Positions[0], BMax = Positions[0];
		for (const FVector& V : Positions)
		{
			BMin = BMin.ComponentMin(V);
			BMax = BMax.ComponentMax(V);
		}
		UE_LOG(LogMCUnreal, Log, TEXT("ENT MESH eid=%d model=%s verts=%d local bbox (%.0f,%.0f,%.0f)-(%.0f,%.0f,%.0f) uu"),
			Eid, *ModelName, Positions.Num(),
			BMin.X, BMin.Y, BMin.Z, BMax.X, BMax.Y, BMax.Z);
		// P4 debug: first face of first part — vertex positions + UVs (texture-region check).
		UE_LOG(LogMCUnreal, Log, TEXT("ENT UV eid=%d v0=(%.1f,%.1f,%.1f) uv0=(%.3f,%.3f) v1=(%.1f,%.1f,%.1f) uv1=(%.3f,%.3f)"),
			Eid, Positions[0].X, Positions[0].Y, Positions[0].Z, UV0[0].X, UV0[0].Y,
			Positions[1].X, Positions[1].Y, Positions[1].Z, UV0[1].X, UV0[1].Y);
	}
}