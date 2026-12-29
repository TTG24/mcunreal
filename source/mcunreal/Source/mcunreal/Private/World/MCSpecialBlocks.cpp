#include "World/MCSpecialBlocks.h"
#include "Engine/Texture2D.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCSkins.h"
#include "MCMat.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCChunkActor.h"
#include "Render/MCLook.h"
#include "Render/MCPlainView.h"
#include "Render/MCSectionGraph.h"
#include "Render/MCTextureUtil.h"
#include "Sound/MCSoundLoops.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCChunkMesher.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCSpecialLife.h"
#include "World/MCSpecialShapes.h"
#include "World/MCWorldManager.h"

namespace
{
TMap<FIntVector, TSharedPtr<FNbtTag>> Known; TMap<FIntVector, TUniquePtr<FMCBlockLife>> Lives; TMap<FIntPoint, int32> Versions; int32 Ticks = 0; // Known: what the server says; Versions: one more with every change in a chunk
FMCBlockLife* Live(const FIntVector& At, EMCSpecial Kind, uint32 State) // the life of a block, begun when it is first needed
{
	TUniquePtr<FMCBlockLife>& L = Lives.FindOrAdd(At); if (!L || L->Kind != Kind) { L = MCBlockLife_New(Kind); if (!L) { Lives.Remove(At); return nullptr; } L->At = At; L->Kind = Kind; } L->State = State; return L.Get();
}
struct FNameKind { const TCHAR* Name; EMCSpecial Kind; }; const FNameKind Names[] = { { TEXT("decorated_pot"), EMCSpecial::Pot }, { TEXT("bell"), EMCSpecial::Bell }, { TEXT("enchanting_table"), EMCSpecial::EnchantTable }, { TEXT("lectern"), EMCSpecial::Lectern }, { TEXT("conduit"), EMCSpecial::Conduit }, { TEXT("spawner"), EMCSpecial::Spawner }, { TEXT("trial_spawner"), EMCSpecial::TrialSpawner }, { TEXT("vault"), EMCSpecial::Vault }, { TEXT("suspicious_sand"), EMCSpecial::Brushable }, { TEXT("suspicious_gravel"), EMCSpecial::Brushable },
	{ TEXT("potent_sulfur"), EMCSpecial::Ticker }, { TEXT("beacon"), EMCSpecial::Beacon }, { TEXT("end_portal"), EMCSpecial::EndPortal }, { TEXT("end_gateway"), EMCSpecial::Gateway }, { TEXT("structure_block"), EMCSpecial::Structure }, { TEXT("test_instance_block"), EMCSpecial::TestInstance }, { TEXT("piston_head"), EMCSpecial::None } };
const FNameKind Ends[] = { { TEXT("_chest"), EMCSpecial::Chest }, { TEXT("_shulker_box"), EMCSpecial::Shulker }, { TEXT("_skull"), EMCSpecial::Skull }, { TEXT("_head"), EMCSpecial::Skull }, { TEXT("_banner"), EMCSpecial::Banner }, { TEXT("_copper_golem_statue"), EMCSpecial::Statue }, { TEXT("_sign"), EMCSpecial::Sign }, { TEXT("_campfire"), EMCSpecial::Campfire }, { TEXT("_shelf"), EMCSpecial::Shelf } };
EMCSpecial KindOfName(const FString& Name) { for (const FNameKind& N : Names) if (Name == N.Name) return N.Kind; for (const FNameKind& E : Ends) if ((TEXT("_") + Name).EndsWith(E.Name)) return E.Kind; return EMCSpecial::None; }
enum class EHead : uint8 { Still, Tame, Powered }; // only heads of dragons and piglins move, and only with power
EHead HeadOf(uint32 State) { static TMap<uint32, EHead> All; if (const EHead* H = All.Find(State)) return *H; const FMCBlockState* S = GMCBlockRegistry.GetState(State); const FString* Power = S && (S->Name.StartsWith(TEXT("dragon_")) || S->Name.StartsWith(TEXT("piglin_"))) ? S->Props.Find(TEXT("powered")) : nullptr; return All.Add(State, !Power ? EHead::Still : *Power == TEXT("true") ? EHead::Powered : EHead::Tame); }

// ------------------------------------------------------------ cracks over them
UTexture2D* CrackTexture()
{
	static UTexture2D* T = nullptr; if (T && IsValid(T)) return T; if ((T = FindObject<UTexture2D>(nullptr, TEXT("mcdestroy")))) return T; TArray<uint8> Png, Px, Turned; int32 W = 0, H = 0; if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcdestroy.png"))) || !MCDecodePngToBGRA(Png, W, H, Px)) return nullptr;
	Turned.Reserve(Px.Num()); for (int32 Y = H - 1; Y >= 0; --Y) Turned.Append(&Px[(int64)Y * W * 4], W * 4); return T = MCCreateTextureFromBGRA(TEXT("mcbecracks"), MCVecTexPathFromCVar(), Turned.GetData(), W, H, false, &Png);
}
UMaterialInterface* CrackMaterial() // it darkens and brightens what is behind it, in the picture itself: after the smoothing of FABULOUS and ULTRA the engine leaves this blend out
{
	static UMaterialInterface* M = nullptr; if (M && IsValid(M)) return M; M = nullptr;
#if WITH_EDITOR
	UTexture2D* Texture = CrackTexture(); if (!Texture) return nullptr; UMaterial* New = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_BECrackMat"))); New->MaterialDomain = MD_Surface; New->SetShadingModel(MSM_Unlit); New->TwoSided = true; New->BlendMode = BLEND_Modulate; New->TranslucencyPass = MTP_BeforeDOF;
	auto* Sample = NewObject<UMaterialExpressionTextureSampleParameter2D>(New); Sample->ParameterName = TEXT("DestroyTex"); Sample->Texture = Texture; Sample->SamplerType = Texture->SRGB ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor; auto* Ink = NewObject<UMaterialExpressionCustom>(New); Ink->OutputType = CMOT_Float3; Ink->Inputs[0].InputName = TEXT("T"); Ink->Inputs[0].Input.Expression = Sample; Ink->Inputs[0].Input.OutputIndex = 5;
	Ink->Code = Texture->SRGB ? TEXT("return T.a < 0.1 ? float3(1, 1, 1) : T.rgb * 4.5948;") : TEXT("return T.a < 0.1 ? float3(1, 1, 1) : pow(T.rgb * 2.0, 2.2);"); auto* Full = NewObject<UMaterialExpressionConstant>(New); Full->R = 1; UMaterialEditorOnlyData* Editor = New->GetEditorOnlyData(); for (UMaterialExpression* E : TArray<UMaterialExpression*>{ Sample, Ink, Full }) Editor->ExpressionCollection.AddExpression(E);
	if (FExpressionInput* In = New->GetExpressionInputForProperty(MP_EmissiveColor)) { In->Expression = Ink; In->OutputIndex = 0; } if (FExpressionInput* In = New->GetExpressionInputForProperty(MP_Opacity)) { In->Expression = Full; In->OutputIndex = 0; } New->PreEditChange(nullptr); FPropertyChangedEvent Changed(nullptr); New->PostEditChangeProperty(Changed); New->AddToRoot(); MCMat::Keep(New, TEXT("MC_BECrackMat")); M = New;
#else
	if (UMaterialInstanceDynamic* I = MCMat::Use(MCMat::Baked(TEXT("MC_BECrackMat")))) { I->SetTextureParameterValue(TEXT("DestroyTex"), CrackTexture()); I->AddToRoot(); M = I; }
#endif
	return M;
}

// ------------------------------------------------------------ the meshes of a chunk
UMaterialInterface* MaterialOf(FString Key) // the letters behind a texture's name say how it is drawn: |t see-through, |a fading, |s through walls, |g glowing
{
	if (Key == TEXT("mcdestroy")) return CrackMaterial(); if (Key[0] == '@') return MCBlockFx::PortalMaterial(Key == TEXT("@gateway")); const bool bGlow = Key.RemoveFromEnd(TEXT("|g")), bThrough = Key.RemoveFromEnd(TEXT("|s")), bFade = Key.RemoveFromEnd(TEXT("|a")) || bGlow || bThrough, bClear = Key.RemoveFromEnd(TEXT("|t")) || bFade; return MCWorldTextureMaterial(Key, bClear, bFade, bThrough, bGlow);
}
void Upload(UProceduralMeshComponent* Mesh, const TArray<FMCSpecialBlock>& Blocks, const TArray<int32>& Which, const UMCWorldManager& World, const AMCChunkActor* Chunk, float Partial, int32& Sections)
{
	FMCShapeSheet Sheet; TMap<FString, TArray<FVector2D>> Swings; // Swings: for signs on chains, how far from the ceiling each corner is, so that the wind moves them with their chain
	for (const int32 I : Which)
	{
		const FMCSpecialBlock& B = Blocks[I]; Sheet.Crack = Chunk ? Chunk->CrackAt(B.X, B.Y, B.Z) : -1; int32 Below = 0, Long = 0; const bool bHangs = B.Kind == EMCSpecial::Sign && MCHang_At(B.State, [&](int32 N) { return World.GetStateId(B.X, B.Y + N, B.Z); }, Below, Long); TMap<FString, int32> Had; if (bHangs) for (const auto& M : Sheet.Meshes) Had.Add(M.Key, M.Value.P.Num());
		MCSpecialShape_Block(Sheet, B, World, Partial); if (!bHangs) continue; for (const auto& M : Sheet.Meshes) { const int32 First = Had.FindRef(M.Key), Count = M.Value.P.Num(); if (First == Count) continue; TArray<FVector2D>& To = Swings.FindOrAdd(M.Key); To.SetNumZeroed(Count); for (int32 V = First; V < Count; ++V) To[V] = FVector2D(2 + FMath::Max(0.0, Below + 1 - (M.Value.P[V].Z / 100 - B.Y)), Long); }
	}
	int32 Next = 0; for (auto& S : Sheet.Meshes) { FMCModelMesh& M = S.Value; UMaterialInterface* Mat = M.P.Num() ? MaterialOf(S.Key) : nullptr; if (!Mat) continue; TArray<FVector2D> Swing; if (TArray<FVector2D>* Has = Swings.Find(S.Key)) { Swing = MoveTemp(*Has); Swing.SetNumZeroed(M.P.Num()); } Mesh->CreateMeshSection(Next, M.P, M.T, M.N, M.UV, M.L, {}, Swing, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Next++, MCLook_For(Mat, true)); }
	for (int32 I = Next; I < Sections; ++I) Mesh->ClearMeshSection(I); Sections = Next; MCPlain_Built(Mesh);
}
TAutoConsoleVariable<int32> AllAnew(TEXT("mc.test.specials.anew"), 0, TEXT("Test: 1 builds all special blocks of a chunk anew as soon as one of them moves"));
}
UMaterialInterface* MCSpecial_CrackMaterial() { return CrackMaterial(); }
EMCSpecial MCSpecial_KindOf(uint32 State)
{
	static const TArray<EMCSpecial> All = [] { TArray<EMCSpecial> A; for (uint32 I = 0; I < 40000; ++I) { const FMCBlockState* S = GMCBlockRegistry.GetState(I); A.Add(S ? KindOfName(S->Name) : EMCSpecial::None); } return A; }(); return All.IsValidIndex((int32)State) ? All[(int32)State] : EMCSpecial::None;
}

namespace MCSpecial
{
const FNbtTag* Data(const FIntVector& At) { const TSharedPtr<FNbtTag>* T = Known.Find(At); return T ? T->Get() : nullptr; }
const FMCBlockLife* Life(const FIntVector& At) { const TUniquePtr<FMCBlockLife>* L = Lives.Find(At); return L ? L->Get() : nullptr; }
void SetData(int32 X, int32 Y, int32 Z, FNbtTag&& Tag) { Known.Add(FIntVector(X, Y, Z), MakeShared<FNbtTag>(MoveTemp(Tag))); ++Versions.FindOrAdd(FIntPoint(X >> 4, Z >> 4)); }
void BlockEvent(int32 X, int32 Y, int32 Z, int32 What, int32 Value)
{
	const UMCConnection* C = MCSound_Connection(); if (What != 1 || !C) return; const uint32 State = C->GetBlockStateAt(X, Y, Z); if (FMCBlockLife* L = Live(FIntVector(X, Y, Z), MCSpecial_KindOf(State), State)) L->Event(Value);
}
void ForgetChunk(int32 CX, int32 CZ) { auto Clear = [CX, CZ](auto& Map) { for (auto It = Map.CreateIterator(); It; ++It) if (It.Key().X >> 4 == CX && It.Key().Z >> 4 == CZ) It.RemoveCurrent(); }; Clear(Known); Clear(Lives); }
void Tick(const FVector& Player, const UMCWorldManager* World)
{
	++Ticks; FMCBlockLife::FNow Now{ Player, World, nullptr, FMCEnvironment::Get().GetGameTime() };
	for (auto It = Lives.CreateIterator(); It; ++It) { FMCBlockLife& L = *It.Value(); if (World && MCSpecial_KindOf(World->GetStateId(L.At.X, L.At.Y, L.At.Z)) != L.Kind) { It.RemoveCurrent(); continue; } Now.Data = Data(L.At); L.Tick(Now); }
}
void Draw(UProceduralMeshComponent* Mesh, TFunctionRef<UProceduralMeshComponent*()> Moving, const TArray<FMCSpecialBlock>& Blocks, int32 CX, int32 CZ, const UMCWorldManager& World, float Partial, bool& bDirty, int32& Sections, int32& MovingSections, const FVector& Eye, const FMCCullFrustum* Cull)
{
	struct FKept { int32 Version = -1, Tick = -1; TArray<int32> Moves; double Next = 0; }; static TMap<const void*, FKept> All; FKept& K = All.FindOrAdd(Mesh); const AMCChunkActor* Chunk = Cast<AMCChunkActor>(Mesh->GetOwner()); const int32 Version = Versions.FindRef(FIntPoint(CX, CZ)); bool bAnew = bDirty || K.Version != Version;
	if (bAnew || K.Tick != Ticks) // once a tick: which of them move
	{
		TArray<int32> Moves; for (int32 I = 0; I < Blocks.Num(); ++I)
		{
			const FMCSpecialBlock& B = Blocks[I]; const FIntVector At(B.X, B.Y, B.Z); bool bMoves = Chunk && Chunk->CrackAt(B.X, B.Y, B.Z) >= 0;
			switch (B.Kind)
			{
			case EMCSpecial::Banner: case EMCSpecial::Structure: case EMCSpecial::TestInstance: bMoves = true; break; case EMCSpecial::EnchantTable: case EMCSpecial::Conduit: case EMCSpecial::Spawner: case EMCSpecial::TrialSpawner: case EMCSpecial::Vault: Live(At, B.Kind, B.State); break; case EMCSpecial::Skull: if (HeadOf(B.State) == EHead::Powered) Live(At, B.Kind, B.State); else Lives.Remove(At); break;
			case EMCSpecial::Chest: for (const FIntVector& Side : { FIntVector(1, 0, 0), FIntVector(-1, 0, 0), FIntVector(0, 0, 1), FIntVector(0, 0, -1) }) if (const FMCBlockLife* L = Life(At + Side)) bMoves |= L->Kind == EMCSpecial::Chest && L->Moves(); break; default: break; // the other half opens too
			}
			if (const FMCBlockLife* L = Life(At)) bMoves |= L->Moves(); if (bMoves) Moves.Add(I);
		}
		bAnew |= Moves != K.Moves; K.Moves = MoveTemp(Moves); K.Tick = Ticks;
	}
	bAnew |= K.Moves.Num() && AllAnew.GetValueOnGameThread(); if ((!bAnew && !K.Moves.Num()) || !MCModels_Load()) return;
	if (bAnew) { bDirty = false; K.Version = Version; TArray<int32> Rest; for (int32 I = 0, M = 0; I < Blocks.Num(); ++I) if (K.Moves.IsValidIndex(M) && K.Moves[M] == I) ++M; else Rest.Add(I); Upload(Mesh, Blocks, Rest, World, Chunk, Partial, Sections); }
	if (!K.Moves.Num()) { if (MovingSections) { Moving()->ClearAllMeshSections(); MovingSections = 0; } return; }
	constexpr double Near = 16; double Away = 1e30; for (const int32 I : K.Moves) Away = FMath::Min(Away, FVector::DistSquared(Eye, FVector(Blocks[I].X, Blocks[I].Y, Blocks[I].Z) + FVector(0.5))); Away = FMath::Sqrt(Away); const double Time = FPlatformTime::Seconds(); if (Away > Near && !bAnew && Time < K.Next) return; K.Next = Time + FMath::Min(0.05, (Away - Near) * 0.0009); // far ones move in fewer steps
	TArray<int32> Seen; for (const int32 I : K.Moves) { const FMCSpecialBlock& B = Blocks[I]; if (Away > Near || !Cull || B.Kind == EMCSpecial::TestInstance || B.Kind == EMCSpecial::Structure || Cull->IsVisible(FVector(B.X - 1, B.Y - 2, B.Z - 1), FVector(B.X + 2, B.Y + 3, B.Z + 2))) Seen.Add(I); } if (Seen.Num() || MovingSections) Upload(Moving(), Blocks, Seen, World, Chunk, Partial, MovingSections);
}
}
