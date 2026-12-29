// MCPackItems.cpp, see MCPackItems.h.
#include "World/MCPackItems.h"
#include "Net/MCRegistryData.h"
#include "World/MCPackModels.h"
#include "World/MCEnvironment.h"
#include "Net/MCServerPacks.h"
#include "Net/MCConnection.h"
#include "Player/MCHand.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCItemDecor.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCArmorLooks.h"
#include "Generated/MCItemIcons.generated.h"
#include "Framework/Application/SlateApplication.h"
#include "Player/MCOptions.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Sound/MCSoundLoops.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

bool MCPackModel_UsesPack(const FString& Id); // World/MCPackModels.cpp

namespace
{
	using FObj = TSharedPtr<FJsonObject>;
	struct FMCPackDef { FObj Model; bool bPack = false, bOversized = false; };
	TMap<FString, FMCPackDef> GMCPackDefs;

	const TMap<FString, FString>& MCPackI_Vanilla()
	{
		static const TMap<FString, FString> M = []
		{
			TMap<FString, FString> R; TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcitemdefs.txt")));
			for (const FString& L : Lines) { FString K, V; if (L.Split(TEXT("\t"), &K, &V)) R.Add(MoveTemp(K), MoveTemp(V)); }
			return R;
		}();
		return M;
	}
	FString MCPackI_Full(const FString& Id) { return Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id; }
	FString MCPackI_Short(FString Id) { Id.RemoveFromStart(TEXT("minecraft:")); return Id; }
	FString MCPackI_Str(const FObj& O, const TCHAR* K) { FString S; O->TryGetStringField(K, S); return S; }
	double MCPackI_Num(const FObj& O, const TCHAR* K, double D) { double V; return O->TryGetNumberField(K, V) ? V : D; }
	bool MCPackI_Bool(const FObj& O, const TCHAR* K, bool D) { bool V; return O->TryGetBoolField(K, V) ? V : D; }
	FObj MCPackI_Child(const FObj& O, const TCHAR* K) { const FObj* V = nullptr; return O->TryGetObjectField(K, V) && V ? *V : FObj(); }

	bool MCPackI_AnyPack(const FObj& O) // a model of the definition comes from a pack
	{
		if (!O) return false;
		if (MCPackI_Short(MCPackI_Str(O, TEXT("type"))) == TEXT("model")) return MCPackModel_UsesPack(MCPackI_Full(MCPackI_Str(O, TEXT("model"))));
		for (const TCHAR* K : { TEXT("on_true"), TEXT("on_false"), TEXT("fallback") }) if (MCPackI_AnyPack(MCPackI_Child(O, K))) return true;
		for (const TCHAR* K : { TEXT("models"), TEXT("cases"), TEXT("entries") })
		{
			const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (!O->TryGetArrayField(K, A)) continue;
			for (const auto& V : *A) { const FObj* E = nullptr; if (V->TryGetObject(E) && MCPackI_AnyPack(FCString::Strcmp(K, TEXT("models")) ? MCPackI_Child(*E, TEXT("model")) : *E)) return true; }
		}
		return false;
	}

	const FMCPackDef& MCPackI_Def(const FString& Id)
	{
		if (const FMCPackDef* D = GMCPackDefs.Find(Id)) return *D;
		FMCPackDef D; const FString* T = GMCServerPackModelJson.Find(TEXT("items|") + Id); D.bPack = T != nullptr; if (!T) T = MCPackI_Vanilla().Find(Id);
		if (T)
		{
			FObj Root; const TSharedRef<TJsonReader<>> R = TJsonReaderFactory<>::Create(*T);
			if (FJsonSerializer::Deserialize(R, Root) && Root) { D.Model = MCPackI_Child(Root, TEXT("model")); D.bOversized = MCPackI_Bool(Root, TEXT("oversized_in_gui"), false); }
			if (!D.Model) UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot read item definition %s"), *Id);
			if (!D.bPack) D.bPack = MCPackI_AnyPack(D.Model);
		}
		return GMCPackDefs.Add(Id, MoveTemp(D));
	}

	FQuat4d MCPackI_Quat(const FObj& O, const TCHAR* K) // ExtraCodecs.QUATERNIONF: [x, y, z, w] or { angle, axis }
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (O->TryGetArrayField(K, A) && A->Num() == 4) return FQuat4d((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber(), (*A)[3]->AsNumber()).GetNormalized();
		if (const FObj Q = MCPackI_Child(O, K)) if (Q->TryGetArrayField(TEXT("axis"), A) && A->Num() == 3) return FQuat4d(FVector3d((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber()).GetSafeNormal(), MCPackI_Num(Q, TEXT("angle"), 0));
		return FQuat4d::Identity;
	}
	FMatrix44d MCPackI_Mul(const FMatrix44d& A, const FMatrix44d& B) { FMatrix44d R; for (int32 r = 0; r < 4; ++r) for (int32 c = 0; c < 4; ++c) { double V = 0; for (int32 k = 0; k < 4; ++k) V += A.M[r][k] * B.M[k][c]; R.M[r][c] = V; } return R; }
	FMatrix44d MCPackI_Rot(const FQuat4d& Q)
	{
		FMatrix44d R = FMatrix44d::Identity; const FVector3d X = Q.RotateVector(FVector3d(1, 0, 0)), Y = Q.RotateVector(FVector3d(0, 1, 0)), Z = Q.RotateVector(FVector3d(0, 0, 1));
		for (int32 r = 0; r < 3; ++r) { R.M[r][0] = X[r]; R.M[r][1] = Y[r]; R.M[r][2] = Z[r]; } return R;
	}
	FMatrix44d MCPackI_Local(const FMatrix44d& Parent, const FObj& O) // Transformation.compose(parent, transformation): translation, left_rotation, scale, right_rotation
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(TEXT("transformation"), A) && A->Num() == 16) { FMatrix44d M; for (int32 i = 0; i < 16; ++i) M.M[i / 4][i % 4] = (*A)[i]->AsNumber(); return MCPackI_Mul(Parent, M); } // MATRIX4F: row by row
		const FObj T = MCPackI_Child(O, TEXT("transformation")); if (!T) return Parent;
		auto Vec = [&T](const TCHAR* K, double D) { const TArray<TSharedPtr<FJsonValue>>* V = nullptr; return T->TryGetArrayField(K, V) && V->Num() == 3 ? FVector3d((*V)[0]->AsNumber(), (*V)[1]->AsNumber(), (*V)[2]->AsNumber()) : FVector3d(D); };
		const FVector3d Tr = Vec(TEXT("translation"), 0), Sc = Vec(TEXT("scale"), 1); FMatrix44d MT = FMatrix44d::Identity, MS = FMatrix44d::Identity;
		for (int32 i = 0; i < 3; ++i) { MT.M[i][3] = Tr[i]; MS.M[i][i] = Sc[i]; }
		return MCPackI_Mul(Parent, MCPackI_Mul(MCPackI_Mul(MT, MCPackI_Rot(MCPackI_Quat(T, TEXT("left_rotation")))), MCPackI_Mul(MS, MCPackI_Rot(MCPackI_Quat(T, TEXT("right_rotation"))))));
	}

	bool MCPackI_CaseText(const TSharedPtr<FJsonValue>& V, FString& Out) // a "when" value as the text MCPackI_Text gives
	{
		if (!V) return false; if (V->Type == EJson::Number) { const double D = V->AsNumber(); Out = D == FMath::FloorToDouble(D) ? FString::Printf(TEXT("%lld"), (int64)D) : FString::SanitizeFloat(D); return true; }
		if (V->Type == EJson::Boolean) { Out = V->AsBool() ? TEXT("true") : TEXT("false"); return true; } return V->TryGetString(Out);
	}
	bool MCPackI_Bounds(const FObj& O, const TCHAR* K, int32 V) // MinMaxBounds.Ints: absent, a number, or { min, max }
	{
		double D; if (O->TryGetNumberField(K, D)) return V == (int32)D; const FObj B = MCPackI_Child(O, K); return !B || (V >= MCPackI_Num(B, TEXT("min"), -MAX_dbl) && V <= MCPackI_Num(B, TEXT("max"), MAX_dbl));
	}
	bool MCPackI_InSet(const FObj& O, const TCHAR* K, const FString& Name) // a holder set without tags: absent, one name, or a list
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(K); if (!V) return true; FString T; if (V->TryGetString(T)) return MCPackI_Full(T) == MCPackI_Full(Name);
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (V->TryGetArray(A)) for (const auto& X : *A) if (X->TryGetString(T) && MCPackI_Full(T) == MCPackI_Full(Name)) return true; return false;
	}
	bool MCPackI_Predicate(const FString& Type, const TSharedPtr<FJsonValue>& Value, const FMCPackItemState& S) // DataComponentPredicate
	{
		const FObj* Vo = nullptr; const FObj O = Value && Value->TryGetObject(Vo) ? *Vo : MakeShared<FJsonObject>();
		if (Type == TEXT("damage")) return S.MaxDamage > 0 && MCPackI_Bounds(O, TEXT("durability"), S.MaxDamage - S.Damage) && MCPackI_Bounds(O, TEXT("damage"), S.Damage);
		if (Type == TEXT("trim")) return !S.Trim.IsEmpty() && MCPackI_InSet(O, TEXT("material"), S.Trim);
		if (Type == TEXT("enchantments") || Type == TEXT("stored_enchantments"))
		{
			static const TMap<FString, int32> None; const TMap<FString, int32>& Have = !S.Comps ? None : Type == TEXT("enchantments") ? S.Comps->Enchants : S.Comps->Stored; const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
			if (Value && Value->TryGetArray(A)) for (const auto& X : *A) { const FObj* E = nullptr; bool bIn = false; if (X->TryGetObject(E)) for (const auto& H : Have) bIn |= MCPackI_InSet(*E, TEXT("enchantments"), H.Key) && MCPackI_Bounds(*E, TEXT("levels"), H.Value); if (!bIn) return false; }
			return S.Comps && (S.Comps->Has.Contains(Type) || Type == TEXT("enchantments"));
		}
		return S.Comps && S.Comps->Has.Contains(Type) && O->Values.Num() == 0; // the other ones: "is it there"
	}

	bool MCPackI_Condition(const FObj& O, const FMCPackItemState& S)
	{
		const FString P = MCPackI_Short(MCPackI_Str(O, TEXT("property"))); const int32 I = (int32)MCPackI_Num(O, TEXT("index"), 0);
		if (P == TEXT("custom_model_data")) return S.Comps && S.Comps->Flags.IsValidIndex(I) && S.Comps->Flags[I];
		if (P == TEXT("using_item")) return S.UseTicks >= 0;
		if (P == TEXT("broken")) return S.MaxDamage > 0 && S.Damage >= S.MaxDamage - 1; // nextDamageWillBreak
		if (P == TEXT("damaged")) return S.MaxDamage > 0 && S.Damage > 0;
		if (P == TEXT("fishing_rod/cast")) return S.bRodCast;
		if (P == TEXT("bundle/has_selected_item")) return S.bBundlePick;
		if (P == TEXT("selected")) return S.bSelected;
		if (P == TEXT("carried")) return S.bCarried;
		if (P == TEXT("view_entity")) return S.bOwn;
		if (P == TEXT("extended_view")) return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown();
		if (P == TEXT("has_component"))
		{
			const FString C = MCPackI_Short(MCPackI_Str(O, TEXT("component"))); if (S.Comps && S.Comps->Has.Contains(C)) return true;
			if (S.Comps && S.Comps->Gone.Contains(C) || MCPackI_Bool(O, TEXT("ignore_default"), false)) return false;
			return (C == TEXT("damage") || C == TEXT("max_damage")) ? S.MaxDamage > 0 : C == TEXT("max_stack_size") || C == TEXT("rarity") || C == TEXT("item_name") || C == TEXT("item_model") || C == TEXT("lore") || C == TEXT("enchantments") || C == TEXT("attribute_modifiers") || C == TEXT("repair_cost"); // the defaults every item has (DataComponents.COMMON_ITEM_COMPONENTS)
		}
		if (P == TEXT("keybind_down")) { const APlayerController* PC = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWorld() ? GEngine->GameViewport->GetWorld()->GetFirstPlayerController() : nullptr; return PC && PC->IsInputKeyDown(MCBoundKey(*MCPackI_Str(O, TEXT("keybind")))); }
		if (P == TEXT("component")) return MCPackI_Predicate(MCPackI_Short(MCPackI_Str(O, TEXT("predicate"))), O->TryGetField(TEXT("value")), S);
		return false;
	}

	float MCPackI_Number(const FObj& O, const FMCPackItemState& S)
	{
		const FString P = MCPackI_Short(MCPackI_Str(O, TEXT("property"))); const int32 I = (int32)MCPackI_Num(O, TEXT("index"), 0); const bool bNorm = MCPackI_Bool(O, TEXT("normalize"), true);
		if (P == TEXT("custom_model_data")) return S.Comps && S.Comps->Floats.IsValidIndex(I) ? S.Comps->Floats[I] : 0.0f;
		if (P == TEXT("damage")) return S.MaxDamage <= 0 ? 0.0f : bNorm ? FMath::Clamp((float)S.Damage / S.MaxDamage, 0.0f, 1.0f) : (float)FMath::Clamp(S.Damage, 0, S.MaxDamage);
		if (P == TEXT("count")) { const int32 Mx = FMath::Max(1, MCItem_MaxStack(S.ItemId)); return bNorm ? FMath::Clamp((float)S.Count / Mx, 0.0f, 1.0f) : (float)FMath::Clamp(S.Count, 0, Mx); }
		if (P == TEXT("cooldown")) return S.Cooldown;
		if (P == TEXT("bundle/fullness")) return S.BundleFull;
		if (P == TEXT("use_duration")) return S.UseTicks < 0 ? 0.0f : MCPackI_Bool(O, TEXT("remaining"), false) ? (float)S.UseLeft : (float)S.UseTicks;
		if (P == TEXT("use_cycle")) return S.UseTicks < 0 ? 0.0f : FMath::Fmod((float)S.UseLeft, (float)MCPackI_Num(O, TEXT("period"), 1.0));
		if (P == TEXT("crossbow/pull")) return S.Charged || S.UseTicks < 0 ? 0.0f : S.UseTicks / S.ChargeTicks;
		if (P == TEXT("time")) { const FString Q = MCPackI_Str(O, TEXT("source")); return Q == TEXT("moon_phase") ? FMCEnvironment::Get().MoonPhase() / 8.0f : Q == TEXT("random") ? FMath::FRand() : GMCHand.Clock(); }
		if (P == TEXT("compass")) { const FString Q = MCPackI_Str(O, TEXT("target")); return Q == TEXT("none") ? FMath::FRand() : GMCHand.CompassTo(Q == TEXT("recovery") ? GMCHand.Recovery : GMCHand.Spawn); }
		return 0.0f;
	}

	bool MCPackI_Text(const FObj& O, const FMCPackItemState& S, EMCItemContext Ctx, FString& V)
	{
		static const TCHAR* const Names[] = { TEXT("none"), TEXT("thirdperson_lefthand"), TEXT("thirdperson_righthand"), TEXT("firstperson_lefthand"), TEXT("firstperson_righthand"), TEXT("head"), TEXT("gui"), TEXT("ground"), TEXT("fixed"), TEXT("on_shelf") };
		const FString P = MCPackI_Short(MCPackI_Str(O, TEXT("property"))); const int32 I = (int32)MCPackI_Num(O, TEXT("index"), 0);
		if (P == TEXT("display_context")) { V = Names[FMath::Min<int32>((int32)Ctx, 9)]; return true; }
		if (P == TEXT("custom_model_data")) { if (!S.Comps || !S.Comps->Strings.IsValidIndex(I)) return false; V = S.Comps->Strings[I]; return true; }
		if (P == TEXT("charge_type")) { V = S.Charged == 2 ? TEXT("rocket") : S.Charged ? TEXT("arrow") : TEXT("none"); return true; }
		if (P == TEXT("trim_material")) { V = S.Trim; return !V.IsEmpty(); }
		if (P == TEXT("main_hand")) { if (!S.bOwn) return false; V = GMCHud.MainArm != 0 ? TEXT("right") : TEXT("left"); return true; }
		if (P == TEXT("block_state")) { const FString* B = S.Comps ? S.Comps->BlockState.Find(MCPackI_Str(O, TEXT("block_state_property"))) : nullptr; if (!B) return false; V = *B; return true; }
		if (P == TEXT("context_entity_type")) { V = TEXT("player"); return S.bOwn; }
		if (P == TEXT("context_dimension")) { V = GMCHand.Dim; return !V.IsEmpty(); }
		if (P == TEXT("local_time")) // the game's own files use MM-dd; the other common letters of a date pattern
		{
			const FDateTime N = FDateTime::Now(); const FString F = MCPackI_Str(O, TEXT("pattern"));
			for (int32 i = 0; i < F.Len();)
			{
				const TCHAR C = F[i]; int32 n = 0; while (i < F.Len() && F[i] == C) { ++i; ++n; }
				const int32 X = C == TEXT('M') ? N.GetMonth() : C == TEXT('d') ? N.GetDay() : C == TEXT('H') ? N.GetHour() : C == TEXT('m') ? N.GetMinute() : C == TEXT('s') ? N.GetSecond() : C == TEXT('y') ? (n == 2 ? N.GetYear() % 100 : N.GetYear()) : -1;
				if (X < 0) while (n--) V.AppendChar(C); else V += FString::Printf(TEXT("%0*d"), n, X);
			}
			return true;
		}
		if (P == TEXT("component"))
		{
			const FString C = MCPackI_Short(MCPackI_Str(O, TEXT("component"))); if (C == TEXT("damage") && S.MaxDamage > 0) { V = FString::FromInt(S.Damage); return true; }
			if (const FString* W = S.Comps ? S.Comps->Values.Find(C) : nullptr) { V = *W; return true; } if (C == TEXT("item_model") || C == TEXT("item_name")) { V = MCPackI_Full(MCItemModels::NameOf(S.ItemId)); return true; }
		}
		return false;
	}

	uint32 MCPackI_Color(const FObj& O, const TCHAR* K) // ExtraCodecs.RGB_COLOR_CODEC: a number or three floats
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(K, A) && A->Num() >= 3) { uint32 V = 0xFF; for (int32 i = 0; i < 3; ++i) V = V << 8 | (uint32)FMath::Clamp(FMath::FloorToInt32((*A)[i]->AsNumber() * 255.0), 0, 255); return V; }
		return (uint32)(int64)MCPackI_Num(O, K, -1.0);
	}
	uint32 MCPackI_Tint(const FObj& O, const FMCPackItemState& S, const FMCItemTints* T)
	{
		const FString Ty = MCPackI_Short(MCPackI_Str(O, TEXT("type"))); const uint32 Def = MCPackI_Color(O, TEXT("default")), A = 0xFF000000u;
		if (Ty == TEXT("constant")) return MCPackI_Color(O, TEXT("value"));
		if (Ty == TEXT("custom_model_data")) { const int32 I = (int32)MCPackI_Num(O, TEXT("index"), 0); return (S.Comps && S.Comps->Colors.IsValidIndex(I) ? (uint32)S.Comps->Colors[I] : Def) | A; }
		if (Ty == TEXT("dye")) return T && T->Dye >= 0 ? (uint32)T->Dye | A : Def;
		if (Ty == TEXT("potion")) return (T && T->PotionColor >= 0 ? (uint32)T->PotionColor : Def) | A;
		if (Ty == TEXT("firework"))
		{
			const int32 N = T ? T->FireworkColors.Num() : 0; if (!N) return Def; int32 C[3] = {};
			for (int32 V : T->FireworkColors) { C[0] += V >> 16 & 255; C[1] += V >> 8 & 255; C[2] += V & 255; }
			return A | (uint32)(C[0] / N) << 16 | (uint32)(C[1] / N) << 8 | (uint32)(C[2] / N);
		}
		if (Ty == TEXT("grass")) return T && T->Grass >= 0 ? (uint32)T->Grass | A : 0xFF7CBD6Bu; // GrassColor.get(0.5, 1.0), the values all of the game's files use
		if (Ty == TEXT("team")) return (T && T->Team >= 0 ? (uint32)T->Team : Def) | A;
		return 0xFFFFFFFFu;
	}

	int32 MCPackI_Special(const FObj& M, int32 Own) // the item whose special renderer this names
	{
		if (!M) return Own; const FString T = MCPackI_Short(MCPackI_Str(M, TEXT("type"))), X = MCPackI_Short(MCPackI_Str(M, TEXT("texture"))); FString N = T;
		if (T == TEXT("banner")) N = MCPackI_Str(M, TEXT("color")) + TEXT("_banner");
		else if (T == TEXT("head")) { const FString K = MCPackI_Str(M, TEXT("kind")); N = K + (K.Contains(TEXT("skeleton")) ? TEXT("_skull") : TEXT("_head")); }
		else if (T == TEXT("shulker_box")) N = X == TEXT("shulker") ? T : X.Mid(8) + TEXT("_shulker_box");
		else if (T == TEXT("chest")) N = X == TEXT("ender") ? TEXT("ender_chest") : X == TEXT("trapped") ? TEXT("trapped_chest") : TEXT("chest");
		const int32 Id = MCItemModels::IdOf(N); return Id >= 0 ? Id : Own;
	}

	const FMCPackModel* MCPackI_Missing() // MissingItemModel: a full cube with the purple and black picture
	{
		static const FMCPackModel M = []
		{
			FMCPackModel R; R.bBlockLight = true;
			static const float F[6][12] = { { 0,0,1, 0,0,0, 1,0,0, 1,0,1 }, { 0,1,0, 0,1,1, 1,1,1, 1,1,0 }, { 1,1,0, 1,0,0, 0,0,0, 0,1,0 }, { 0,1,1, 0,0,1, 1,0,1, 1,1,1 }, { 0,1,0, 0,0,0, 0,0,1, 0,1,1 }, { 1,1,1, 1,0,1, 1,0,0, 1,1,0 } };
			for (int32 d = 0; d < 6; ++d) { FMCPackModel::FQuad Q; Q.Dir = d; FMemory::Memcpy(Q.P, F[d], sizeof(Q.P)); const float U[4] = { 0, 0, 1, 1 }, V[4] = { 0, 1, 1, 0 }; FMemory::Memcpy(Q.U, U, 16); FMemory::Memcpy(Q.V, V, 16); R.Quads.Add(Q); }
			return R;
		}();
		return &M;
	}

	void MCPackI_Walk(const FObj& O, const FMCPackItemState& S, const FMCItemTints* T, EMCItemContext Ctx, const FMatrix44d& Parent, TArray<FMCPackItemLayer>& Out, int32 Depth)
	{
		if (Depth > 64) return;
		if (!O) { FMCPackItemLayer L; L.Model = MCPackI_Missing(); L.Local = Parent; Out.Add(L); return; } // no fallback = the missing model
		const FString Ty = MCPackI_Short(MCPackI_Str(O, TEXT("type"))); const FMatrix44d M = MCPackI_Local(Parent, O);
		if (Ty == TEXT("model"))
		{
			FMCPackItemLayer L; L.Model = MCPackModel_Find(MCPackI_Str(O, TEXT("model"))); if (!L.Model) L.Model = MCPackI_Missing(); L.Local = M;
			const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (O->TryGetArrayField(TEXT("tints"), A)) for (const auto& V : *A) { const FObj* E = nullptr; L.Tints.Add(V->TryGetObject(E) ? MCPackI_Tint(*E, S, T) : 0xFFFFFFFFu); }
			Out.Add(MoveTemp(L));
		}
		else if (Ty == TEXT("special")) { FMCPackItemLayer L; L.VanillaId = MCPackI_Special(MCPackI_Child(O, TEXT("model")), S.ItemId); Out.Add(L); }
		else if (Ty == TEXT("composite"))
		{
			const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (O->TryGetArrayField(TEXT("models"), A)) for (const auto& V : *A) { const FObj* E = nullptr; if (V->TryGetObject(E)) MCPackI_Walk(*E, S, T, Ctx, M, Out, Depth + 1); }
		}
		else if (Ty == TEXT("condition")) MCPackI_Walk(MCPackI_Child(O, MCPackI_Condition(O, S) ? TEXT("on_true") : TEXT("on_false")), S, T, Ctx, M, Out, Depth + 1);
		else if (Ty == TEXT("range_dispatch"))
		{
			const float V = MCPackI_Number(O, S) * (float)MCPackI_Num(O, TEXT("scale"), 1.0); FObj Pick; float Best = -MAX_flt; // the last of the highest threshold not above the value
			const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (!FMath::IsNaN(V) && O->TryGetArrayField(TEXT("entries"), A)) for (const auto& W : *A) { const FObj* E = nullptr; if (!W->TryGetObject(E)) continue; const float H = (float)MCPackI_Num(*E, TEXT("threshold"), 0); if (H <= V && H >= Best) { Best = H; Pick = MCPackI_Child(*E, TEXT("model")); } }
			MCPackI_Walk(Pick ? Pick : MCPackI_Child(O, TEXT("fallback")), S, T, Ctx, M, Out, Depth + 1);
		}
		else if (Ty == TEXT("select"))
		{
			FString V; FObj Pick; const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
			if (MCPackI_Text(O, S, Ctx, V) && O->TryGetArrayField(TEXT("cases"), A)) for (const auto& W : *A)
			{
				const FObj* E = nullptr; if (Pick || !W->TryGetObject(E)) continue; const TArray<TSharedPtr<FJsonValue>>* L = nullptr; const FString N = MCPackI_Short(V);
				if ((*E)->TryGetArrayField(TEXT("when"), L)) { for (const auto& X : *L) { FString Y; if (MCPackI_CaseText(X, Y) && MCPackI_Short(Y).Equals(N, ESearchCase::CaseSensitive)) { Pick = MCPackI_Child(*E, TEXT("model")); break; } } }
				else if (FString Y; MCPackI_CaseText((*E)->TryGetField(TEXT("when")), Y) && MCPackI_Short(Y).Equals(N, ESearchCase::CaseSensitive)) Pick = MCPackI_Child(*E, TEXT("model"));
			}
			MCPackI_Walk(Pick ? Pick : MCPackI_Child(O, TEXT("fallback")), S, T, Ctx, M, Out, Depth + 1);
		}
		// empty and bundle/selected_item draw nothing here; the bundle's picked item is drawn by MCItemBundle_Draw
	}
}

bool MCPackItem_Active(const TSharedPtr<FMCPackComps>& Comps) { return GMCServerPackModelJson.Num() > 0 || (Comps && !Comps->Model.IsEmpty()); }

bool MCPackItem_Resolve(const FMCPackItemState& S, const FMCItemTints* Tint, EMCItemContext Ctx, TArray<FMCPackItemLayer>& Out, uint32* Hash)
{
	if (S.ItemId < 0 || !MCPackItem_Active(S.Comps)) return false;
	const FString Own = MCPackI_Full(MCItemModels::NameOf(S.ItemId)), Id = S.Comps && !S.Comps->Model.IsEmpty() ? MCPackI_Full(S.Comps->Model) : Own;
	const FMCPackDef& D = MCPackI_Def(Id); if (!D.bPack && D.Model && Id == Own) return false;
	MCPackI_Walk(D.Model, S, Tint, Ctx, FMatrix44d::Identity, Out, 0);
	if (Hash) { uint32 H = 2166136261u; for (const FMCPackItemLayer& L : Out) { H = HashCombine(H, HashCombine(GetTypeHash(L.Model), (uint32)L.VanillaId)); for (uint32 T : L.Tints) H = HashCombine(H, T); H = HashCombine(H, FCrc::MemCrc32(&L.Local, sizeof(L.Local))); } *Hash = H; }
	return true;
}

bool MCPackItem_Oversized(int32 ViewId, const FMCItemTints* Tint)
{
	const FMCPackItemState S = Tint && Tint->Pack ? *Tint->Pack : MCPackItem_Default(ViewId); if (S.ItemId < 0 || !MCPackItem_Active(S.Comps)) return false; // no definition of the plain game asks for it
	return MCPackI_Def(S.Comps && !S.Comps->Model.IsEmpty() ? MCPackI_Full(S.Comps->Model) : MCPackI_Full(MCItemModels::NameOf(S.ItemId))).bOversized;
}

FMCPackItemState MCPackItem_Default(int32 ViewId)
{
	FMCPackItemState S; S.ItemId = ViewId; FString N = MCItemModels::NameOf(ViewId), B; if (N.Split(TEXT("@"), &B, nullptr)) S.ItemId = MCItemModels::IdOf(B); return S;
}

TSharedPtr<FMCPackItemState> MCPackItem_Make(int32 ItemId, int32 Count, int32 Damage, int32 MaxDamage, int32 Charged, const FString& Trim, const TSharedPtr<FMCPackComps>& Comps)
{
	if (!MCPackItem_Active(Comps)) return nullptr;
	TSharedPtr<FMCPackItemState> S = MakeShared<FMCPackItemState>(); S->ItemId = ItemId; S->Count = Count; S->Damage = Damage; S->MaxDamage = MaxDamage > 0 ? MaxDamage : (ItemId >= 0 && ItemId < (int32)MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[ItemId] : 0); S->Charged = Charged; S->Trim = Trim; S->Comps = Comps; return S;
}

// ItemStack.hasFoil: the component decides, else an enchantment or the item itself (its own ENCHANTMENT_GLINT_OVERRIDE)
static bool MCPackI_Foil(bool bFoil, int32 ItemId, const TSharedPtr<FMCPackComps>& C) { return C && C->Values.Contains(TEXT("enchantment_glint_override")) ? bFoil : bFoil || MCItemModels::HasFoil(ItemId); }
FMCItemTints MCPackItem_Tints(const FMCEquipItem& It) { return MCPackItem_With(MCItemModels::TintsOf(It.Dye, It.bHasPotion, It.PotionColor, It.FireworkExplosion, It.bFoil, It.BannerPatterns, It.BaseColor), It); }
FMCItemTints MCPackItem_Tints(const FMCMetaValue& It) { return MCPackItem_With(MCItemModels::TintsOf(It.Dye, It.bHasPotion, It.PotionColor, It.FireworkExplosion, It.bFoil, It.BannerPatterns, It.BaseColor), It); }
FMCItemTints MCPackItem_With(FMCItemTints T, const FMCEquipItem& It, int32 UseTicks)
{
	T.bFoil = MCPackI_Foil(T.bFoil, It.ItemId, It.Pack); T.Trim = It.TrimMaterial; T.Comps = It.Pack;
	T.Pack = MCPackItem_Make(It.ItemId, It.Count, It.Damage, 0, It.Charged, It.TrimMaterial, It.Pack); if (T.Pack) { T.Pack->UseTicks = UseTicks; T.Pack->UseLeft = FMath::Max(0, 72000 - UseTicks); } return T;
}
FMCItemTints MCPackItem_With(FMCItemTints T, const FMCMetaValue& It) { T.bFoil = MCPackI_Foil(T.bFoil, It.ItemId, It.Pack); T.Trim = It.Trim; T.Comps = It.Pack; T.Pack = MCPackItem_Make(It.ItemId, It.ItemCount, (int32)It.LongVal, 0, 0, It.Trim, It.Pack); return T; }
FMCItemTints MCPackItem_With(FMCItemTints T, const FMCHudState::FSlot& It, bool bUse, bool bCarried)
{
	T.Trim = It.Ext.TrimMaterial; T.Comps = It.Ext.Pack;
	T.Pack = MCPackItem_Make(It.ItemId, It.Count, It.Damage, It.MaxDamage, It.Ext.Charged, It.Ext.TrimMaterial, It.Ext.Pack); if (!T.Pack) return T;
	FMCPackItemState& S = *T.Pack; S.bOwn = true; S.bCarried = bCarried; S.ChargeTicks = FMath::Max(1.0f, It.Ext.CrossbowTime * 20.0f); S.bBundlePick = It.Ext.BundleSelected >= 0;
	if (bUse && GMCHand.bUsing) { S.UseTicks = GMCHand.UsedTicks(); S.UseLeft = GMCHand.UseRemaining; }
	const auto Same = [&It](const FMCHudState::FSlot& O) { return &O == &It || (O.ItemId == It.ItemId && O.Count == It.Count && O.Damage == It.Damage && O.Ext == It.Ext); };
	S.bSelected = !bCarried && Same(MCHandItem(0));
	if (GMCHand.bFishing) S.bRodCast = Same(MCHandItem(MCItemModels::NameOf(MCHandItem(0).ItemId) == TEXT("fishing_rod") ? 0 : 1)); // FishingHookRenderer.getHoldingArm
	S.Cooldown = GMCHud.Cooldowns.Percent(MCItemCooldownGroup(MCPackI_Full(MCItemModels::NameOf(It.ItemId)), MCItemCooldownPatchGroup(It.Ext.Patch)), 0.0f); return T;
}

bool MCPackItem_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA)
{
	FString Plain = Name; Plain.RemoveFromStart(TEXT("minecraft:")); if (!Plain.IsEmpty() && (MCItemModels::PackPicture(Name, W, H, BGRA) || MCItemModels::SpritePicture(Plain, W, H, BGRA))) return true;
	W = H = 16; BGRA.SetNumUninitialized(16 * 16 * 4); // MissingTextureAtlasSprite: 0xFFF800F8 and black
	for (int32 i = 0; i < 256; ++i) { const bool b = (i % 16 < 8) != (i / 16 < 8); BGRA[i * 4] = BGRA[i * 4 + 2] = b ? 0xF8 : 0; BGRA[i * 4 + 1] = 0; BGRA[i * 4 + 3] = 255; }
	return true;
}

FString MCPackItem_EquipAsset(const FMCEquipItem& It)
{
	if (It.Pack && It.Pack->bEquip) return MCPackI_Short(It.Pack->EquipAsset); if (It.Pack && It.Pack->Gone.Contains(TEXT("equippable"))) return FString();
	return MCArmor_AssetOfItem(MCItemModels::NameOf(It.ItemId));
}

FString MCPackItem_EquipSlot(const FMCEquipItem& It, const FString& ItemSlot)
{
	static const TCHAR* const Names[] = { TEXT("mainhand"), TEXT("feet"), TEXT("legs"), TEXT("chest"), TEXT("head"), TEXT("offhand"), TEXT("body"), TEXT("saddle") };
	return It.Pack && It.Pack->bEquip ? FString(Names[FMath::Clamp(It.Pack->EquipSlot, 0, 7)]) : ItemSlot;
}

// The use data of one stack: its own components over those of the item (ItemStack.getUseAnimation / getUseDuration / getSwingAnimation).
FMCItemUse FMCItemUse::OfSlot(const FMCHudState::FSlot& S)
{
	FMCItemUse U = Of(S.ItemId); if (U.Use == TootHorn) if (const FNbtTag* D = MCReg_At(TEXT("instrument"), S.Ext.Instrument)) U.UseTicks = FMath::FloorToInt32((float)MCReg_Num(D, TEXT("use_duration"), 7.0) * 20.0f); // InstrumentItem.getUseDuration
	const FMCPackComps* C = S.Ext.Pack.Get(); if (!C) return U;
	if (C->bConsume) { U.Use = (uint8)C->ConsumeAnim; U.UseTicks = (int32)(C->ConsumeSeconds * 20.0f); }
	else if (C->Gone.Contains(TEXT("consumable")) && (U.Use == Eat || U.Use == Drink)) { U.Use = None; U.UseTicks = 0; }
	if (C->bBlocks && !C->bConsume) { U.Use = Block; U.UseTicks = 72000; } else if (C->Gone.Contains(TEXT("blocks_attacks")) && U.Use == Block) { U.Use = None; U.UseTicks = 0; }
	if (C->AttackType >= 0) { U.AttackSwing = (uint8)C->AttackType; U.AttackTicks = C->AttackTicks; }
	if (C->InteractType >= 0) { U.InteractSwing = (uint8)C->InteractType; U.InteractTicks = C->InteractTicks; }
	return U;
}

void MCPackItems_Clear() { GMCPackDefs.Empty(); }
