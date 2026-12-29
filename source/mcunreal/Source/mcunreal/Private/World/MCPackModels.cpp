// MCPackModels.cpp — Q515 part 2: pack model json read into finished quads. Port of the 26.4 bake pipeline:
// CuboidModel.java (json fields), CuboidModelElement/CuboidFace (element + face parsing), UnbakedCuboidGeometry.bake
// (degenerate-axis skip, face order), FaceBakery.bakeQuad/bakeVertex (positions, uv, winding, facing),
// CuboidRotation (element rotation matrix), ItemTransforms/ItemTransform + ResolvedModel (display transforms,
// gui_light, parent chain), ItemModelGenerator (item/generated extruded picture), ModelManager.java:150-173 (listers).
// Textures are not decoded here beyond the alpha scan for bTranslucent and the item/generated side faces; part 3 draws.
#include "World/MCPackModels.h"
#include "World/MCPackItems.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "MCUnreal.h"             // LogMCUnreal
#include "Net/MCServerPacks.h"    // GMCServerPackModelJson (part 1), GMCServerPackTextures (pack png overrides)
#include "World/MCItemModels.h"   // MCItemModels::SpritePicture: the client jar sprite pixels (MCItemModels.h:33)
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// ---------- cache (MCPackModel_Find / MCPackModels_Clear below are defined outside this namespace) ----------
	TMap<FString, TUniquePtr<FMCPackModel>> GMCPackModelCache;  // lowercase "ns:path" -> baked model
	TSet<FString> GMCPackModelLogged;                           // broken/missing ids already warned (log once)

	// Direction ordinals, MCDIR order DOWN, UP, NORTH, SOUTH, WEST, EAST (Direction.java; MCBlockRegistry.cpp:121-124).
	const TCHAR* GMCPackMDirNames[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") };

	bool MCPackM_DirByName(const FString& Name, int32& OutDir)
	{
		for (int32 i = 0; i < 6; ++i) { if (Name == GMCPackMDirNames[i]) { OutDir = i; return true; } }
		return false; // Direction.byName returns null for unknown names (CuboidFace.java:48-51 does not throw)
	}

	// FaceInfo vertex order per facing, corner bits 1=x-max, 2=y-max, 4=z-max (FaceInfo.java:11-46, transcribed at
	// MCChunkMesher.cpp:63-82 — the MCBlockRegistry.cpp:126-133 table is wrong for five of the six faces).
	const int32 GMCPackMVertOrder[6][4] = {
		{ 4, 0, 1, 5 }, { 2, 6, 7, 3 }, { 3, 1, 0, 2 }, { 6, 4, 5, 7 }, { 2, 0, 4, 6 }, { 7, 5, 1, 3 },
	};

	// 3x3 float rotation, same maths as the ported block pipeline (MCBlockRegistry.cpp:137-203); unique names for unity.
	struct FMCPackMMat3
	{
		float M[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	};

	FMCPackMMat3 MCPackMMatMul(const FMCPackMMat3& A, const FMCPackMMat3& B)
	{
		FMCPackMMat3 R;
		for (int32 i = 0; i < 3; ++i)
			for (int32 j = 0; j < 3; ++j)
				R.M[i][j] = A.M[i][0] * B.M[0][j] + A.M[i][1] * B.M[1][j] + A.M[i][2] * B.M[2][j];
		return R;
	}

	FMCPackMMat3 MCPackMRotAxis(int32 Axis, float Deg) // right-handed about the positive axis (CuboidRotation.java:56-68)
	{
		const float Rad = Deg * (UE_PI / 180.0f);
		float C = FMath::Cos(Rad), S = FMath::Sin(Rad); if (FMath::Fmod(Deg, 90.0f) == 0.0f) { C = FMath::RoundToFloat(C); S = FMath::RoundToFloat(S); } // quarter turns are exact (OctahedralGroup), or no corner is found again
		FMCPackMMat3 R;
		if (Axis == 0) { R.M[1][1] = C; R.M[1][2] = -S; R.M[2][1] = S; R.M[2][2] = C; }
		else if (Axis == 1) { R.M[0][0] = C; R.M[0][2] = S; R.M[2][0] = -S; R.M[2][2] = C; }
		else { R.M[0][0] = C; R.M[0][1] = -S; R.M[1][0] = S; R.M[1][1] = C; }
		return R;
	}

	FVector3f MCPackM_ApplyRot(const FMCPackMMat3& R, const FVector3f& V, const FVector3f& Origin) // FaceBakery.rotateVertexBy :167-171
	{
		const FVector3f D = V - Origin;
		FVector3f O;
		O.X = R.M[0][0] * D.X + R.M[0][1] * D.Y + R.M[0][2] * D.Z;
		O.Y = R.M[1][0] * D.X + R.M[1][1] * D.Y + R.M[1][2] * D.Z;
		O.Z = R.M[2][0] * D.X + R.M[2][1] * D.Y + R.M[2][2] * D.Z;
		return O + Origin;
	}

	// FaceBakery.calculateFacing (:173-196): dot with each Direction unit vector, best product >= 0 and strictly
	// greater than the current best, scanned in Direction ordinal order (UP before EAST decides positive diagonals).
	struct FMCPackMTurn { bool bOn = false; FMCPackMMat3 M; FMCPackMMat3 UvInv[6]; bool bUv = false; }; FMCPackMTurn GMCPackTurn; // the block state's turn while one is baked (ModelState)

	int32 MCPackM_FindFacing(const FVector3f& N)
	{
		if (!FMath::IsFinite(N.X) || !FMath::IsFinite(N.Y) || !FMath::IsFinite(N.Z)) return -1;
		static const int32 Unit[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
		int32 Best = -1;
		float Closest = 0.0f;
		for (int32 i = 0; i < 6; ++i)
		{
			const float Prod = N.X * Unit[i][0] + N.Y * Unit[i][1] + N.Z * Unit[i][2];
			if (Prod >= 0.0f && Prod > Closest) { Closest = Prod; Best = i; }
		}
		return Best;
	}
	// TextureSlots.getMaterial (:33-43): strip ONE leading '#' (isTextureReference, an empty string would throw at
	// charAt(0)), then look the slot up — plain strings are slot names too, not direct sprites. Follow "#name" chains
	// until a plain value remains (TextureSlots.Resolver :102-157; cycles and missing slots end unresolved). OutForce:
	// the terminal slot's force_translucent flag (Material.java:11-17). Unresolved -> false, OutTex empty: the quads
	// still bake with the missing sprite (MaterialBaker.resolveSlot :66-74 reportMissingReference -> missingSprite).
	bool MCPackM_ResolveSlot(const FString& In, const TMap<FString, FString>& Slots, const TSet<FString>& ForceSet, FString& OutTex, bool& OutForce)
	{
		OutTex.Empty();
		OutForce = false;
		FString Key = In.StartsWith(TEXT("#")) ? In.Mid(1) : In; // :34-43
		for (int32 Guard = 0; Guard < 64; ++Guard)
		{
			const FString* Value = Slots.Find(Key);
			if (!Value) return false; // slot missing or unresolved (Resolver :148-154)
			if (!Value->StartsWith(TEXT("#")))
			{
				OutTex = *Value;
				OutForce = ForceSet.Contains(Key);
				return !OutTex.IsEmpty();
			}
			Key = Value->Mid(1); // Reference(target), parseEntry :56-57
		}
		return false; // cyclic reference
	}

	bool MCPackM_Pixels(const FString& Tex, int32& OutW, int32& OutH, TArray<uint8>& OutBGRA)
	{
		return MCPackItem_Picture(Tex, OutW, OutH, OutBGRA); // the pack's picture, the game's, or the missing checker
	}

	// FaceBakery.computeMaterialTransparency (:38-49): TRANSLUCENT when a fully transparent pixel sits inside the uv
	// rect; the rect is min/max of the face uvs /16 (sprite fractions). alpha 0 = transparent (SpriteContents).
	bool MCPackM_Translucent(const FString& Tex, const float UVRect[4])
	{
		if (Tex.IsEmpty()) return false; // the missing sprite is the opaque missingno checker (MaterialBaker.java:34)
		const float U0 = FMath::Min(UVRect[0], UVRect[2]), U1 = FMath::Max(UVRect[0], UVRect[2]);
		const float V0 = FMath::Min(UVRect[1], UVRect[3]), V1 = FMath::Max(UVRect[1], UVRect[3]);
		int32 W = 0, H = 0;
		TArray<uint8> BGRA;
		if (!MCPackM_Pixels(Tex, W, H, BGRA)) return false; // no pixels available here: treat as opaque
		int32 X0 = FMath::Clamp((int32)FMath::FloorToFloat(U0 / 16.0f * W), 0, W - 1);
		int32 X1 = FMath::Clamp((int32)FMath::CeilToFloat(U1 / 16.0f * W) - 1, 0, W - 1);
		int32 Y0 = FMath::Clamp((int32)FMath::FloorToFloat(V0 / 16.0f * H), 0, H - 1);
		int32 Y1 = FMath::Clamp((int32)FMath::CeilToFloat(V1 / 16.0f * H) - 1, 0, H - 1);
		if (X1 < X0) X1 = X0;
		if (Y1 < Y0) Y1 = Y0;
		for (int32 Y = Y0; Y <= Y1; ++Y)
			for (int32 X = X0; X <= X1; ++X)
				if (BGRA[(int64)Y * W * 4 + (int64)X * 4 + 3] == 0) return true;
		return false;
	}

	// FaceBakery.defaultFaceUV (:26-36): from, to in 1/16 units, out [minU, minV, maxU, maxV] in 1/16 units.
	void MCPackM_DefaultUV(const float From[3], const float To[3], int32 Dir, float Out[4])
	{
		switch (Dir)
		{
		case 0: Out[0] = From[0]; Out[1] = 16.0f - To[2]; Out[2] = To[0]; Out[3] = 16.0f - From[2]; break; // DOWN
		case 1: Out[0] = From[0]; Out[1] = From[2]; Out[2] = To[0]; Out[3] = To[2]; break; // UP
		case 2: Out[0] = 16.0f - To[0]; Out[1] = 16.0f - To[1]; Out[2] = 16.0f - From[0]; Out[3] = 16.0f - From[1]; break; // NORTH
		case 3: Out[0] = From[0]; Out[1] = 16.0f - To[1]; Out[2] = To[0]; Out[3] = 16.0f - From[1]; break; // SOUTH
		case 4: Out[0] = From[2]; Out[1] = 16.0f - To[1]; Out[2] = To[2]; Out[3] = 16.0f - From[1]; break; // WEST
		default: Out[0] = 16.0f - To[2]; Out[1] = 16.0f - To[1]; Out[2] = 16.0f - From[2]; Out[3] = 16.0f - From[1]; break; // EAST
		}
	}

	// FaceBakery.bakeQuad (:76-115): per-vertex uv with the quadrant shift, winding recalculation, final facing.
	// V already in 0..1 block units (caller did select/16 + element rotation); UVRect in 1/16 units; returns false
	// when the winding cannot be recalculated (Java IllegalStateException :245 -> the model is broken).
	bool MCPackM_FillQuad(FMCPackModel& Out, FVector3f V[4], const float UVRect[4], int32 UVRot, bool bRecalc,
		int32 Tint, int32 Emission, bool bShade, const FString& Tex, bool bForceTranslucent, int32 FaceDir = -1)
	{
		float UVU[4];
		float UVV[4];
		for (int32 k = 0; k < 4; ++k)
		{
			const int32 Idx = (k + UVRot) & 3; // Quadrant.rotateVertexIndex (Quadrant.java; MCChunkMesher.cpp:91-92)
			UVU[k] = ((Idx == 0 || Idx == 1) ? UVRect[0] : UVRect[2]) / 16.0f; // CuboidFace.getVertexU :77-80, getU /16 :19
			UVV[k] = ((Idx == 0 || Idx == 3) ? UVRect[1] : UVRect[3]) / 16.0f; // getVertexV :81-83, getV /16 :23
			if (GMCPackTurn.bOn && GMCPackTurn.bUv && FaceDir >= 0) { const FVector3f T = MCPackM_ApplyRot(GMCPackTurn.UvInv[FaceDir], FVector3f(UVU[k], UVV[k], 0), FVector3f(0.5f, 0.5f, 0)); UVU[k] = T.X; UVV[k] = T.Y; } // inverseFaceTransformation
		}
		const int32 Final = MCPackM_FindFacing(FVector3f::CrossProduct(V[1] - V[0], V[2] - V[0])); // :98,173-177
		if (bRecalc && Final >= 0)
		{
			// recalculateWinding (:198-253): reorder positions and uvs into the FaceInfo order of the final facing.
			float Min[3] = { 999.0f, 999.0f, 999.0f };
			float Max[3] = { -999.0f, -999.0f, -999.0f };
			for (int32 i = 0; i < 4; ++i)
				for (int32 a = 0; a < 3; ++a)
				{
					const float C = a == 0 ? V[i].X : (a == 1 ? V[i].Y : V[i].Z);
					Min[a] = FMath::Min(Min[a], C);
					Max[a] = FMath::Max(Max[a], C);
				}
			for (int32 Vert = 0; Vert < 4; ++Vert)
			{
				const int32 Corner = GMCPackMVertOrder[Final][Vert]; // FaceInfo.fromFacing vertex order
				const float TX = (Corner & 1) != 0 ? Max[0] : Min[0];
				const float TY = (Corner & 2) != 0 ? Max[1] : Min[1];
				const float TZ = (Corner & 4) != 0 ? Max[2] : Min[2];
				int32 Swap = -1;
				for (int32 i = Vert; i < 4; ++i) // findVertex (:255-264)
					if (V[i].X == TX && V[i].Y == TY && V[i].Z == TZ) { Swap = i; break; }
				if (Swap < 0) return false; // :244-245
				if (Swap != Vert)
				{
					const FVector3f PV = V[Swap]; V[Swap] = V[Vert]; V[Vert] = PV; // swap(positions) :266-270
					const float PU = UVU[Swap]; UVU[Swap] = UVU[Vert]; UVU[Vert] = PU; // swap(uvs) :272-276
					const float WV = UVV[Swap]; UVV[Swap] = UVV[Vert]; UVV[Vert] = WV;
				}
			}
		}
		FMCPackModel::FQuad Q;
		Q.Dir = (uint8)(Final >= 0 ? Final : 1); // Objects.requireNonNullElse(finalDirection, Direction.UP) (:112)
		Q.Tint = (int8)Tint;
		Q.Emission = (uint8)Emission;
		Q.bShade = bShade;
		Q.Texture = Tex; Q.bForce = bForceTranslucent; Q.Part[0] = FMath::Min(UVRect[0], UVRect[2]) / 16.0f; Q.Part[1] = FMath::Min(UVRect[1], UVRect[3]) / 16.0f; Q.Part[2] = FMath::Max(UVRect[0], UVRect[2]) / 16.0f; Q.Part[3] = FMath::Max(UVRect[1], UVRect[3]) / 16.0f;
		Q.bTranslucent = bForceTranslucent || MCPackM_Translucent(Tex, UVRect); // force_translucent -> TRANSLUCENT without the scan (FaceBakery.java:39-40)
		for (int32 k = 0; k < 4; ++k)
		{
			Q.P[k * 3 + 0] = V[k].X;
			Q.P[k * 3 + 1] = V[k].Y;
			Q.P[k * 3 + 2] = V[k].Z;
			Q.U[k] = UVU[k];
			Q.V[k] = UVV[k];
		}
		Out.Quads.Add(MoveTemp(Q));
		return true;
	}

	// One parsed face (CuboidFace.java:15-38). Cull = cullface ordinal, -1 = none (Direction.byName, "" or unknown ->
	// null, :48-51); cullface only gates the block-state dispatch (UnbakedCuboidGeometry.java:64-68 addCulledFace/
	// addUnculledFace) — every item quad is kept and the card's struct has no cull field, so it is parsed and dropped.
	// Tint = tintindex, default -1 (:40-42, truncated like getAsInt, GsonHelper.java:186-192); Texture = the raw
	// "#..." slot string (:44-46, required); bHasUV/UV = [minU, minV, maxU, maxV] in 1/16 units (:58-73);
	// UVRot = the quadrant shift 0..3 (Quadrant.parseJson, :53-56).
	struct FMCPackMFace
	{
		int32 Dir = 0;
		int32 Cull = -1;
		int32 Tint = -1;
		FString Texture;
		bool bHasUV = false;
		float UV[4] = { 0.0f, 0.0f, 16.0f, 16.0f };
		int32 UVRot = 0;
	};

	// One parsed element (CuboidModelElement.java:21-28,53-73). From/To in 1/16 units, bounds [-16, 32] (:157-164);
	// bHasRot + Rot (rescaled) + RotOrigin (origin * 0.0625, :95-96); ShadeOverride = shade_direction_override ordinal,
	// -1 = none (:75-87); Emission = light_emission 0..15 (:60-70); Faces kept in Direction ordinal order (EnumMap).
	struct FMCPackMElement
	{
		float From[3] = { 0.0f, 0.0f, 0.0f };
		float To[3] = { 0.0f, 0.0f, 0.0f };
		bool bHasRot = false;
		float RotOrigin[3] = { 0.0f, 0.0f, 0.0f };
		FMCPackMMat3 Rot;
		int32 ShadeOverride = -1;
		int32 Emission = 0;
		TArray<FMCPackMFace> Faces;
	};

	bool MCPackM_ReadNum(const TSharedPtr<FJsonValue>& V, double& Out)
	{
		if (!V.IsValid() || V->Type != EJson::Number) return false; Out = V->AsNumber(); return true; // GsonHelper.convertToFloat/convertToInt: numbers only (GsonHelper.java:146-152,186-192)
	}

	bool MCPackM_ReadVec3(const TArray<TSharedPtr<FJsonValue>>* Arr, float Out[3]) // getVector3f (CuboidModelElement.java:166-179)
	{
		if (!Arr || Arr->Num() != 3) return false; // :168-170
		for (int32 i = 0; i < 3; ++i)
		{
			double D;
			if (!MCPackM_ReadNum((*Arr)[i], D)) return false;
			Out[i] = (float)D;
		}
		return true;
	}

	bool MCPackM_ParseFace(const TSharedPtr<FJsonValue>& V, int32 Dir, FMCPackMFace& Out)
	{
		if (!V.IsValid() || V->Type != EJson::Object) return false; // CuboidFace.java:31 json.getAsJsonObject
		const TSharedPtr<FJsonObject> FO = V->AsObject();
		Out.Dir = Dir;
		// cullface: getAsString default "" -> byName, "" or unknown -> null, no throw (CuboidFace.java:48-51)
		Out.Cull = -1;
		FString Cull;
		if (FO->TryGetStringField(TEXT("cullface"), Cull))
		{
			int32 DirOrd;
			if (MCPackM_DirByName(Cull, DirOrd)) Out.Cull = DirOrd;
		}
		else if (FO->Values.Contains(TEXT("cullface"))) return false; // non-string -> getAsString throws
		// tintindex default -1 (:40-42); number, truncated toward zero like JsonPrimitive.getAsInt
		Out.Tint = -1;
		double TintV;
		if (FO->TryGetNumberField(TEXT("tintindex"), TintV)) Out.Tint = (int32)TintV;
		// texture: required string (:44-46)
		if (!FO->TryGetStringField(TEXT("texture"), Out.Texture)) return false;
		// uv: optional, 4 numbers (:58-73)
		Out.bHasUV = false;
		const TArray<TSharedPtr<FJsonValue>>* UVArr = nullptr;
		if (FO->TryGetArrayField(TEXT("uv"), UVArr))
		{
			if (UVArr->Num() != 4) return false; // size != 4 -> throw (:64-66)
			for (int32 i = 0; i < 4; ++i)
			{
				double D;
				if (!MCPackM_ReadNum((*UVArr)[i], D)) return false;
				Out.UV[i] = (float)D;
			}
			Out.bHasUV = true;
		}
		// rotation: getAsInt default 0, truncated, then Quadrant.parseJson: value % 360 must be 0/90/180/270 (:53-56)
		Out.UVRot = 0;
		double RotV;
		if (FO->TryGetNumberField(TEXT("rotation"), RotV))
		{
			const int32 RotInt = (int32)RotV % 360; // Java int % truncates toward zero, as C++
			if (RotInt != 0 && RotInt != 90 && RotInt != 180 && RotInt != 270) return false;
			Out.UVRot = RotInt / 90;
		}
		return true;
	}

	bool MCPackM_ParseElement(const TSharedPtr<FJsonObject>& EO, FMCPackMElement& El)
	{
		// from / to: required, 3 numbers, each component within [-16, 32] (CuboidModelElement.java:55-56,157-179)
		const TArray<TSharedPtr<FJsonValue>>* FromArr = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* ToArr = nullptr;
		if (!EO->TryGetArrayField(TEXT("from"), FromArr) || !MCPackM_ReadVec3(FromArr, El.From)) return false;
		if (!EO->TryGetArrayField(TEXT("to"), ToArr) || !MCPackM_ReadVec3(ToArr, El.To)) return false;
		for (int32 i = 0; i < 3; ++i)
			if (El.From[i] < -16.0f || El.From[i] > 32.0f || El.To[i] < -16.0f || El.To[i] > 32.0f) return false; // :159
		// faces: required object (:138); unknown direction name -> throw (:148-155); EnumMap put: a repeated
		// direction key overwrites, last wins (:140-143); empty -> throw (:129-131)
		const TSharedPtr<FJsonObject>* FaceObj = nullptr;
		if (!EO->TryGetObjectField(TEXT("faces"), FaceObj)) return false;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*FaceObj)->Values)
		{
			int32 Dir;
			if (!MCPackM_DirByName(KV.Key, Dir)) return false;
			FMCPackMFace F;
			if (!MCPackM_ParseFace(KV.Value, Dir, F)) return false;
			bool bReplaced = false;
			for (FMCPackMFace& Existing : El.Faces)
				if (Existing.Dir == Dir) { Existing = F; bReplaced = true; break; }
			if (!bReplaced) El.Faces.Add(F);
		}
		if (El.Faces.Num() == 0) return false;
		for (int32 i = 1; i < El.Faces.Num(); ++i) // EnumMap iterates in Direction ordinal order
		{
			const FMCPackMFace F = El.Faces[i];
			int32 j = i - 1;
			while (j >= 0 && El.Faces[j].Dir > F.Dir) { El.Faces[j + 1] = El.Faces[j]; --j; }
			El.Faces[j + 1] = F;
		}
		// rotation: optional (:89-115)
		const TSharedPtr<FJsonObject>* RotObj = nullptr;
		if (EO->TryGetObjectField(TEXT("rotation"), RotObj))
		{
			const TArray<TSharedPtr<FJsonValue>>* OriginArr = nullptr;
			float Origin[3];
			if (!(*RotObj)->TryGetArrayField(TEXT("origin"), OriginArr) || !MCPackM_ReadVec3(OriginArr, Origin)) return false; // :95 required
			for (int32 i = 0; i < 3; ++i) El.RotOrigin[i] = Origin[i] * 0.0625f; // :96
			const TSharedPtr<FJsonValue>* AxisV = (*RotObj)->Values.Find(TEXT("axis"));
			const TSharedPtr<FJsonValue>* AngleV = (*RotObj)->Values.Find(TEXT("angle"));
			if (!AxisV && !AngleV)
			{
				// euler x/y/z, each default 0 (:103-105); none of the three present -> throw (:99-101)
				bool bAny = false;
				float Euler[3] = { 0.0f, 0.0f, 0.0f };
				static const TCHAR* const EulerKeys[3] = { TEXT("x"), TEXT("y"), TEXT("z") };
				for (int32 a = 0; a < 3; ++a)
				{
					const TSharedPtr<FJsonValue>* EV = (*RotObj)->Values.Find(EulerKeys[a]);
					if (!EV) continue;
					double D;
					if (!MCPackM_ReadNum(*EV, D)) return false;
					Euler[a] = (float)D;
					bAny = true;
				}
				if (!bAny) return false;
				// EulerXYZRotation = Matrix4f.rotationZYX(z, y, x) = Rx(x) * Ry(y) * Rz(z) (MCBlockRegistry.cpp:175-176)
				El.Rot = MCPackMMatMul(MCPackMRotAxis(0, Euler[0]), MCPackMMatMul(MCPackMRotAxis(1, Euler[1]), MCPackMRotAxis(2, Euler[2])));
			}
			else
			{
				// axis + angle (:107-111): axis is a lowercase x/y/z name, invalid -> throw (:117-125); angle required (:109)
				if (!AxisV || !AngleV) return false;
				if ((*AxisV)->Type != EJson::String) return false; // getAsString throws on non-string
				const FString AxisName = (*AxisV)->AsString().ToLower();
				const int32 Axis = AxisName == TEXT("x") ? 0 : (AxisName == TEXT("y") ? 1 : (AxisName == TEXT("z") ? 2 : -1));
				if (Axis < 0) return false;
				double Angle;
				if (!MCPackM_ReadNum(*AngleV, Angle)) return false;
				El.Rot = MCPackMRotAxis(Axis, (float)Angle); // SingleAxisRotation, right-handed about the positive axis (CuboidRotation.java:56-68)
			}
			// rescale default false (:113); non-bool -> getAsBoolean throws
			bool bRescale = false;
			if (const TSharedPtr<FJsonValue>* RescaleV = (*RotObj)->Values.Find(TEXT("rescale")))
			{
				if ((*RescaleV)->Type != EJson::Boolean) return false;
				bRescale = (*RescaleV)->AsBool();
			}
			if (bRescale)
			{
				// CuboidRotation.computeRescale: scale input axis a by 1/maxComponent (MCBlockRegistry.cpp:178-192)
				float Scale[3] = { 1.0f, 1.0f, 1.0f };
				for (int32 a = 0; a < 3; ++a)
				{
					float MaxC = 0.0f;
					for (int32 i = 0; i < 3; ++i) MaxC = FMath::Max(MaxC, FMath::Abs(El.Rot.M[i][a]));
					if (MaxC > 1e-6f) Scale[a] = 1.0f / MaxC;
				}
				for (int32 i = 0; i < 3; ++i)
					for (int32 j = 0; j < 3; ++j) El.Rot.M[i][j] *= Scale[j];
			}
			El.bHasRot = true;
		}
		// shade_direction_override: required string when present, unknown name -> throw (:75-87)
		FString SDO;
		if (EO->TryGetStringField(TEXT("shade_direction_override"), SDO))
		{
			int32 DirOrd;
			if (!MCPackM_DirByName(SDO, DirOrd)) return false;
			El.ShadeOverride = DirOrd;
		}
		else if (EO->Values.Contains(TEXT("shade_direction_override"))) return false; // non-string -> getAsString throws
		// light_emission: optional, must be a number, truncated, within 0..15 (:60-70)
		if (EO->Values.Contains(TEXT("light_emission")))
		{
			double LE;
			if (!EO->TryGetNumberField(TEXT("light_emission"), LE)) return false;
			const int32 LEv = (int32)LE;
			if (LEv < 0 || LEv > 15) return false;
			El.Emission = LEv;
		}
		return true;
	}

	// One chain node: a pack json object, or one of the built-in shapes (Builtin 1 = item/generated,
	// ItemModelGenerator.java:25 "builtin/generated"; 2 = item/handheld and 3 = block/cube, the flat-item and cube
	// templates ModelTemplates.java:214,216,8-10). The project keeps no client-jar model json — the icons are
	// pre-baked — so a parent no pack has lands on one of these three shapes or the model is missing.
	struct FMCPackMNode
	{
		FString Id;                   // lowercase "ns:path"
		TSharedPtr<FJsonObject> Obj;  // null for the built-in shapes
		int32 Builtin = 0;            // 0 none, 1 generated, 2 handheld, 3 cube
	};

	// Identifier.parse (:44-46,60-73): the first ':' splits; a leading ':' or no ':' takes the minecraft namespace
	// (DEFAULT_NAMESPACE :23). No lowercasing — uppercase is invalid, not folded. Invalid input throws
	// IdentifierException (:254-276): namespace [a-z0-9._-] and not ".." (:240-252,266-268); path [a-z0-9/._-]
	// (:230-238,262-264); the empty path is valid (:230-238 loops zero times).
	bool MCPackM_Normalize(const FString& In, FString& Out)
	{
		FString NS;
		FString Path;
		const int32 Colon = In.Find(TEXT(":"));
		if (Colon >= 0) { NS = Colon == 0 ? TEXT("minecraft") : In.Left(Colon); Path = In.Mid(Colon + 1); }
		else { NS = TEXT("minecraft"); Path = In; }
		if (NS == TEXT("..")) return false; // :241-243
		for (int32 i = 0; i < NS.Len(); ++i)
		{
			const TCHAR C = NS[i];
			if (!((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('.') || C == TEXT('_') || C == TEXT('-'))) return false; // :266-268
		}
		for (int32 i = 0; i < Path.Len(); ++i)
		{
			const TCHAR C = Path[i];
			if (!((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('.') || C == TEXT('_') || C == TEXT('-') || C == TEXT('/'))) return false; // :262-264
		}
		Out = NS + TEXT(":") + Path;
		return true;
	}

	// The parent chain, top first. A parent no pack has falls back to the built-in shapes above; a cyclic chain, a
	// json that will not parse, or a missing model -> false (ModelManager.java:160-164 logs and skips the model).
	// Every model of the client jar (Tools/build_models_txt.py), read when a pack has its first model
	const TMap<FString, FString>& MCPackM_Vanilla()
	{
		static const TMap<FString, FString> M = []
		{
			TMap<FString, FString> R; TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcmodels.txt")));
			for (const FString& L : Lines) { FString K, V; if (L.Split(TEXT("\t"), &K, &V)) R.Add(MoveTemp(K), MoveTemp(V)); }
			return R;
		}();
		return M;
	}

	bool MCPackM_LoadChain(const FString& Id, TArray<FMCPackMNode>& Out)
	{
		TSet<FString> Seen;
		FString Cur = Id;
		while (true)
		{
			FString Key;
			if (!MCPackM_Normalize(Cur, Key)) return false;
			if (Seen.Contains(Key)) return false; // cyclic parent chain
			Seen.Add(Key);
			FMCPackMNode N;
			N.Id = Key;
			const FString* Txt = GMCServerPackModelJson.Find(Key); if (!Txt) Txt = MCPackM_Vanilla().Find(Key);
			if (Txt)
			{
				TSharedPtr<FJsonValue> RootV;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(*Txt);
				if (!FJsonSerializer::Deserialize(Reader, RootV) || !RootV.IsValid() || RootV->Type != EJson::Object) return false; // FJsonObject has no Type; the root value carries it (MCServerPacks.cpp:285-291 does the same)
				TSharedPtr<FJsonObject> Root = RootV->AsObject();
				N.Obj = Root;
				// ambientocclusion: optional boolean, non-boolean -> getAsBoolean throws (CuboidModel.java:78-80);
				// the card's struct has no field for it (it only feeds shading, ResolvedModel.java:37-48, default
				// true :14), so validate and drop
				if (const TSharedPtr<FJsonValue>* AO = Root->Values.Find(TEXT("ambientocclusion")))
				{
					if ((*AO)->Type != EJson::Boolean) return false;
				}
				Out.Add(MoveTemp(N));
				// parent: default "" -> no parent (CuboidModel.java:61,74-76); non-string -> getAsString throws
				FString Parent;
				if (Root->Values.Contains(TEXT("parent")) && !Root->TryGetStringField(TEXT("parent"), Parent)) return false;
				if (Parent.IsEmpty()) return true;
				Cur = Parent;
				continue;
			}
			if (Key == TEXT("minecraft:item/generated") || Key == TEXT("minecraft:builtin/generated")) N.Builtin = 1;
			else if (Key == TEXT("minecraft:item/handheld")) N.Builtin = 2;
			else if (Key == TEXT("minecraft:block/cube")) N.Builtin = 3;
			else return false; // no pack model and no built-in shape: the model is missing
			Out.Add(MoveTemp(N));
			return true;
		}
	}

	// One element face -> one quad. FaceBakery.bakeQuad with the item ModelState: transformation() IDENTITY
	// (:138-140) and uvTransform identity (:146), so only the element rotation applies (:134-136).
	bool MCPackMBakeFace(FMCPackModel& Out, const FMCPackMElement& El, const FMCPackMFace& F, const TMap<FString, FString>& Slots, const TSet<FString>& ForceSet)
	{
		if (F.Texture.IsEmpty()) return false; // getMaterial("") -> charAt(0) throws (TextureSlots.java:41-43)
		float Rect[4];
		if (F.bHasUV)
		{
			for (int32 i = 0; i < 4; ++i) Rect[i] = F.UV[i];
		}
		else MCPackM_DefaultUV(El.From, El.To, F.Dir, Rect); // FaceBakery.java:63-66,26-36
		FVector3f V[4];
		for (int32 k = 0; k < 4; ++k)
		{
			const int32 Corner = GMCPackMVertOrder[F.Dir][k]; // FaceInfo vertex order
			FVector3f P(
				(Corner & 1) != 0 ? El.To[0] : El.From[0],
				(Corner & 2) != 0 ? El.To[1] : El.From[1],
				(Corner & 4) != 0 ? El.To[2] : El.From[2]);
			V[k] = P / 16.0f; // bakeVertex :133
			if (El.bHasRot) V[k] = MCPackM_ApplyRot(El.Rot, V[k], FVector3f(El.RotOrigin[0], El.RotOrigin[1], El.RotOrigin[2])); // :134-136
			if (GMCPackTurn.bOn) V[k] = MCPackM_ApplyRot(GMCPackTurn.M, V[k], FVector3f(0.5f)); // BLOCK_MIDDLE
		}
		FString Tex;
		bool bForce = false;
		MCPackM_ResolveSlot(F.Texture, Slots, ForceSet, Tex, bForce); // unresolved -> empty texture: the missing sprite, still a valid model (MaterialBaker.java:66-74)
		if (!MCPackM_FillQuad(Out, V, Rect, F.UVRot, !El.bHasRot, F.Tint, El.Emission, El.ShadeOverride < 0, Tex, bForce, F.Dir)) return false;
		FMCPackModel::FQuad& Q = Out.Quads.Last(); Q.ShadeDir = (int8)El.ShadeOverride; Q.Cull = (int8)F.Cull;
		if (GMCPackTurn.bOn && F.Cull >= 0) { static const FVector3f Dirs[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; Q.Cull = (int8)MCPackM_FindFacing(MCPackM_ApplyRot(GMCPackTurn.M, Dirs[F.Cull], FVector3f::ZeroVector)); }
		return true;
	}

	// UnbakedCuboidGeometry.bake (:27-72): degenerate axes skip the face groups they cannot have; every kept face
	// becomes one quad (cullface only picks addCulledFace vs addUnculledFace, :64-68 — item quads are all kept).
	bool MCPackMBakeElements(FMCPackModel& Out, const TArray<FMCPackMElement>& Elems, const TMap<FString, FString>& Slots, const TSet<FString>& ForceSet)
	{
		for (const FMCPackMElement& El : Elems)
		{
			bool bDraw[3] = { true, true, true }; // X, Y, Z face groups
			if (El.From[0] == El.To[0]) { bDraw[1] = false; bDraw[2] = false; } // :33-36
			if (El.From[1] == El.To[1]) { bDraw[0] = false; bDraw[2] = false; } // :38-41
			if (El.From[2] == El.To[2]) { bDraw[0] = false; bDraw[1] = false; } // :43-46
			if (!bDraw[0] && !bDraw[1] && !bDraw[2]) continue; // :48
			for (const FMCPackMFace& F : El.Faces) // Direction ordinal order (EnumMap)
			{
				const int32 Axis = (F.Dir == 0 || F.Dir == 1) ? 1 : ((F.Dir == 2 || F.Dir == 3) ? 2 : 0); // facing.getAxis()
				if (!bDraw[Axis]) continue; // :53-58
				if (!MCPackMBakeFace(Out, El, F, Slots, ForceSet)) return false;
			}
		}
		return true;
	}

	// ItemTransform.Deserializer (:50-58) + getVector3f (:61-78): rotation raw (:52); translation *0.0625 then
	// clamped +-5 (:54-55 — multiply first, the order matters); scale clamped +-4 (:57, MAX_SCALE :48). Field
	// absent -> default copy (:62-64); present but not an array -> getAsJsonArray throws (:66); size != 3 ->
	// throws (:67-69); components numbers only (:74).
	bool MCPackM_ParseTransform(const TSharedPtr<FJsonObject>& TO, float OutR[3], float OutT[3], float OutS[3])
	{
		float R[3] = { 0.0f, 0.0f, 0.0f };
		float T[3] = { 0.0f, 0.0f, 0.0f };
		float S[3] = { 1.0f, 1.0f, 1.0f };
		auto ReadVec = [&TO](const TCHAR* Key, float Out[3]) -> bool
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!TO->TryGetArrayField(Key, Arr))
			{
				if (TO->Values.Contains(Key)) return false; // present but not an array -> getAsJsonArray throws (:66)
				return true; // absent -> default (:62-64)
			}
			if (Arr->Num() != 3) return false; // size != 3 -> throw (:67-69)
			for (int32 i = 0; i < 3; ++i)
			{
				double D;
				if (!MCPackM_ReadNum((*Arr)[i], D)) return false; // convertToFloat: numbers only (:74)
				Out[i] = (float)D;
			}
			return true;
		};
		if (!ReadVec(TEXT("rotation"), R) || !ReadVec(TEXT("translation"), T) || !ReadVec(TEXT("scale"), S)) return false;
		for (int32 i = 0; i < 3; ++i)
		{
			OutR[i] = R[i];
			OutT[i] = FMath::Clamp(T[i] * 0.0625f, -5.0f, 5.0f); // :54-55
			OutS[i] = FMath::Clamp(S[i], -4.0f, 4.0f); // :57
		}
		return true;
	}

	// ItemModelGenerator.bakeSideFaces (:97-183): the extruded picture rim. The HashSet dedup of getSideFaces is a
	// no-op here — a SpritePicture is one frame and the four builders always differ in facing (:188-192) — and the
	// output order is irrelevant, every SideFace bakes independently (:113-182).
	bool MCPackMBakeSideFaces(FMCPackModel& Out, const FString& Tex, int32 Layer, int32 W, int32 H, const TArray<uint8>& BGRA, bool bForce)
	{
		struct FSide { int32 Side; int32 SX; int32 SY; int32 EX; int32 EY; }; // SideFace record (:348-349)
		struct FBuilder
		{
			int32 Side;
			TArray<FSide>* List;
			int32 X0 = 0;
			int32 Y0 = 0;
			int32 Run = 0;
			void Mark(int32 X, int32 Y, bool bEdge) // markEdge (:286-297)
			{
				if (bEdge)
				{
					if (Run == 0) { X0 = X; Y0 = Y; } // length == 0 -> start (:288-291)
					++Run;
				}
				else Flush(); // otherwise flush unconditionally (:294-295)
			}
			void Flush() // flush (:299-314)
			{
				if (Run == 0) return;
				const bool bHorizontal = Side == 0 || Side == 1; // isHorizontal: DOWN or UP (:343-345)
				FSide F;
				F.Side = Side;
				F.SX = X0;
				F.SY = Y0;
				F.EX = bHorizontal ? X0 + Run - 1 : X0; // :308
				F.EY = bHorizontal ? Y0 : Y0 + Run - 1; // :309
				List->Add(F);
				Run = 0; // :312
			}
		};
		const float XScale = 16.0f / (float)W; // :105
		const float YScale = 16.0f / (float)H; // :106
		const float LayerOffset = 0.001f * (float)Layer; // LAYER_OFFSET :34, layerOffset :109
		const float MinZ = 7.5f - LayerOffset; // MIN_Z :27, :110
		const float MaxZ = 8.5f + LayerOffset; // MAX_Z :28, :111
		auto IsTr = [&BGRA, W, H](int32 X, int32 Y) // isTransparent (:270-272): out of bounds is transparent
		{
			if (X < 0 || Y < 0 || X >= W || Y >= H) return true;
			return BGRA[(int64)Y * W * 4 + (int64)X * 4 + 3] == 0;
		};
		TArray<FSide> Sides;
		TArray<bool> LeftEdges;
		TArray<bool> RightEdges;
		LeftEdges.SetNumZeroed(W * H); // :193-194
		RightEdges.SetNumZeroed(W * H);
		FBuilder Top{ 0, &Sides };   // :189-192, the four builders in SideDirection order
		FBuilder Bottom{ 1, &Sides };
		FBuilder LeftB{ 2, &Sides };
		FBuilder RightB{ 3, &Sides };
		for (int32 Y = 0; Y < H; ++Y) // addTopAndBottomFaces (:215-239)
		{
			bool bLeftOpaque = false; // :216
			for (int32 X = 0; X < W; ++X)
			{
				const bool bThisOpaque = !IsTr(X, Y); // :219
				Top.Mark(X, Y, bThisOpaque && IsTr(X, Y - 1));    // UP step (0, 1, 0) -> neighbour y - 1 (:220,267)
				Bottom.Mark(X, Y, bThisOpaque && IsTr(X, Y + 1)); // DOWN step (0, -1, 0) -> neighbour y + 1 (:221)
				if (bLeftOpaque != bThisOpaque) // :222-230
				{
					if (bThisOpaque) LeftEdges[X + Y * W] = true;
					else RightEdges[X - 1 + Y * W] = true; // x - 1 >= 0: the else needs bLeftOpaque, set at an earlier x
					bLeftOpaque = bThisOpaque;
				}
			}
			if (bLeftOpaque) RightEdges[W - 1 + Y * W] = true; // row end (:233-235)
			Top.Flush();  // :237-238, per row
			Bottom.Flush();
		}
		for (int32 X = 0; X < W; ++X) // addLeftAndRightFaces (:252-261)
		{
			for (int32 Y = 0; Y < H; ++Y)
			{
				const int32 Idx = X + Y * W; // :254
				LeftB.Mark(X, Y, LeftEdges[Idx]);   // :255
				RightB.Mark(X, Y, RightEdges[Idx]); // :256
			}
			LeftB.Flush();  // :259-260, per column
			RightB.Flush();
		}
		static const int32 StepX[4] = { 0, 0, 1, -1 }; // Direction steps of UP, DOWN, EAST, WEST (SideDirection :327-331:
		static const int32 StepY[4] = { 1, -1, 0, 0 }; // LEFT is EAST, RIGHT is WEST; the steps feed :153-156)
		static const int32 FaceDir[4] = { 1, 0, 5, 4 }; // Direction.UP, DOWN, EAST, WEST ordinals (:181, MCDIR order)
		for (const FSide& SF : Sides)
		{
			const bool bHorizontal = SF.Side == 0 || SF.Side == 1;
			float SX = (float)SF.SX; // :115-118 the SideFace ints become floats
			float SY = (float)SF.SY;
			float EX = (float)SF.EX;
			float EY = (float)SF.EY;
			const float U0 = SX + 0.01f; // UV_SHRINK :32, u0 :119 — computed before the adjustment switch below
			const float U1 = EX + 1.0f - 0.01f; // :120
			float V0 = 0.0f;
			float V1 = 0.0f;
			if (bHorizontal) { V0 = SY + 0.01f; V1 = EY + 1.0f - 0.01f; } // :123-126
			else { V0 = EY + 1.0f - 0.01f; V1 = SY + 0.01f; } // :127-128
			switch (SF.Side) // :131-147
			{
			case 0: ++EX; break;                        // UP
			case 1: ++EX; ++SY; ++EY; break;            // DOWN
			case 2: ++EY; break;                        // LEFT
			default: ++SX; ++EX; ++EY; break;           // RIGHT
			}
			SX *= XScale; EX *= XScale; SY *= YScale; EY *= YScale; // :149-152
			SX -= (float)StepX[SF.Side] * LayerOffset; EX -= (float)StepX[SF.Side] * LayerOffset; // :153-156
			SY -= (float)StepY[SF.Side] * LayerOffset; EY -= (float)StepY[SF.Side] * LayerOffset;
			SY = 16.0f - SY; EY = 16.0f - EY; // :157-158
			float From[3] = { 0.0f, 0.0f, 0.0f };
			float To[3] = { 0.0f, 0.0f, 0.0f };
			switch (SF.Side) // from/to per side (:159-178)
			{
			case 0: From[0] = SX; From[1] = SY; From[2] = MinZ; To[0] = EX; To[1] = SY; To[2] = MaxZ; break; // UP
			case 1: From[0] = SX; From[1] = EY; From[2] = MinZ; To[0] = EX; To[1] = EY; To[2] = MaxZ; break; // DOWN
			case 2: From[0] = SX; From[1] = SY; From[2] = MinZ; To[0] = SX; To[1] = EY; To[2] = MaxZ; break; // LEFT
			default: From[0] = EX; From[1] = SY; From[2] = MinZ; To[0] = EX; To[1] = EY; To[2] = MaxZ; break; // RIGHT
			}
			const float Rect[4] = { U0 * XScale, V0 * YScale, U1 * XScale, V1 * YScale }; // :180
			FVector3f V[4];
			for (int32 k = 0; k < 4; ++k)
			{
				const int32 Corner = GMCPackMVertOrder[FaceDir[SF.Side]][k];
				V[k] = FVector3f(
					(Corner & 1) != 0 ? To[0] : From[0],
					(Corner & 2) != 0 ? To[1] : From[1],
					(Corner & 4) != 0 ? To[2] : From[2]) / 16.0f; // bakeVertex :133, elementRotation null (:181)
			}
			// Tint is the layerIndex (ItemLayerKey.compute :321), shade override null -> shaded, light emission 0.
			// elementRotation null -> the winding recalculation runs (FaceBakery.java:99-101).
			if (!MCPackM_FillQuad(Out, V, Rect, 0, true, Layer, 0, true, Tex, bForce)) return false;
		}
		return true;
	}

	// ItemModelGenerator.bake (:51-81) + bakeExtrudedSprite (:83-95): layers 0..4 until one does not resolve
	// (textureSlots.getMaterial null -> break, :55-60), per layer the south and north slab faces and the extruded
	// rim. A texture neither the packs nor the jar sprite store know has no pixels here (Java would extrude the
	// missing-sprite contents), so its rim is skipped. No layer resolving at all -> QuadCollection.EMPTY (:76-80),
	// a valid model with no quads.
	bool MCPackMBakeGenerated(FMCPackModel& Out, const TMap<FString, FString>& Slots, const TSet<FString>& ForceSet)
	{
		const float From[3] = { 0.0f, 0.0f, 7.51f }; // :90
		const float To[3] = { 16.0f, 16.0f, 8.49f }; // :91
		const float SouthUV[4] = { 0.0f, 0.0f, 16.0f, 16.0f }; // SOUTH_FACE_UVS :30
		const float NorthUV[4] = { 16.0f, 0.0f, 0.0f, 16.0f }; // NORTH_FACE_UVS :31
		for (int32 Layer = 0; Layer < 5; ++Layer) // LAYERS layer0..4 :26, loop :55
		{
			FString Tex;
			bool bForce = false;
			if (!MCPackM_ResolveSlot(FString::Printf(TEXT("layer%d"), Layer), Slots, ForceSet, Tex, bForce)) break; // :57-60
			for (int32 F = 0; F < 2; ++F) // SOUTH then NORTH (:92-93), Quadrant.R0, elementRotation null
			{
				const int32 Dir = F == 0 ? 3 : 2; // Direction.SOUTH, Direction.NORTH ordinals
				const float* Rect = F == 0 ? SouthUV : NorthUV;
				FVector3f V[4];
				for (int32 k = 0; k < 4; ++k)
				{
					const int32 Corner = GMCPackMVertOrder[Dir][k];
					V[k] = FVector3f(
						(Corner & 1) != 0 ? To[0] : From[0],
						(Corner & 2) != 0 ? To[1] : From[1],
						(Corner & 4) != 0 ? To[2] : From[2]) / 16.0f; // bakeVertex :133
				}
				// Tint is the layerIndex (ItemLayerKey.compute :321), shade override null -> shaded, light emission 0.
				if (!MCPackM_FillQuad(Out, V, Rect, 0, true, Layer, 0, true, Tex, bForce)) return false;
			}
			int32 PW = 0;
			int32 PH = 0;
			TArray<uint8> BGRA;
			if (MCPackM_Pixels(Tex, PW, PH, BGRA))
			{
				if (!MCPackMBakeSideFaces(Out, Tex, Layer, PW, PH, BGRA, bForce)) return false;
			}
		}
		return true;
	}

	// The built-in block/cube shape: one full 16^3 element, one face per direction reading that direction's slot
	// (the CUBE template's slots, ModelTemplates.java:8-10 with the TextureSlot.java:18-23 ids; the template parent
	// chain is data-generation sugar with no runtime effect). No display transforms — ItemModelGenerator and the
	// cube template never override transforms() (UnbakedModel default null) — and default gui_light SIDE
	// (ResolvedModel.java:15). Unresolved slots bake missing-sprite quads and the model stays valid
	// (MaterialBaker.java:66-74). Cullface stays unset: the card's struct has no cull field and cullface only
	// gates the block-state dispatch (UnbakedCuboidGeometry.java:64-68).
	bool MCPackMBakeCube(FMCPackModel& Out, const TMap<FString, FString>& Slots, const TSet<FString>& ForceSet)
	{
		TArray<FMCPackMElement> Elems;
		Elems.Add(FMCPackMElement());
		FMCPackMElement& El = Elems[0];
		El.To[0] = 16.0f;
		El.To[1] = 16.0f;
		El.To[2] = 16.0f;
		for (int32 D = 0; D < 6; ++D) // Direction ordinal order, as the EnumMap iterates (UnbakedCuboidGeometry.java:50-68)
		{
			FMCPackMFace F;
			F.Dir = D;
			F.Texture = FString(TEXT("#")) + GMCPackMDirNames[D];
			El.Faces.Add(F);
		}
		return MCPackMBakeElements(Out, Elems, Slots, ForceSet);
	}

	// MCPackM_Bake: the whole chain — slot map (topmost wins), gui_light, display transforms (validate every field
	// the chain has, then pick per context), then the topmost geometry. False = broken model (the caller logs once
	// and gives nullptr).
	bool MCPackM_Bake(const FString& Id, FMCPackModel& Out)
	{
		TArray<FMCPackMNode> Chain;
		if (!MCPackM_LoadChain(Id, Chain)) return false;
		// Slot map: top -> bottom, first put wins (TextureSlots.Resolver :102-157 reverse-iterates so the topmost
		// put survives). Values: "#ref" raw (parseEntry :56-57), plain string -> Identifier (Material.CODEC),
		// object {sprite, force_translucent} (Material.java:11-17); anything else fails the codec -> broken model.
		TMap<FString, FString> Slots;
		TSet<FString> ForceSet;
		for (const FMCPackMNode& N : Chain)
		{
			if (N.Builtin == 1 || N.Builtin == 2)
			{
				if (!Slots.Contains(TEXT("particle"))) Slots.Add(TEXT("particle"), TEXT("#layer0")); // TEXTURE_SLOTS :29
			}
			if (!N.Obj.IsValid()) continue;
			const TSharedPtr<FJsonObject>* TexObj = nullptr;
			if (!N.Obj->TryGetObjectField(TEXT("textures"), TexObj))
			{
				if (N.Obj->Values.Contains(TEXT("textures"))) return false; // non-object -> getAsJsonObject throws (CuboidModel.java:65-72)
				continue; // absent -> TextureSlots.Data.EMPTY (:70)
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*TexObj)->Values)
			{
				if (Slots.Contains(KV.Key)) continue; // topmost wins
				if (KV.Value->Type == EJson::String)
				{
					const FString Raw = KV.Value->AsString();
					if (Raw.StartsWith(TEXT("#"))) Slots.Add(KV.Key, Raw); // Reference, raw target (parseEntry :56-57)
					else
					{
						FString Norm;
						if (!MCPackM_Normalize(Raw, Norm)) return false; // Material.CODEC: Identifier.parse throws on invalid
						Slots.Add(KV.Key, Norm);
					}
				}
				else if (KV.Value->Type == EJson::Object)
				{
					const TSharedPtr<FJsonObject> MatObj = KV.Value->AsObject();
					FString Sprite;
					if (!MatObj->TryGetStringField(TEXT("sprite"), Sprite)) return false; // sprite required (Material.java:13)
					const TSharedPtr<FJsonValue>* FV = MatObj->Values.Find(TEXT("force_translucent"));
					if (FV && (*FV)->Type != EJson::Boolean) return false; // optional bool, non-bool -> getAsBoolean throws (:14)
					FString Norm;
					if (!MCPackM_Normalize(Sprite, Norm)) return false; // the sprite is an Identifier, "#" is no valid char
					if (FV && (*FV)->AsBool()) ForceSet.Add(KV.Key);
					Slots.Add(KV.Key, Norm);
				}
				else return false; // number/bool/array/null: neither Reference nor Material.CODEC parses it (parseEntry :55-61)
			}
		}
		// gui_light: default SIDE (ResolvedModel.java:15,54-64; CuboidModel.java:56-59 absent -> null, the walk
		// continues); generated and handheld are FRONT (ItemModelGenerator.java:47-49); unknown name -> getByName
		// throws (UnbakedModel.java:46-54); non-string -> getAsString throws (CuboidModel.java:58).
		Out.bBlockLight = true;
		for (const FMCPackMNode& N : Chain)
		{
			if (N.Builtin == 1 || N.Builtin == 2) { Out.bBlockLight = false; break; }
			if (!N.Obj.IsValid() || !N.Obj->Values.Contains(TEXT("gui_light"))) continue;
			FString GL;
			if (!N.Obj->TryGetStringField(TEXT("gui_light"), GL)) return false;
			if (GL == TEXT("front")) { Out.bBlockLight = false; break; }
			if (GL == TEXT("side")) { Out.bBlockLight = true; break; }
			return false;
		}
		// Display transforms: ItemDisplayContext names (ItemDisplayContext.java:9-18); NONE has no json field and
		// stays the identity (ItemTransforms.getTransform :45). ItemTransforms.Deserializer (:49-76) deserializes
		// EVERY present field, so a bad field anywhere in the chain fails the whole model — validate all first.
		static const TCHAR* const CtxNames[MCPackMCtxCount] = {
			TEXT("none"), TEXT("thirdperson_lefthand"), TEXT("thirdperson_righthand"), TEXT("firstperson_lefthand"),
			TEXT("firstperson_righthand"), TEXT("head"), TEXT("gui"), TEXT("ground"), TEXT("fixed"), TEXT("on_shelf")
		};
		for (const FMCPackMNode& N : Chain)
		{
			if (!N.Obj.IsValid()) continue;
			const TSharedPtr<FJsonObject>* Disp = nullptr;
			if (N.Obj->Values.Contains(TEXT("display")) && !N.Obj->TryGetObjectField(TEXT("display"), Disp)) return false; // non-object -> getAsJsonObject throws (CuboidModel.java:51-53)
			if (!Disp || !Disp->IsValid()) continue; // transforms null (:50-54)
			for (int32 C2 = 1; C2 < MCPackMCtxCount; ++C2)
			{
				const TSharedPtr<FJsonValue>* Fld = (*Disp)->Values.Find(CtxNames[C2]);
				if (!Fld) continue;
				if ((*Fld)->Type != EJson::Object) return false; // ItemTransform.deserialize :51 getAsJsonObject
				float VR[3] = { 0.0f, 0.0f, 0.0f };
				float VT[3] = { 0.0f, 0.0f, 0.0f };
				float VS[3] = { 0.0f, 0.0f, 0.0f };
				if (!MCPackM_ParseTransform((*Fld)->AsObject(), VR, VT, VS)) return false;
			}
		}
		// Then pick per context: a left-hand context copies the right-hand field when its own is absent
		// (ItemTransforms.java:54-56,60-62 — the reference compare against the NO_TRANSFORM singleton equals field
		// presence, deserialize always constructs :74); first non-NO_TRANSFORM from the top wins
		// (ResolvedModel.findTopTransform :100-114).
		for (int32 C = 1; C < MCPackMCtxCount; ++C)
		{
			const int32 RightCtx = C == 1 ? 2 : (C == 3 ? 4 : -1);
			for (const FMCPackMNode& N : Chain)
			{
				if (!N.Obj.IsValid()) continue;
				const TSharedPtr<FJsonObject>* Disp = nullptr;
				if (N.Obj->Values.Contains(TEXT("display")) && !N.Obj->TryGetObjectField(TEXT("display"), Disp)) return false;
				if (!Disp || !Disp->IsValid()) continue;
				const TSharedPtr<FJsonValue>* Field = (*Disp)->Values.Find(CtxNames[C]);
				const TSharedPtr<FJsonValue>* FieldR = RightCtx >= 0 ? (*Disp)->Values.Find(CtxNames[RightCtx]) : nullptr;
				const TSharedPtr<FJsonValue>* Use = Field ? Field : FieldR;
				if (!Use) continue; // absent -> NO_TRANSFORM singleton -> next model down (ItemTransforms.java:72-75)
				if ((*Use)->Type != EJson::Object) return false;
				float TR[3] = { 0.0f, 0.0f, 0.0f };
				float TT[3] = { 0.0f, 0.0f, 0.0f };
				float TS[3] = { 0.0f, 0.0f, 0.0f };
				if (!MCPackM_ParseTransform((*Use)->AsObject(), TR, TT, TS)) return false;
				for (int32 i = 0; i < 3; ++i) { Out.R[C][i] = TR[i]; Out.T[C][i] = TT[i]; Out.S[C][i] = TS[i]; }
				break; // first non-NO_TRANSFORM from the top (ResolvedModel.java:100-114)
			}
		}
		for (const FMCPackMNode& N : Chain) if (bool bAO = true; N.Obj.IsValid() && N.Obj->TryGetBoolField(TEXT("ambientocclusion"), bAO)) { Out.bAO = bAO; break; }
		// Geometry: the topmost model with geometry wins (ResolvedModel.findTopGeometry :71-82); no geometry
		// anywhere is UnbakedGeometry.EMPTY, not an error (:81) -> a valid model with no quads.
		for (const FMCPackMNode& N : Chain)
		{
			if (N.Builtin == 1 || N.Builtin == 2) return MCPackMBakeGenerated(Out, Slots, ForceSet);
			if (N.Builtin == 3) return MCPackMBakeCube(Out, Slots, ForceSet);
			if (!N.Obj.IsValid()) continue;
			if (!N.Obj->Values.Contains(TEXT("elements"))) continue; // absent -> null geometry -> next (CuboidModel.java:82-85)
			const TArray<TSharedPtr<FJsonValue>>* ElemArr = nullptr;
			if (!N.Obj->TryGetArrayField(TEXT("elements"), ElemArr)) return false; // non-array -> getAsJsonArray throws (:89)
			TArray<FMCPackMElement> Elems;
			for (const TSharedPtr<FJsonValue>& EV : *ElemArr)
			{
				if (!EV.IsValid() || EV->Type != EJson::Object) return false; // a non-object element throws (:90)
				FMCPackMElement El;
				if (!MCPackM_ParseElement(EV->AsObject(), El)) return false;
				Elems.Add(MoveTemp(El));
			}
			return MCPackMBakeElements(Out, Elems, Slots, ForceSet); // an empty array -> an empty valid model (:93)
		}
		return true; // no geometry anywhere: EMPTY (ResolvedModel.java:81)
	}

} // namespace

// MCPackModel_Find (MCPackModels.h:55): the baked model for "ns:path", cached; the cache is emptied by
// MCPackModels_Clear when the packs change. A broken or missing model logs once and gives nullptr.
const FMCPackModel* MCPackModel_Find(const FString& Id)
{
	FString Key;
	if (!MCPackM_Normalize(Id, Key)) return nullptr; // Identifier.parse would throw (Identifier.java:254-276); no log, a caller bug
	if (const TUniquePtr<FMCPackModel>* P = GMCPackModelCache.Find(Key)) return (*P).Get();
	FMCPackModel Model;
	if (!MCPackM_Bake(Key, Model))
	{
		if (!GMCPackModelLogged.Contains(Key))
		{
			GMCPackModelLogged.Add(Key);
			UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot load model %s"), *Key);
		}
		return nullptr;
	}
	TUniquePtr<FMCPackModel>& Slot = GMCPackModelCache.FindOrAdd(Key);
	Slot = MakeUnique<FMCPackModel>(MoveTemp(Model));
	return Slot.Get();
}

bool MCPackModel_BakeBlock(const FString& Id, int32 X, int32 Y, int32 Z, bool bUvLock, FMCPackModel& Out)
{
	FString Key; if (!MCPackM_Normalize(Id, Key)) return false; FMCPackMTurn T; T.bOn = (X | Y | Z) != 0; T.bUv = bUvLock;
	T.M = MCPackMMatMul(MCPackMRotAxis(2, -90.0f * Z), MCPackMMatMul(MCPackMRotAxis(1, -90.0f * Y), MCPackMRotAxis(0, -90.0f * X))); // Quadrant.fromXYZAngles: x first
	if (T.bOn && bUvLock) // BlockMath.getFaceTransformation, turned back
	{
		const FMCPackMMat3 Out6[6] = { MCPackMRotAxis(0, 90), MCPackMRotAxis(0, -90), MCPackMRotAxis(1, 180), MCPackMRotAxis(1, 0), MCPackMRotAxis(1, -90), MCPackMRotAxis(1, 90) }, In6[6] = { MCPackMRotAxis(0, -90), MCPackMRotAxis(0, 90), MCPackMRotAxis(1, -180), MCPackMRotAxis(1, 0), MCPackMRotAxis(1, 90), MCPackMRotAxis(1, -90) };
		const FMCPackMMat3 Back = MCPackMMatMul(MCPackMRotAxis(0, 90.0f * X), MCPackMMatMul(MCPackMRotAxis(1, 90.0f * Y), MCPackMRotAxis(2, 90.0f * Z)));
		for (int32 d = 0; d < 6; ++d) { const FMCPackMMat3 Act = MCPackMMatMul(T.M, Out6[d]); const int32 Side = FMath::Max(0, MCPackM_FindFacing(MCPackM_ApplyRot(Act, FVector3f(0, 0, 1), FVector3f::ZeroVector))); T.UvInv[d] = MCPackMMatMul(In6[d], MCPackMMatMul(Back, Out6[Side])); } // (In[side] * M * Out[d]) turned back = In[d] * M^-1 * Out[side]
	}
	TGuardValue<FMCPackMTurn> G(GMCPackTurn, T); return MCPackM_Bake(Key, Out);
}

TSet<FString> MCPackModels_Changed()
{
	TSet<FString> R; for (const auto& K : GMCServerPackModelJson) if (!K.Key.Contains(TEXT("|"))) R.Add(K.Key); if (!R.Num()) return R;
	TArray<TPair<FString, FString>> Parent; for (const auto& V : MCPackM_Vanilla()) { const int32 A = V.Value.Find(TEXT("\"parent\":\""), ESearchCase::CaseSensitive); if (A < 0) continue; const int32 E = V.Value.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, A + 10); FString P; if (E > A && MCPackM_Normalize(V.Value.Mid(A + 10, E - A - 10), P)) Parent.Emplace(V.Key, P); }
	for (bool bMore = true; bMore;) { bMore = false; for (const auto& P : Parent) if (R.Contains(P.Value) && !R.Contains(P.Key)) { R.Add(P.Key); bMore = true; } } return R;
}

bool MCPackModel_UsesPack(const FString& Id) // the model or one of its parents comes from a pack
{
	TArray<FMCPackMNode> Chain; MCPackM_LoadChain(Id, Chain); for (const FMCPackMNode& N : Chain) if (GMCServerPackModelJson.Contains(N.Id)) return true; return GMCServerPackModelJson.Contains(Id);
}

// MCPackModels_Clear (MCPackModels.h:58): called when the pack set changes (MCServerPacks.cpp), so a model baked
// from old pack json is never returned again.
void MCPackModels_Clear()
{
	GMCPackModelCache.Empty();
	GMCPackModelLogged.Empty();
}