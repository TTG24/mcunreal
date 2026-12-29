#include "Gui/MCMenuRules.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCStackFacts.h"
#include "Gui/MCScreen.h"
#include "Net/MCConnection.h"
#include "Net/MCItemHash.h"
#include "Net/MCRecipeSync.h"
#include "Net/MCTagStore.h"
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp
bool MCConnection_StackFromPatch(const UMCConnection* Conn, int32 ItemId, int32 Count, const TArray<uint8>& Patch, FMCHudState::FSlot& Out); // MCConnection.cpp

namespace
{
	using FMCRuleStack = FMCHudState::FSlot;
	TMap<FString, TSet<int32>> GMenuSets; // RecipePropertySet by name
	FMCRuleStack GMenuIn[3];                // inputs of the open menu when its result was last worked out or the click began

	struct FMenuPatch // a DataComponentPatch taken apart: raw value bytes by type id
	{
		TArray<TPair<int32, TArray<uint8>>> Added; TArray<int32> Gone;
		bool Read(FMCReader& R)
		{
			const int32 Pos = R.ReadVarInt(); const int32 Neg = R.ReadVarInt(); if (Pos < 0 || Neg < 0 || Pos + Neg > R.RawSize()) return false;
			for (int32 i = 0; i < Pos; ++i)
			{
				const int32 Id = R.ReadVarInt(); if (Id < 0 || Id >= (int32)MCItemIcons::GCompTypeCount) return false; const int32 From = R.Tell(); int32 Hash = 0; bool bExact = true;
				if (!MCItemHash_Component(R, UTF8_TO_TCHAR(MCItemIcons::GCompTypes[Id].Name), Hash, bExact)) return false; Added.Emplace(Id, TArray<uint8>(R.RawPtr() + From, R.Tell() - From));
			}
			for (int32 i = 0; i < Neg; ++i) Gone.Add(R.ReadVarInt());
			return true;
		}
		bool Read(const TArray<uint8>& Patch) { if (!Patch.Num()) return true; FMCReader R(Patch.GetData(), Patch.Num()); return Read(R); }
		const TArray<uint8>* Find(int32 Id) const { for (const TPair<int32, TArray<uint8>>& A : Added) if (A.Key == Id) return &A.Value; return nullptr; }
		void Put(int32 Id, const TArray<uint8>& V, bool bDefault) { Added.RemoveAll([Id](const TPair<int32, TArray<uint8>>& A) { return A.Key == Id; }); Gone.Remove(Id); if (!bDefault) Added.Emplace(Id, V); }
		void PutInt(int32 Id, int32 V, int32 Default) { FMCWriter W; W.WriteVarInt(V); Put(Id, W.Data, V == Default); }
		TArray<uint8> Write() const
		{
			if (!Added.Num() && !Gone.Num()) return TArray<uint8>(); FMCWriter W; W.WriteVarInt(Added.Num()); W.WriteVarInt(Gone.Num());
			for (const TPair<int32, TArray<uint8>>& A : Added) { W.WriteVarInt(A.Key); W.Data.Append(A.Value); } for (const int32 G : Gone) W.WriteVarInt(G); return W.Data;
		}
	};

	bool MenuFilled(const FMCRuleStack* S) { return S && S->Count > 0 && S->ItemId >= 0; }
	bool MenuFilled(int32 Slot) { return MenuFilled(MCScreen_GetSlot(Slot)); }
	bool MenuIs(const FMCRuleStack& S, const TCHAR* Name) { return S.Count > 0 && MCItemModels::NameOf(S.ItemId) == Name; }
	bool MenuTag(const FMCRuleStack& S, const TCHAR* Tag) { return S.Count > 0 && GMCTags.Has(TEXT("minecraft:item"), FString(TEXT("minecraft:")) + Tag, S.ItemId); }
	bool MenuFits(const FMCRuleStack& S) { const FString& N = MCItemModels::NameOf(S.ItemId); return N != TEXT("shulker_box") && !N.EndsWith(TEXT("_shulker_box")); }
	bool MenuCreative() { return GMCScr.Conn && GMCScr.Conn->IsInstabuild(); }
	void MenuTidy(FMCRuleStack& S) { if (S.Count <= 0) S = FMCRuleStack(); }
	FMCRuleStack MenuSplit(FMCRuleStack& S, int32 N) { FMCRuleStack Out = S; Out.Count = FMath::Min(N, S.Count); S.Count -= Out.Count; MenuTidy(S); MenuTidy(Out); return Out; }
	void MenuShrink(int32 Slot, int32 N) { if (FMCRuleStack* S = MCScreen_GetSlot(Slot)) { S->Count -= N; MenuTidy(*S); } }
	void MenuClear(int32 Slot) { if (FMCRuleStack* S = MCScreen_GetSlot(Slot)) *S = FMCRuleStack(); }
	int16& MenuData(int32 Id) { return GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId).FindOrAdd(Id); }

	bool MenuDamageable(const FMCRuleStack& S) { return MCMenu_Has(S, MCC_MAX_DAMAGE) && !MCMenu_Has(S, MCC_UNBREAKABLE) && MCMenu_Has(S, MCC_DAMAGE); } // isDamageableItem
	bool MenuStackable(const FMCRuleStack& S) { return MCMenu_MaxStack(S) > 1 && !(S.Damage > 0 && MenuDamageable(S)); }
	bool MenuEnchants(const FMCRuleStack& S, int32 Comp, TArray<int32>* OutIds = nullptr) // a non-empty ItemEnchantments: map(enchantment, level)
	{
		if (!S.Ext.Patch.Num()) return false; FMenuPatch P; if (!P.Read(S.Ext.Patch)) return false; const TArray<uint8>* V = P.Find(Comp); if (!V || !V->Num()) return false;
		FMCReader R(V->GetData(), V->Num()); const int32 N = R.ReadVarInt(); if (OutIds) for (int32 i = 0; i < N && !R.Eof(); ++i) { OutIds->Add(R.ReadVarInt()); R.ReadVarInt(); } return N > 0;
	}
	// An enchantment of the server's registry: its own data when the server sent some, else the vanilla one (the entry came from a known pack).
	struct FMenuEnchant { int32 Id = -1; FString Name; const FNbtTag* Data = nullptr; const MCMenuRulesGen::FEnchant* Own = nullptr; };
	FMenuEnchant MenuEnchantOf(int32 Id)
	{
		FMenuEnchant E; E.Id = Id; E.Name = MCEntity_RegistryName(TEXT("minecraft:enchantment"), Id); if (!E.Name.Contains(TEXT(":"))) E.Name = TEXT("minecraft:") + E.Name;
		if (GMCScr.Conn && GMCScr.Conn->EntityStore.Registries) if (const auto* All = GMCScr.Conn->EntityStore.Registries->Find(TEXT("minecraft:enchantment")); All && All->IsValidIndex(Id) && (*All)[Id].Value.Type == ENbtType::Compound) E.Data = &(*All)[Id].Value;
		if (!E.Data) for (const MCMenuRulesGen::FEnchant& G : MCMenuRulesGen::GEnchants) if (E.Name.Mid(10) == UTF8_TO_TCHAR(G.Name)) E.Own = &G;
		return E;
	}
	bool MenuInSet(const FString& Entry, const TCHAR* Reg, int32 Id, const FString& Name) { const bool bTag = Entry.StartsWith(TEXT("#")); FString N = bTag ? Entry.Mid(1) : Entry; if (N.IsEmpty()) return false; if (!N.Contains(TEXT(":"))) N = TEXT("minecraft:") + N; return bTag ? GMCTags.Has(Reg, N, Id) : N == Name; }
	bool MenuInSet(const FNbtTag* T, const TCHAR* Reg, int32 Id, const FString& Name) // HolderSetCodec: "#tag", one name or a list of names
	{
		if (!T) return false; if (T->Type == ENbtType::String) return MenuInSet(T->Str, Reg, Id, Name); for (const TUniquePtr<FNbtTag>& P : T->List) if (P && P->Type == ENbtType::String && MenuInSet(P->Str, Reg, Id, Name)) return true; return false;
	}
	int32 MenuNbtInt(const FNbtTag* T, int32 Default) { return !T ? Default : T->Type == ENbtType::Int ? T->I : T->Type == ENbtType::Byte ? T->B : T->Type == ENbtType::Short ? T->S : Default; }
	int32 MenuEnchantMax(const FMenuEnchant& E) { return E.Data ? MenuNbtInt(E.Data->Find(TEXT("max_level")), 1) : E.Own ? E.Own->MaxLevel : 255; }
	int32 MenuEnchantFee(const FMenuEnchant& E) { return E.Data ? MenuNbtInt(E.Data->Find(TEXT("anvil_cost")), 0) : E.Own ? E.Own->AnvilCost : 0; }
	bool MenuEnchantFits(const FMenuEnchant& E, int32 ItemId) { const FString Item = TEXT("minecraft:") + MCItemModels::NameOf(ItemId); return E.Data ? MenuInSet(E.Data->Find(TEXT("supported_items")), TEXT("minecraft:item"), ItemId, Item) : E.Own && MenuInSet(FString(UTF8_TO_TCHAR(E.Own->Supported)), TEXT("minecraft:item"), ItemId, Item); }
	bool MenuEnchantExcludes(const FMenuEnchant& E, const FMenuEnchant& O) { return E.Data ? MenuInSet(E.Data->Find(TEXT("exclusive_set")), TEXT("minecraft:enchantment"), O.Id, O.Name) : E.Own && MenuInSet(FString(UTF8_TO_TCHAR(E.Own->Exclusive)), TEXT("minecraft:enchantment"), O.Id, O.Name); }
	bool MenuNoArmorChange(const FMCRuleStack& S)
	{
		TArray<int32> Ids; if (!MenuEnchants(S, MCC_ENCHANTMENTS, &Ids)) return false;
		for (const int32 Id : Ids) { const FMenuEnchant E = MenuEnchantOf(Id); const FNbtTag* Fx = E.Data ? E.Data->Find(TEXT("effects")) : nullptr; if (Fx ? Fx->Find(TEXT("minecraft:prevent_armor_change")) != nullptr : E.Own && E.Own->bPreventArmorChange) return true; }
		return false;
	}

	// ---- values of components ----
	int32 MenuInt(const FMCRuleStack& S, int32 Comp, int32 Default) // getOrDefault of a VarInt component; Default: also the item's own value
	{
		FMenuPatch P; if (S.Count <= 0 || !P.Read(S.Ext.Patch)) return Default; const TArray<uint8>* V = P.Find(Comp); if (!V || !V->Num()) return P.Gone.Contains(Comp) ? 0 : Default; FMCReader R(V->GetData(), V->Num()); return R.ReadVarInt();
	}
	int32 MenuOwnMaxDamage(const FMCRuleStack& S) { return S.ItemId >= 0 && S.ItemId < (int32)MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[S.ItemId] : 0; }
	int32 MenuMaxDamage(const FMCRuleStack& S) { return MenuInt(S, MCC_MAX_DAMAGE, MenuOwnMaxDamage(S)); }
	int32 MenuDamage(const FMCRuleStack& S) { return FMath::Clamp(MenuInt(S, MCC_DAMAGE, 0), 0, MenuMaxDamage(S)); }
	int32 MenuEnchantComp(const FMCRuleStack& S) { return MenuIs(S, TEXT("enchanted_book")) ? MCC_STORED_ENCHANTMENTS : MCC_ENCHANTMENTS; }
	using FMenuLevels = TArray<TPair<int32, int32>>; // enchantment id, level
	FMenuLevels MenuLevels(const FMCRuleStack& S)
	{
		FMenuLevels Out; FMenuPatch P; const TArray<uint8>* V = S.Count > 0 && P.Read(S.Ext.Patch) ? P.Find(MenuEnchantComp(S)) : nullptr; if (!V || !V->Num()) return Out;
		FMCReader R(V->GetData(), V->Num()); for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { const int32 Id = R.ReadVarInt(); const int32 L = R.ReadVarInt(); Out.Emplace(Id, L); } return Out;
	}
	int32 MenuLevelOf(const FMenuLevels& L, int32 Id) { for (const TPair<int32, int32>& E : L) if (E.Key == Id) return E.Value; return 0; }
	void MenuSetLevel(FMenuLevels& L, int32 Id, int32 Level) { for (TPair<int32, int32>& E : L) if (E.Key == Id) { E.Value = FMath::Min(Level, 255); return; } L.Emplace(Id, FMath::Min(Level, 255)); }
	void MenuPutLevels(FMenuPatch& P, int32 Comp, const FMenuLevels& L) { FMCWriter W; W.WriteVarInt(L.Num()); for (const TPair<int32, int32>& E : L) { W.WriteVarInt(E.Key); W.WriteVarInt(E.Value); } P.Put(Comp, W.Data, L.Num() == 0); }
	FString MenuHoverName(const FMCRuleStack& S) // getHoverName().getString()
	{
		if (!S.CustomName.IsEmpty()) return MCTextString(MCRichText_FromLegacy(S.CustomName, FMCTextRun())); return S.Ext.BookTitle.IsEmpty() ? MCLang_ItemName(S.ItemId) : S.Ext.BookTitle;
	}
	TArray<uint8> MenuLiteral(const FString& Text)
	{
		TArray<uint8> B; for (const TCHAR Ch : Text) { const uint32 C = (uint16)Ch; if (C && C < 0x80) B.Add((uint8)C); else if (C < 0x800) { B.Add((uint8)(0xC0 | C >> 6)); B.Add((uint8)(0x80 | (C & 63))); } else { B.Add((uint8)(0xE0 | C >> 12)); B.Add((uint8)(0x80 | (C >> 6 & 63))); B.Add((uint8)(0x80 | (C & 63))); } }
		TArray<uint8> Out = { 8, (uint8)(B.Num() >> 8), (uint8)B.Num() }; Out.Append(B); return Out;
	}
	FMCRuleStack MenuBuild(int32 ItemId, int32 Count, const FMenuPatch& P) { FMCRuleStack S; return MCConnection_StackFromPatch(GMCScr.Conn, ItemId, Count, P.Write(), S) ? S : FMCRuleStack(); }
	bool MenuRepairs(const FMCRuleStack& S, const FMCRuleStack& With)
	{
		if (!MCMenu_Has(S, MCC_REPAIRABLE)) return false; const FString Name = TEXT("minecraft:") + MCItemModels::NameOf(With.ItemId); FMenuPatch P;
		if (const TArray<uint8>* V = P.Read(S.Ext.Patch) ? P.Find(MCC_REPAIRABLE) : nullptr; V && V->Num())
		{
			FMCReader R(V->GetData(), V->Num()); const int32 N = R.ReadVarInt(); if (N == 0) return GMCTags.Has(TEXT("minecraft:item"), R.ReadUtf(), With.ItemId); for (int32 i = 1; i < N; ++i) if (R.ReadVarInt() == With.ItemId) return true; return false;
		}
		const FString& Own = MCItemModels::NameOf(S.ItemId); for (const MCMenuRulesGen::FRepair& G : MCMenuRulesGen::GRepair) if (Own == UTF8_TO_TCHAR(G.Item)) return MenuInSet(FString(UTF8_TO_TCHAR(G.By)), TEXT("minecraft:item"), With.ItemId, Name); return false;
	}

	// ---- results the client works out itself ----
	struct FMenuAnvil { FMCRuleStack Result; int32 Cost = 0, Used = 0; bool bOnlyRenaming = false; };
	FMenuAnvil MenuAnvil(const FMCRuleStack& In, const FMCRuleStack& Add)
	{
		FMenuAnvil Out; const int32 Comp = MenuEnchantComp(In); if (In.Count <= 0 || !MCMenu_Has(In, Comp)) return Out;
		FMenuPatch P; if (!P.Read(In.Ext.Patch)) return Out; const int32 Max = MenuMaxDamage(In), InDamage = MenuDamage(In), CostIn = MenuInt(In, MCC_REPAIR_COST, 0), CostAdd = Add.Count > 0 ? MenuInt(Add, MCC_REPAIR_COST, 0) : 0; const bool bDamageable = MenuDamageable(In);
		int64 Price = 0; const int64 Tax = (int64)CostIn + CostAdd; int32 Damage = InDamage, Naming = 0; FMenuLevels Levels = MenuLevels(In);
		if (Add.Count > 0)
		{
			const bool bBook = MCMenu_Has(Add, MCC_STORED_ENCHANTMENTS);
			if (bDamageable && MenuRepairs(In, Add))
			{
				int32 Fix = FMath::Min(Damage, Max / 4); if (Fix <= 0) return Out; for (; Fix > 0 && Out.Used < Add.Count; ++Out.Used) { Damage -= Fix; ++Price; Fix = FMath::Min(Damage, Max / 4); }
			}
			else
			{
				if (!bBook && (In.ItemId != Add.ItemId || !bDamageable)) return Out;
				if (bDamageable && !bBook) { const int32 Left = Max - InDamage + (MenuMaxDamage(Add) - MenuDamage(Add)) + Max * 12 / 100, New = FMath::Max(0, Max - Left); if (New < Damage) { Damage = New; Price += 2; } }
				bool bAny = false, bRefused = false;
				for (const TPair<int32, int32>& A : MenuLevels(Add))
				{
					const FMenuEnchant E = MenuEnchantOf(A.Key); const int32 Now = MenuLevelOf(Levels, A.Key); int32 Level = Now == A.Value ? A.Value + 1 : FMath::Max(A.Value, Now); bool bFits = MenuEnchantFits(E, In.ItemId) || MenuCreative() || MenuIs(In, TEXT("enchanted_book"));
					for (const TPair<int32, int32>& O : Levels) if (O.Key != A.Key) { const FMenuEnchant Other = MenuEnchantOf(O.Key); if (MenuEnchantExcludes(E, Other) || MenuEnchantExcludes(Other, E)) { bFits = false; ++Price; } }
					if (!bFits) { bRefused = true; continue; }
					bAny = true; Level = FMath::Min(Level, MenuEnchantMax(E)); MenuSetLevel(Levels, A.Key, Level); int32 Fee = MenuEnchantFee(E); if (bBook) Fee = FMath::Max(1, Fee / 2); Price += (int64)Fee * Level; if (In.Count > 1) Price = 40;
				}
				if (bRefused && !bAny) return Out;
			}
		}
		const FString& Name = GMCScr.AnvilRenameText; bool bBlank = true; for (const TCHAR Ch : Name) bBlank &= FChar::IsWhitespace(Ch);
		if (GMCScr.bAnvilNamed && !bBlank) { if (!Name.Equals(MenuHoverName(In), ESearchCase::CaseSensitive)) { Naming = 1; ++Price; P.Put(MCC_CUSTOM_NAME, MenuLiteral(Name), false); } }
		else if (MCMenu_Has(In, MCC_CUSTOM_NAME)) { Naming = 1; ++Price; P.Put(MCC_CUSTOM_NAME, TArray<uint8>(), true); }
		Out.Cost = Price <= 0 ? 0 : (int32)FMath::Clamp<int64>(Tax + Price, 0, MAX_int32); if (Naming == Price && Naming > 0) { Out.Cost = FMath::Min(Out.Cost, 39); Out.bOnlyRenaming = true; }
		if (Price <= 0 || (Out.Cost >= 40 && !MenuCreative())) return Out;
		int32 Base = FMath::Max(CostIn, CostAdd); if (Naming != Price || Naming == 0) Base = (int32)FMath::Min<int64>(Base * 2ll + 1, MAX_int32);
		if (Damage != InDamage) P.PutInt(MCC_DAMAGE, Damage, 0); P.PutInt(MCC_REPAIR_COST, Base, 0); MenuPutLevels(P, Comp, Levels); Out.Result = MenuBuild(In.ItemId, In.Count, P); return Out;
	}
	FMCRuleStack MenuGrind(const FMCRuleStack& A, const FMCRuleStack& B)
	{
		const bool bA = A.Count > 0, bB = B.Count > 0; if ((!bA && !bB) || A.Count > 1 || B.Count > 1) return FMCRuleStack(); const FMCRuleStack& In = bA ? A : B; FMenuPatch P; if (!P.Read(In.Ext.Patch)) return FMCRuleStack(); int32 Count = In.Count; FMenuLevels Levels = MenuLevels(In);
		if (!bA || !bB) { if (!MenuEnchants(In, MCC_ENCHANTMENTS) && !MenuEnchants(In, MCC_STORED_ENCHANTMENTS)) return FMCRuleStack(); }
		else
		{
			if (A.ItemId != B.ItemId) return FMCRuleStack(); const int32 MaxA = MenuMaxDamage(A), MaxB = MenuMaxDamage(B), Max = FMath::Max(MaxA, MaxB), Left = MaxA - MenuDamage(A) + MaxB - MenuDamage(B) + Max * 5 / 100; Count = 1;
			if (!MenuDamageable(A)) { if (MCMenu_MaxStack(A) < 2 || !MCMenu_Matches(A, B)) return FMCRuleStack(); Count = 2; } else { P.PutInt(MCC_MAX_DAMAGE, Max, MenuOwnMaxDamage(A)); P.PutInt(MCC_DAMAGE, FMath::Clamp(Max - Left, 0, Max), 0); }
			for (const TPair<int32, int32>& E : MenuLevels(B)) { const int32 Now = MenuLevelOf(Levels, E.Key); if (!GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), E.Key) || Now == 0) MenuSetLevel(Levels, E.Key, FMath::Max(Now, E.Value)); }
		}
		Levels.RemoveAll([](const TPair<int32, int32>& E) { return !GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), E.Key); }); if (MCMenu_Has(In, MenuEnchantComp(In))) MenuPutLevels(P, MenuEnchantComp(In), Levels);
		int32 Item = In.ItemId; if (MenuIs(In, TEXT("enchanted_book")) && !Levels.Num()) Item = MCItemModels::IdOf(TEXT("book")); int32 Cost = 0; for (int32 i = 0; i < Levels.Num(); ++i) Cost = (int32)FMath::Min<int64>(Cost * 2ll + 1, MAX_int32); P.PutInt(MCC_REPAIR_COST, Cost, 0);
		return MenuBuild(Item, Count, P);
	}
	TArray<FString> MenuPatterns(const FMCRuleStack& Banner, const FMCRuleStack& Dye, const FMCRuleStack& Pattern) { return Banner.Count > 0 && Dye.Count > 0 ? FMCRecipeSync::LoomPatternsFor(Pattern.Count > 0 ? Pattern.ItemId : -1, Pattern.Count > 0 ? &Pattern.Ext.Patch : nullptr) : TArray<FString>(); }
	FMCRuleStack MenuWeave(const FMCRuleStack& Banner, const FMCRuleStack& Dye, const FString& Pattern)
	{
		static const TCHAR* const Colors[16] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
		if (!MCMenu_Has(Dye, MCC_DYE)) return FMCRuleStack(); const FString& DyeName = MCItemModels::NameOf(Dye.ItemId); int32 Own = 0; for (int32 i = 0; i < 16; ++i) if (DyeName == FString(Colors[i]) + TEXT("_dye")) Own = i; const int32 Color = MenuInt(Dye, MCC_DYE, Own);
		int32 Id = -1; if (const auto* All = GMCScr.Conn && GMCScr.Conn->EntityStore.Registries ? GMCScr.Conn->EntityStore.Registries->Find(TEXT("minecraft:banner_pattern")) : nullptr) for (int32 i = 0; i < All->Num(); ++i) if ((*All)[i].Key == Pattern || (*All)[i].Key == TEXT("minecraft:") + Pattern) { Id = i; break; }
		FMenuPatch P; if (Id < 0 || !P.Read(Banner.Ext.Patch)) return FMCRuleStack(); int32 N = 0; TArray<uint8> Rest; if (const TArray<uint8>* V = P.Find(MCC_BANNER_PATTERNS); V && V->Num()) { FMCReader R(V->GetData(), V->Num()); N = R.ReadVarInt(); Rest = R.ReadBytes(R.Remaining()); }
		FMCWriter W; W.WriteVarInt(N + 1); W.Data.Append(Rest); W.WriteVarInt(Id + 1); W.WriteVarInt(Color); P.Put(MCC_BANNER_PATTERNS, W.Data, false); return MenuBuild(Banner.ItemId, 1, P);
	}
	int32 MenuLayers(const FMCRuleStack& Banner) { return MenuInt(Banner, MCC_BANNER_PATTERNS, 0); } // the list begins with its length
	FMCRuleStack MenuCut(const FMCRuleStack& In, int32 At) { FMCRuleStack Out; const TArray<const FMCStonecutterEntry*> All = FMCRecipeSync::StonecutterFor(In.Count > 0 ? In.ItemId : -1); if (All.IsValidIndex(At)) { Out.ItemId = All[At]->ResultItemId; Out.Count = All[At]->ResultCount; } return Out; } // At: which button was pressed

	// The equippable component: EquipmentSlot id (1 feet, 2 legs, 3 chest, 4 head, 5 off hand, 6 body, 7 saddle), -1 without. Wearer: who should wear it, null = the own player; bCan = canBeEquippedBy.
	int32 MenuEquip(const FMCRuleStack& S, const FMCEntityRecord* Wearer, bool& bCan)
	{
		bCan = true; if (!MCMenu_Has(S, MCC_EQUIPPABLE)) return -1; static const int32 PlayerType = [] { for (int32 i = 0; i < 1024; ++i) if (const char* N = MCEntityTypes::ResolveEntityTypeName(i); N && (FCStringAnsi::Strcmp(N, "player") == 0 || FCStringAnsi::Strcmp(N, "minecraft:player") == 0)) return i; return -1; }();
		const FString Type = Wearer ? (Wearer->TypeName.StartsWith(TEXT("minecraft:")) ? Wearer->TypeName.Mid(10) : Wearer->TypeName) : FString(TEXT("player")); const int32 TypeId = Wearer ? Wearer->TypeNetId : PlayerType;
		FMenuPatch P; const TArray<uint8>* V = P.Read(S.Ext.Patch) ? P.Find(MCC_EQUIPPABLE) : nullptr;
		if (V && V->Num())
		{
			FMCReader R(V->GetData(), V->Num()); const int32 Slot = R.ReadVarInt(); if (R.ReadBool() && R.ReadVarInt() == 0) { R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); } if (R.ReadBool()) R.ReadUtf(); if (R.ReadBool()) R.ReadUtf();
			if (R.ReadBool()) { const int32 N = R.ReadVarInt(); if (N == 0) bCan = GMCTags.Has(TEXT("minecraft:entity_type"), R.ReadUtf(), TypeId); else { bCan = false; for (int32 i = 1; i < N; ++i) bCan |= R.ReadVarInt() == TypeId; } }
			return Slot;
		}
		const FString& Name = MCItemModels::NameOf(S.ItemId);
		for (const MCMenuRulesGen::FEquip& E : MCMenuRulesGen::GEquip) if (Name == UTF8_TO_TCHAR(E.Item))
		{
			const FString Who = UTF8_TO_TCHAR(E.Allowed); if (Who.StartsWith(TEXT("#"))) bCan = GMCTags.Has(TEXT("minecraft:entity_type"), TEXT("minecraft:") + Who.Mid(1), TypeId);
			else if (!Who.IsEmpty()) { TArray<FString> A; Who.ParseIntoArray(A, TEXT(",")); bCan = A.Contains(Type); }
			return E.Slot;
		}
		return -1;
	}
	bool MenuMountWears(const FMCRuleStack& S, int32 EquipSlot)
	{
		const FMCEntityRecord* E = GMCScr.Conn ? GMCScr.Conn->EntityStore.Find(GMCScr.MountEntityId) : nullptr; bool bCan = false; if (!E || MenuEquip(S, E, bCan) != EquipSlot || !bCan) return false;
		const FString T = E->TypeName.StartsWith(TEXT("minecraft:")) ? E->TypeName.Mid(10) : E->TypeName; if (!T.EndsWith(TEXT("nautilus")) && !(EquipSlot == 7 && (T == TEXT("donkey") || T == TEXT("mule") || T == TEXT("camel") || T == TEXT("camel_husk")))) return true;
		return E->Health() > 0.0f && !MCEntity_IsBaby(*E, T);
	}
	bool MenuAcceptsCut(const FMCRuleStack& S) { return FMCRecipeSync::StonecutterFor(S.ItemId).Num() > 0; }
	const TCHAR* MenuSmeltSet() { return GMCScr.Kind == MC_SCR_BLAST_FURNACE ? TEXT("blast_furnace_input") : GMCScr.Kind == MC_SCR_SMOKER ? TEXT("smoker_input") : TEXT("furnace_input"); }
	bool MenuFurnace() { return GMCScr.Kind == MC_SCR_FURNACE || GMCScr.Kind == MC_SCR_BLAST_FURNACE || GMCScr.Kind == MC_SCR_SMOKER; }
	int32 MenuResultSlot()
	{
		switch (GMCScr.Kind)
		{
		case MC_SCR_INVENTORY: case MC_SCR_CRAFTING: return 0;
		case MC_SCR_STONECUTTER: return 1;
		case MC_SCR_FURNACE: case MC_SCR_BLAST_FURNACE: case MC_SCR_SMOKER: case MC_SCR_MERCHANT: case MC_SCR_GRINDSTONE: case MC_SCR_ANVIL: case MC_SCR_CARTOGRAPHY: return 2;
		case MC_SCR_SMITHING: case MC_SCR_LOOM: return 3;
		case MC_SCR_CRAFTER: return 45;
		default: return -1;
		}
	}

	// ---- MerchantContainer / MerchantOffer ----
	bool MenuSatisfied(const FMCScrMerchantOffer& O, const FMCRuleStack& A, const FMCRuleStack& B)
	{
		if (!MCMenu_CostTest(O.CostA, A) || A.Count < MCMenu_Price(O)) return false; return O.bHasCostB ? MCMenu_CostTest(O.CostB, B) && B.Count >= O.CostB.Count : B.Count <= 0;
	}
	FMCScrMerchantOffer* MenuOfferFor(const FMCRuleStack& A, const FMCRuleStack& B)
	{
		TArray<FMCScrMerchantOffer>& All = GMCScr.MerchantOffers; const int32 Hint = GMCScr.MerchantSelected; if (Hint > 0 && Hint < All.Num()) return MenuSatisfied(All[Hint], A, B) ? &All[Hint] : nullptr;
		for (FMCScrMerchantOffer& O : All) if (MenuSatisfied(O, A, B)) return &O; return nullptr;
	}
	FMCScrMerchantOffer* MenuActiveOffer()
	{
		const FMCRuleStack *A = MCScreen_GetSlot(0), *B = MCScreen_GetSlot(1); if (!A || !B) return nullptr; const FMCRuleStack None; if (!MenuFilled(A)) { A = B; B = &None; } if (!MenuFilled(A)) return nullptr;
		FMCScrMerchantOffer* O = MenuOfferFor(*A, *B); if (!O || O->bOutOfStock) O = MenuOfferFor(*B, *A); return O;
	}

	bool MenuInvAdd(FMCRuleStack S)
	{
		const auto Inv = [](int32 i) -> FMCRuleStack& { return GMCHudState.Inventory[i == 40 ? 45 : i < 9 ? 36 + i : i]; }; const auto Free = [&Inv] { for (int32 i = 0; i < 36; ++i) if (Inv(i).Count <= 0) return i; return -1; };
		if (S.Damage > 0 && MenuDamageable(S)) { const int32 F = Free(); if (F < 0) return MenuCreative(); Inv(F) = S; return true; }
		const int32 Max = MCMenu_MaxStack(S), Was = S.Count; const auto Room = [&](int32 i) { return Inv(i).Count < Max && MCMenu_SameItem(Inv(i), S) && MenuStackable(S); };
		while (S.Count > 0)
		{
			int32 At = Room(GMCHudState.SelectedSlot) ? GMCHudState.SelectedSlot : Room(40) ? 40 : -1; for (int32 i = 0; i < 36 && At < 0; ++i) if (Room(i)) At = i; if (At < 0) At = Free(); if (At < 0) break;
			FMCRuleStack& T = Inv(At); const int32 Have = FMath::Max(0, T.Count), N = FMath::Min(S.Count, Max - Have); T = S; T.Count = Have + N; S.Count -= N;
		}
		return S.Count < Was || MenuCreative();
	}

	void MenuOnTake(int32 Slot)
	{
		if (Slot != MenuResultSlot()) return;
		switch (GMCScr.Kind)
		{
		case MC_SCR_INVENTORY: case MC_SCR_CRAFTING:
			for (int32 i = 1; i <= (GMCScr.Kind == MC_SCR_CRAFTING ? 9 : 4); ++i) if (FMCRuleStack* S = MCScreen_GetSlot(i); MenuFilled(S))
			{
				FMCRuleStack Rest; Rest.ItemId = MCItem_Remainder(S->ItemId); Rest.Count = Rest.ItemId >= 0 ? 1 : 0; MenuShrink(i, 1); if (!Rest.Count) continue;
				if (S->Count <= 0) *S = Rest; else if (MCMenu_SameItem(*S, Rest)) ++S->Count; else MenuInvAdd(Rest);
			}
			break;
		case MC_SCR_SMITHING: for (int32 i = 0; i < 3; ++i) MenuShrink(i, 1); break;
		case MC_SCR_GRINDSTONE: MenuClear(0); MenuClear(1); break;
		case MC_SCR_CARTOGRAPHY: MenuShrink(0, 1); MenuShrink(1, 1); break;
		case MC_SCR_LOOM: MenuShrink(0, 1); MenuShrink(1, 1); break;
		case MC_SCR_STONECUTTER: MenuShrink(0, 1); break;
		case MC_SCR_ANVIL:
		{
			if (!MenuCreative()) GMCHudState.XpLevel = FMath::Max(0, GMCHudState.XpLevel - MenuData(0)); const FMCRuleStack *In = MCScreen_GetSlot(0), *Add = MCScreen_GetSlot(1); const FMenuAnvil A = MenuAnvil(*In, *Add);
			if (A.Used > 0 && Add->Count > A.Used) MenuShrink(1, A.Used); else if (A.Used > 0 || !A.bOnlyRenaming) MenuClear(1);
			MenuData(0) = 0; MenuClear(0); break;
		}
		case MC_SCR_MERCHANT:
			if (FMCScrMerchantOffer* O = MenuActiveOffer())
			{
				const bool bFirst = MenuSatisfied(*O, *MCScreen_GetSlot(0), *MCScreen_GetSlot(1)), bSecond = !bFirst && MenuSatisfied(*O, *MCScreen_GetSlot(1), *MCScreen_GetSlot(0));
				if (bFirst || bSecond) { MenuShrink(bFirst ? 0 : 1, MCMenu_Price(*O)); if (O->bHasCostB) MenuShrink(bFirst ? 1 : 0, O->CostB.Count); ++O->Uses; O->bOutOfStock = O->Uses >= O->MaxUses; }
				GMCScr.MerchantVillagerXp += O->Xp;
			}
			break;
		default: break;
		}
		MCMenu_SlotsChanged();
	}

	bool MenuTryRemove(int32 Slot, int32 Amount, int32 MaxAmount, FMCRuleStack& Out)
	{
		FMCRuleStack* S = MCScreen_GetSlot(Slot); if (!MenuFilled(S) || !MCMenu_MayPickup(Slot) || (MaxAmount < S->Count && !MCMenu_MayPlace(Slot, *S))) return false;
		Out = MenuSplit(*S, FMath::Max(0, FMath::Min(Amount, MaxAmount))); return Out.Count > 0;
	}
	FMCRuleStack MenuSafeTake(int32 Slot, int32 Amount, int32 MaxAmount) { FMCRuleStack Out; if (!MenuTryRemove(Slot, Amount, MaxAmount, Out)) return FMCRuleStack(); MenuOnTake(Slot); return Out; }
	FMCRuleStack MenuSafeInsert(int32 Slot, FMCRuleStack In, int32 Amount)
	{
		FMCRuleStack* S = MCScreen_GetSlot(Slot); if (In.Count <= 0 || !S || !MCMenu_MayPlace(Slot, In)) return In; const int32 Have = FMath::Max(0, S->Count);
		const int32 N = FMath::Min(FMath::Min(Amount, In.Count), MCMenu_SlotMax(Slot, In) - Have); if (N <= 0) return In;
		if (Have == 0) *S = MenuSplit(In, N); else if (MCMenu_SameItem(*S, In)) { S->Count += N; In.Count -= N; MenuTidy(In); } return In;
	}

	// ---- BundleContents.Mutable ----
	struct FMenuBundle { TArray<FMCRuleStack> Items; int64 Num = 0, Den = 1; int32 Selected = -1; };
	void MenuBundleWeigh(const FMCRuleStack& S, int32 Count, int64& Num, int64& Den) // getWeight * count
	{
		FMCHudState::FMCBundleSlotEntry E; E.ItemId = S.ItemId; E.Count = Count; E.Nested = S.Ext.BundleItems; FMenuPatch P; const TArray<uint8>* Bees = P.Read(S.Ext.Patch) ? P.Find(MCC_BEES) : nullptr; E.bBees = Bees && Bees->Num() && (*Bees)[0] != 0; MCItemBundleEntryWeight(E, Num, Den);
	}
	void MenuBundleTotal(FMenuBundle& B) { B.Num = 0; B.Den = 1; for (const FMCRuleStack& S : B.Items) MenuBundleWeigh(S, S.Count, B.Num, B.Den); }
	bool MenuBundleRead(const FMCRuleStack& Self, const UMCConnection* Conn, FMenuBundle& B)
	{
		if (Self.Count <= 0 || !MCScr_IsBundleItem(Self.ItemId) || !MCMenu_Has(Self, MCC_BUNDLE_CONTENTS)) return false; FMenuPatch P; if (!P.Read(Self.Ext.Patch)) return false; B.Selected = Self.Ext.BundleSelected;
		if (const TArray<uint8>* V = P.Find(MCC_BUNDLE_CONTENTS); V && V->Num())
		{
			FMCReader R(V->GetData(), V->Num());
			for (int32 N = R.ReadVarInt(); N > 0; --N)
			{
				const int32 Item = R.ReadVarInt(); const int32 Count = R.ReadVarInt(); const int32 From = R.Tell(); FMenuPatch Sub; if (!Sub.Read(R)) return false;
				TArray<uint8> Raw(R.RawPtr() + From, R.Tell() - From); if (!Sub.Added.Num() && !Sub.Gone.Num()) Raw.Reset(); if (!MCConnection_StackFromPatch(Conn, Item, Count, Raw, B.Items.AddDefaulted_GetRef())) return false;
			}
		}
		MenuBundleTotal(B); return true;
	}
	void MenuBundleWrite(FMCRuleStack& Self, const UMCConnection* Conn, const FMenuBundle& B) // self.set(BUNDLE_CONTENTS, toImmutable()): an empty bundle is the item's own value and leaves the patch
	{
		FMenuPatch P; P.Read(Self.Ext.Patch); P.Added.RemoveAll([](const TPair<int32, TArray<uint8>>& A) { return A.Key == MCC_BUNDLE_CONTENTS; }); P.Gone.Remove(MCC_BUNDLE_CONTENTS);
		if (B.Items.Num())
		{
			FMCWriter W; W.WriteVarInt(B.Items.Num()); for (const FMCRuleStack& S : B.Items) { W.WriteVarInt(S.ItemId); W.WriteVarInt(S.Count); if (S.Ext.Patch.Num()) W.Data.Append(S.Ext.Patch); else { W.WriteVarInt(0); W.WriteVarInt(0); } }
			P.Added.Emplace(MCC_BUNDLE_CONTENTS, W.Data);
		}
		FMCRuleStack New; if (MCConnection_StackFromPatch(Conn, Self.ItemId, Self.Count, P.Write(), New)) { New.Ext.BundleSelected = B.Selected; Self = New; }
	}
	int32 MenuBundleRoom(const FMenuBundle& B, const FMCRuleStack& S) { int64 N = 0, D = 1; MenuBundleWeigh(S, 1, N, D); return N <= 0 ? 0 : (int32)FMath::Clamp<int64>((B.Den - B.Num) * D / (B.Den * N), 0, MAX_int32); } // getMaxAmountToAdd
	int32 MenuBundleInsert(FMenuBundle& B, FMCRuleStack& S) // tryInsert
	{
		if (S.Count <= 0 || !MenuFits(S)) return 0; const int32 N = FMath::Min(S.Count, MenuBundleRoom(B, S)); if (N == 0) return 0;
		FMCRuleStack Add = MenuSplit(S, N); const int32 At = MenuStackable(Add) ? B.Items.IndexOfByPredicate([&Add](const FMCRuleStack& I) { return MCMenu_SameItem(I, Add); }) : INDEX_NONE;
		if (At != INDEX_NONE) { Add.Count += B.Items[At].Count; B.Items.RemoveAt(At); } B.Items.Insert(Add, 0); MenuBundleTotal(B); return N;
	}
	bool MenuBundleRemove(FMenuBundle& B, FMCRuleStack& Out) { if (!B.Items.Num()) return false; const int32 At = B.Items.IsValidIndex(B.Selected) ? B.Selected : 0; Out = B.Items[At]; B.Items.RemoveAt(At); B.Selected = -1; MenuBundleTotal(B); return true; } // removeOne
	void MenuBundleSound(const TCHAR* Name) { if (FCString::Strcmp(Name, TEXT("item.bundle.insert_fail")) == 0) MCSoundManager::PlayPlayer(Name); else MCSoundManager::PlayPlayer(Name, 0.8f, 0.8f + FMath::FRand() * 0.4f); }

	bool MenuBundleClick(int32 Slot, bool bPrimary, const UMCConnection* Conn)
	{
		FMCRuleStack& Self = GMCScr.Carried; FMCRuleStack& Other = *MCScreen_GetSlot(Slot); FMenuBundle B;
		if (MenuBundleRead(Self, Conn, B) && bPrimary == (Other.Count > 0))
		{
			if (bPrimary)
			{
				const int32 Room = MenuBundleRoom(B, Other); FMCRuleStack Got = MenuFits(Other) ? MenuSafeTake(Slot, Other.Count, Room) : FMCRuleStack(); // tryTransfer
				MenuBundleSound(MenuBundleInsert(B, Got) > 0 ? TEXT("item.bundle.insert") : TEXT("item.bundle.insert_fail"));
			}
			else if (FMCRuleStack Out; MenuBundleRemove(B, Out)) { FMCRuleStack Rest = MenuSafeInsert(Slot, Out, Out.Count); if (Rest.Count > 0) MenuBundleInsert(B, Rest); else MenuBundleSound(TEXT("item.bundle.remove_one")); }
			MenuBundleWrite(Self, Conn, B); return true;
		}
		B = FMenuBundle(); if (Other.Count <= 0 || !MCScr_IsBundleItem(Other.ItemId)) return false;
		if (bPrimary == (Self.Count > 0) && MenuBundleRead(Other, Conn, B))
		{
			const bool bMay = MCMenu_MayPickup(Slot) && MCMenu_MayPlace(Slot, Other); // allowModification
			if (bPrimary) MenuBundleSound(bMay && MenuBundleInsert(B, Self) > 0 ? TEXT("item.bundle.insert") : TEXT("item.bundle.insert_fail"));
			else if (FMCRuleStack Out; bMay && MenuBundleRemove(B, Out)) { MenuBundleSound(TEXT("item.bundle.remove_one")); Self = Out; }
			MenuBundleWrite(Other, Conn, B); return true;
		}
		Other.Ext.BundleSelected = -1; return false;
	}

	// ---- where a shift click sends a stack: a table for each kind of container
	enum class EWhen : uint8 { Always, Takes, Room, Free, Single, Smelts, Burns, Cuts }; // the first of the places takes it; one of them would take it and is empty; one of them is empty; the same for a stack of one; by what the item is good for
	struct FRoute { EWhen When; int32 From, To; }; struct FMenuPlan { int32 Own, Last; TArray<FRoute> Routes; }; // Own: how many slots it has before those of the player; Last: the slot that fills the player from the end of the hotbar, -1: all do

	FMenuPlan MenuPlan()
	{
		using E = EWhen; static const FMenuPlan Oven{ 3, 2, { { E::Smelts, 0, 1 }, { E::Burns, 1, 2 } } };
		static const TMap<uint8, FMenuPlan> Known = {
			{ MC_SCR_INVENTORY, { 9, 0, {} } }, { MC_SCR_CRAFTING, { 10, 0, {} } }, { MC_SCR_FURNACE, Oven }, { MC_SCR_BLAST_FURNACE, Oven }, { MC_SCR_SMOKER, Oven }, { MC_SCR_MERCHANT, { 3, 2, {} } }, { MC_SCR_ENCHANT, { 2, -1, {} } },
			{ MC_SCR_BREWING, { 5, -1, { { E::Takes, 3, 4 }, { E::Takes, 0, 3 } } } }, { MC_SCR_ANVIL, { 3, 2, { { E::Always, 0, 2 } } } }, { MC_SCR_SMITHING, { 4, 3, { { E::Room, 0, 3 } } } }, { MC_SCR_GRINDSTONE, { 3, 2, { { E::Free, 0, 2 } } } }, { MC_SCR_STONECUTTER, { 2, 1, { { E::Cuts, 0, 1 } } } },
			{ MC_SCR_LOOM, { 4, 3, { { E::Takes, 0, 1 }, { E::Takes, 1, 2 }, { E::Takes, 2, 3 } } } }, { MC_SCR_CARTOGRAPHY, { 3, 2, { { E::Takes, 0, 1 }, { E::Takes, 1, 2 } } } }, { MC_SCR_BEACON, { 1, -1, { { E::Single, 0, 1 } } } } };
		if (const FMenuPlan* P = Known.Find(GMCScr.Kind)) return *P; const int32 Half = MCScreen_MenuHalfCount(); return GMCScr.Kind == MC_SCR_MOUNT ? FMenuPlan{ Half, -1, { { E::Room, 1, 2 }, { E::Room, 0, 1 } } } : FMenuPlan{ Half, -1, { { E::Always, 0, Half } } };
	}
	bool MenuRouteFits(const FRoute& R, const FMCRuleStack& S)
	{
		auto Any = [&R](auto Test) { for (int32 I = R.From; I < R.To; ++I) if (Test(I)) return true; return false; }; auto Room = [&S](int32 I) { return MCMenu_MayPlace(I, S) && !MenuFilled(I); };
		switch (R.When) { case EWhen::Takes: return MCMenu_MayPlace(R.From, S); case EWhen::Room: return Any(Room); case EWhen::Free: return Any([](int32 I) { return !MenuFilled(I); }); case EWhen::Single: return S.Count == 1 && Any(Room); case EWhen::Smelts: return MCMenu_PropertySet(MenuSmeltSet(), S.ItemId); case EWhen::Burns: return MCMenu_Has(S, MCC_COOKING_FUEL); case EWhen::Cuts: return MenuAcceptsCut(S); default: return true; }
	}
	FMCRuleStack MenuQuickMove(int32 I) // gives what the slot held if something moved
	{
		FMCRuleStack* Slot = MCScreen_GetSlot(I); if (!MenuFilled(Slot)) return FMCRuleStack(); FMCRuleStack& S = *Slot; const FMCRuleStack Before = S; const FMenuPlan Plan = MenuPlan(); const int32 Own = Plan.Own, Bar = Own + 27;
		auto Into = [&S](int32 From, int32 To, bool bBack = false) { return MCMenu_MoveItemStackTo(S, From, To, bBack); }; auto Aside = [&] { return I < Bar ? Into(Bar, Bar + 9) : Into(Own, Bar); }; // Aside: between bag and hotbar
		auto Go = [&]() -> bool
		{
			if (I < Own) return Into(Own, Own + 36, Plan.Last < 0 || I == Plan.Last); for (const FRoute& R : Plan.Routes) if (!(GMCScr.Kind == MC_SCR_BREWING && MCMenu_Has(Before, MCC_BREWING_FUEL)) && MenuRouteFits(R, S)) return Into(R.From, R.To);
			switch (GMCScr.Kind)
			{
			case MC_SCR_INVENTORY: { bool bCan; const int32 Wear = MenuEquip(Before, nullptr, bCan), To = Wear >= 1 && Wear <= 4 ? 9 - Wear : Wear == 5 ? 45 : -1; return To >= 0 && !MenuFilled(To) ? Into(To, To + 1) : I == 45 ? Into(9, 45) : Aside(); }
			case MC_SCR_CRAFTING: return Into(1, 10) || Aside();
			case MC_SCR_BREWING: return MCMenu_Has(Before, MCC_BREWING_FUEL) ? !Into(4, 5) && (!MCMenu_MayPlace(3, S) || Into(3, 4)) : Aside();
			case MC_SCR_ENCHANT: if (MCMenu_MayPlace(1, S)) return Into(1, 2, true); if (MenuFilled(0)) return false; *MCScreen_GetSlot(0) = MenuSplit(S, 1); return true;
			case MC_SCR_MOUNT: if (Own > 2 && Into(2, Own)) return true; Aside(); return false;
			default: return Aside();
			}
		};
		const bool bWent = Go(); MenuTidy(S); if (!bWent || S.Count == Before.Count) return FMCRuleStack(); MenuOnTake(I); return Before;
	}

	// ---- a click, by its kind
	struct FClick { int32 Slot, Button; UMCConnection* Conn; FMCRuleStack* At; FMCRuleStack& Hand; };
	bool MenuDropped(const FClick& K) { if (K.Slot != -999) return false; if (K.Hand.Count > 0) MenuSplit(K.Hand, K.Button ? 1 : K.Hand.Count); return true; } // a click beside the window throws what the hand holds

	void ClickPlain(const FClick& K)
	{
		if (K.Button < 0 || K.Button > 1 || MenuDropped(K) || !K.At || MenuBundleClick(K.Slot, !K.Button, K.Conn)) return; const FMCRuleStack There = *K.At; FMCRuleStack& Hand = K.Hand; const int32 Give = K.Button ? 1 : Hand.Count; FMCRuleStack Got;
		if (There.Count <= 0) { if (Hand.Count > 0) Hand = MenuSafeInsert(K.Slot, Hand, Give); return; } if (!MCMenu_MayPickup(K.Slot)) return;
		if (Hand.Count <= 0) { if (MenuTryRemove(K.Slot, K.Button ? (There.Count + 1) / 2 : There.Count, MAX_int32, Got)) { Hand = Got; MenuOnTake(K.Slot); } return; } const bool bSame = MCMenu_SameItem(There, Hand);
		if (!MCMenu_MayPlace(K.Slot, Hand)) { if (bSame && MenuTryRemove(K.Slot, There.Count, MCMenu_MaxStack(Hand) - Hand.Count, Got)) { Hand.Count += Got.Count; MenuOnTake(K.Slot); } } // a result: more of it into the hand
		else if (bSame) Hand = MenuSafeInsert(K.Slot, Hand, Give); else if (Hand.Count <= MCMenu_SlotMax(K.Slot, Hand)) { *K.At = Hand; Hand = There; }
	}
	void ClickShift(const FClick& K) { if (K.Button < 0 || K.Button > 1 || MenuDropped(K) || !K.At || !MCMenu_MayPickup(K.Slot)) return; FMCRuleStack Went; do Went = MenuQuickMove(K.Slot); while (Went.Count > 0 && K.At->Count > 0 && K.At->ItemId == Went.ItemId); }
	void ClickNumber(const FClick& K) // changes places with a slot of the hotbar or the other hand
	{
		if (!K.At || !((K.Button >= 0 && K.Button < 9) || K.Button == 40)) return; FMCRuleStack& Mine = GMCHudState.Inventory[K.Button == 40 ? 45 : 36 + K.Button]; const FMCRuleStack Give = Mine, Take = *K.At; const bool bTakes = Take.Count > 0; if (bTakes && !MCMenu_MayPickup(K.Slot)) return;
		if (Give.Count <= 0) { if (bTakes) { Mine = Take; MenuClear(K.Slot); MenuOnTake(K.Slot); } return; } if (!MCMenu_MayPlace(K.Slot, Give)) return;
		const int32 Max = MCMenu_SlotMax(K.Slot, Give); const bool bAll = Give.Count <= Max; if (bAll) { Mine = Take; MenuTidy(Mine); *K.At = Give; } else *K.At = MenuSplit(Mine, Max); if (bTakes) { MenuOnTake(K.Slot); if (!bAll) MenuInvAdd(Take); }
	}
	void ClickCopy(const FClick& K) { if (K.At && K.At->Count > 0 && K.Hand.Count <= 0 && K.Conn->IsInstabuild()) { K.Hand = *K.At; K.Hand.Count = MCMenu_MaxStack(K.Hand); } }
	void ClickThrow(const FClick& K) { if (!K.At || K.Hand.Count > 0) return; const int32 N = K.Button ? K.At->Count : 1; FMCRuleStack Got; do Got = MenuSafeTake(K.Slot, N, MAX_int32); while (K.Button == 1 && Got.Count > 0 && K.At->Count > 0 && K.At->ItemId == Got.ItemId); }
	void MenuSpread(const FClick& K) // shares the hand among the slots it was dragged over
	{
		const FMCRuleStack All = K.Hand; const TArray<int32>& Over = GMCScr.QuickCraftMenuSlots; const uint8 How = GMCScr.QuickCraftMenuType; int32 Left = All.Count; if (!Over.Num() || (How != 2 && All.Count < Over.Num())) return;
		for (const int32 I : Over) if (FMCRuleStack* T = MCScreen_GetSlot(I); T && MCScreen_CanItemQuickReplace(I, All, true) && MCMenu_MayPlace(I, All)) { const int32 Had = FMath::Max(0, T->Count), Now = FMath::Min(MCScreen_QuickCraftPlaceCount(Over.Num(), How, All) + Had, MCMenu_SlotMax(I, All)); Left -= Now - Had; *T = All; T->Count = Now; } K.Hand.Count = Left; MenuTidy(K.Hand);
	}
	void ClickDrag(const FClick& K) // 0 begins, 1 adds a slot, 2 ends; anything out of turn stops it
	{
		const int32 Was = GMCScr.QuickCraftMenuStatus, Now = K.Button & 3, How = K.Button >> 2 & 3; TArray<int32>& Over = GMCScr.QuickCraftMenuSlots; GMCScr.QuickCraftMenuStatus = Now;
		if (K.Hand.Count > 0 && (Now == Was || (Was == 1 && Now == 2)))
		{
			if (Now == 0 && (How < 2 || (How == 2 && K.Conn->IsInstabuild()))) { GMCScr.QuickCraftMenuStatus = 1; GMCScr.QuickCraftMenuType = How; Over.Reset(); return; }
			if (Now == 1) { if (K.At && MCScreen_CanItemQuickReplace(K.Slot, K.Hand, true) && MCMenu_MayPlace(K.Slot, K.Hand) && (GMCScr.QuickCraftMenuType == 2 || K.Hand.Count > Over.Num())) Over.AddUnique(K.Slot); return; }
			if (Now == 2) { if (Over.Num() == 1) { const int32 Only = Over[0], Type = GMCScr.QuickCraftMenuType; MCScreen_QuickCraftMenuReset(); return MCMenu_DoClick(Only, Type, 0, K.Conn); } MenuSpread(K); }
		}
		MCScreen_QuickCraftMenuReset();
	}
	void ClickGather(const FClick& K) // a double click: the same item from everywhere, full stacks last
	{
		FMCRuleStack& Hand = K.Hand; if (!K.At || Hand.Count <= 0 || (K.At->Count > 0 && MCMenu_MayPickup(K.Slot))) return; const int32 Max = MCMenu_MaxStack(Hand), N = MCScreen_SlotCount();
		for (int32 At = 0; At < N * 2 && Hand.Count < Max; ++At) { const int32 I = K.Button ? N - 1 - At % N : At % N; const FMCRuleStack* T = MCScreen_GetSlot(I); if (MenuFilled(T) && (At >= N || T->Count != Max) && MCScreen_CanItemQuickReplace(I, Hand, true) && MCMenu_MayPickup(I) && MCMenu_CanTakeForPickAll(I)) Hand.Count += MenuSafeTake(I, T->Count, Max - Hand.Count).Count; }
	}
}

void MCMenu_EachPart(const TArray<uint8>& Patch, TFunctionRef<void(int32 Comp, FMCReader& Value)> Do, TArray<int32>* Gone) { FMenuPatch P; if (!Patch.Num() || !P.Read(Patch)) return; for (const TPair<int32, TArray<uint8>>& Part : P.Added) { FMCReader R(Part.Value.GetData(), Part.Value.Num()); Do(Part.Key, R); } if (Gone) *Gone = P.Gone; }
int32 MCMenu_CompId(const TCHAR* Name) { for (int32 I = 0; I < (int32)MCItemIcons::GCompTypeCount; ++I) if (FString(UTF8_TO_TCHAR(MCItemIcons::GCompTypes[I].Name)) == Name) return I; return -1; }
bool MCMenu_PatchValue(const TArray<uint8>& Patch, int32 Comp, TArray<uint8>& Out, bool& bGone)
{
	FMenuPatch P; if (!P.Read(Patch)) return false; bGone = P.Gone.Contains(Comp); if (bGone) return true; const TArray<uint8>* V = P.Find(Comp); if (V) Out = *V; return V != nullptr;
}
bool MCMenu_Has(const FMCRuleStack& S, int32 Comp)
{
	if (S.Count <= 0 || S.ItemId < 0) return false;
	if (S.Ext.Patch.Num()) { FMenuPatch P; if (P.Read(S.Ext.Patch)) { if (P.Find(Comp)) return true; if (P.Gone.Contains(Comp)) return false; } }
	return MCStackFacts_Kind(MCItemModels::NameOf(S.ItemId)).Contains(Comp);
}

bool MCMenu_SameItem(const FMCRuleStack& A, const FMCRuleStack& B)
{
	if (A.Count <= 0 || B.Count <= 0 || A.ItemId != B.ItemId) return false; if (A.Ext.Patch == B.Ext.Patch) return true; if (A.Ext.Patch.Num() != B.Ext.Patch.Num()) return false;
	FMCHashedPatch P, Q; if (!MCItemHash_Patch(A.Ext.Patch, P) || !MCItemHash_Patch(B.Ext.Patch, Q) || !P.bExact || !Q.bExact) return false;
	P.Added.Sort(); Q.Added.Sort(); P.Removed.Sort(); Q.Removed.Sort(); return P.Added == Q.Added && P.Removed == Q.Removed;
}

bool MCMenu_Matches(const FMCRuleStack& A, const FMCRuleStack& B) { return A.Count <= 0 && B.Count <= 0 ? true : A.Count == B.Count && MCMenu_SameItem(A, B); }

int32 MCMenu_MaxStack(const FMCRuleStack& S)
{
	if (S.Ext.Patch.Num()) { FMenuPatch P; if (P.Read(S.Ext.Patch)) { if (const TArray<uint8>* V = P.Find(MCC_MAX_STACK_SIZE); V && V->Num()) { FMCReader R(V->GetData(), V->Num()); return R.ReadVarInt(); } if (P.Gone.Contains(MCC_MAX_STACK_SIZE)) return 1; } }
	return MCItem_MaxStack(S.ItemId);
}

void MCMenu_ReadPropertySets(FMCReader R)
{
	GMenuSets.Reset(); const int32 N = R.ReadVarInt();
	for (int32 i = 0; i < N && !R.Eof(); ++i) { FString Name = R.ReadUtf(); Name.RemoveFromStart(TEXT("minecraft:")); TSet<int32>& Set = GMenuSets.Add(Name); for (int32 C = R.ReadVarInt(); C > 0 && !R.Eof(); --C) Set.Add(R.ReadVarInt()); }
}
bool MCMenu_PropertySet(const TCHAR* Name, int32 ItemId) { const TSet<int32>* S = GMenuSets.Find(Name); return S && S->Contains(ItemId); }

bool MCMenu_MayPlace(int32 Slot, const FMCRuleStack& S)
{
	if (Slot == MenuResultSlot()) return false;
	switch (GMCScr.Kind)
	{
	case MC_SCR_INVENTORY: if (Slot >= 5 && Slot <= 8) { bool bCan; return MenuEquip(S, nullptr, bCan) == 9 - Slot && bCan; } return true; // ArmorSlot
	case MC_SCR_FURNACE: case MC_SCR_BLAST_FURNACE: case MC_SCR_SMOKER: return Slot != 1 || MCMenu_Has(S, MCC_COOKING_FUEL) || MenuIs(S, TEXT("bucket")); // FurnaceFuelSlot
	case MC_SCR_BREWING:
		if (Slot <= 2) return MCMenu_PropertySet(TEXT("brewing_input"), S.ItemId) || MenuTag(S, TEXT("brewing_potion_inputs"));
		return Slot == 3 ? MCMenu_PropertySet(TEXT("brewing_reagent"), S.ItemId) : Slot != 4 || MCMenu_Has(S, MCC_BREWING_FUEL);
	case MC_SCR_SHULKER: return Slot >= 27 || MenuFits(S); // ShulkerBoxSlot
	case MC_SCR_CRAFTER: return Slot >= 9 || GMCScr.ContainerData.FindRef(GMCScr.ContainerId).FindRef(Slot) != 1; // CrafterSlot
	case MC_SCR_GRINDSTONE: return Slot > 1 || MenuDamageable(S) || MenuEnchants(S, MCC_ENCHANTMENTS) || MenuEnchants(S, MCC_STORED_ENCHANTMENTS);
	case MC_SCR_SMITHING: return Slot > 2 || MCMenu_PropertySet(Slot == 0 ? TEXT("smithing_template") : Slot == 1 ? TEXT("smithing_base") : TEXT("smithing_addition"), S.ItemId);
	case MC_SCR_LOOM:
		if (Slot == 0) return MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("_banner")); // BannerItem
		return Slot == 1 ? MenuTag(S, TEXT("loom_dyes")) && MCMenu_Has(S, MCC_DYE) : Slot != 2 || (MenuTag(S, TEXT("loom_patterns")) && MCMenu_Has(S, MCC_PROVIDES_BANNER_PATTERNS));
	case MC_SCR_CARTOGRAPHY: return Slot == 0 ? MCMenu_Has(S, MCC_MAP_ID) : Slot != 1 || MenuIs(S, TEXT("paper")) || MenuIs(S, TEXT("map")) || MenuIs(S, TEXT("glass_pane"));
	case MC_SCR_ENCHANT: return Slot != 1 || MenuIs(S, TEXT("lapis_lazuli"));
	case MC_SCR_BEACON: return Slot != 0 || MenuTag(S, TEXT("beacon_payment_items"));
	case MC_SCR_MOUNT: return Slot > 1 || MenuMountWears(S, Slot == 0 ? 7 : 6);
	default: return true;
	}
}

bool MCMenu_MayPickup(int32 Slot)
{
	const FMCRuleStack* S = MCScreen_GetSlot(Slot); if (!S) return false;
	if ((GMCScr.Kind == MC_SCR_INVENTORY && Slot >= 5 && Slot <= 8) || (GMCScr.Kind == MC_SCR_MOUNT && Slot <= 1)) return MenuCreative() || !MenuNoArmorChange(*S);
	if (Slot != MenuResultSlot()) return true;
	if (GMCScr.Kind == MC_SCR_ANVIL) { const int32 Cost = MenuData(0); return Cost > 0 && (MenuCreative() || GMCHudState.XpLevel >= Cost); }
	return GMCScr.Kind == MC_SCR_CRAFTER ? false : GMCScr.Kind != MC_SCR_MERCHANT || MenuActiveOffer() != nullptr; // NonInteractiveResultSlot, MerchantResultSlot
}

int32 MCMenu_SlotMax(int32 Slot, const FMCRuleStack& S)
{
	const uint8 K = GMCScr.Kind; const bool bOne = (K == MC_SCR_INVENTORY && Slot >= 5 && Slot <= 8) || (K == MC_SCR_MOUNT && Slot <= 1) || (K == MC_SCR_BREWING && Slot <= 2) || ((K == MC_SCR_ENCHANT || K == MC_SCR_BEACON) && Slot == 0) || (MenuFurnace() && Slot == 1 && MenuIs(S, TEXT("bucket")));
	return bOne ? 1 : FMath::Min(99, MCMenu_MaxStack(S));
}

bool MCMenu_CanTakeForPickAll(int32 Slot) // canTakeItemForPickAll: MerchantMenu never; the menus with their own result container not from the result
{
	switch (GMCScr.Kind) { case MC_SCR_MERCHANT: return false; case MC_SCR_INVENTORY: case MC_SCR_CRAFTING: case MC_SCR_SMITHING: case MC_SCR_CARTOGRAPHY: case MC_SCR_STONECUTTER: return Slot != MenuResultSlot(); default: return true; }
}

bool MCMenu_MoveItemStackTo(FMCRuleStack& Stack, int32 Start, int32 End, bool bBack)
{
	bool bChanged = false; const int32 First = bBack ? End - 1 : Start, Step = bBack ? -1 : 1;
	if (MenuStackable(Stack)) for (int32 i = First; Stack.Count > 0 && i >= Start && i < End; i += Step)
	{
		FMCRuleStack* T = MCScreen_GetSlot(i); if (!MenuFilled(T) || !MCMenu_SameItem(Stack, *T)) continue; const int32 N = FMath::Min(Stack.Count, MCMenu_SlotMax(i, *T) - T->Count); if (N > 0) { T->Count += N; Stack.Count -= N; bChanged = true; }
	}
	if (Stack.Count > 0) for (int32 i = First; i >= Start && i < End; i += Step)
	{
		FMCRuleStack* T = MCScreen_GetSlot(i); if (!T || T->Count > 0 || !MCMenu_MayPlace(i, Stack)) continue; const int32 N = FMath::Min(Stack.Count, MCMenu_SlotMax(i, Stack)); *T = Stack; T->Count = N; Stack.Count -= N; bChanged = true; break;
	}
	return bChanged;
}

void MCMenu_SlotsChanged()
{
	FMCRuleStack* Out = MCScreen_GetSlot(MenuResultSlot()); if (!Out) return; const FMCRuleStack None; const auto In = [&None](int32 i) -> const FMCRuleStack& { const FMCRuleStack* S = MCScreen_GetSlot(i); return S ? *S : None; };
	bool bNew = false; for (int32 i = 0; i < 3 && i != MenuResultSlot(); ++i) bNew |= !MCMenu_Matches(In(i), GMenuIn[i]); // an input is another one than when this was last worked out
	switch (GMCScr.Kind)
	{
	case MC_SCR_ANVIL: if (bNew) { const FMenuAnvil A = MenuAnvil(In(0), In(1)); *Out = A.Result; MenuData(0) = (int16)FMath::Min(A.Cost, 32767); } break;
	case MC_SCR_GRINDSTONE: if (bNew) *Out = MenuGrind(In(0), In(1)); break;
	case MC_SCR_SMITHING: if (bNew) *Out = None; break;
	case MC_SCR_CARTOGRAPHY: if (In(0).Count <= 0 || In(1).Count <= 0) *Out = None; break; // setupResultSlot runs through the access, which is empty on the client
	case MC_SCR_STONECUTTER:
	{
		if (In(0).ItemId != GMenuIn[0].ItemId) { MenuData(0) = -1; *Out = None; GMenuIn[0] = In(0); break; }
		if (Out->Count <= 0 && In(0).Count > 0 && GMCScr.ContainerData.FindRef(GMCScr.ContainerId).Contains(0)) *Out = MenuCut(In(0), MenuData(0)); break; // one was taken
	}
	case MC_SCR_LOOM:
	{
		if (!bNew) break; if (In(0).Count <= 0 || In(1).Count <= 0) { *Out = None; MenuData(0) = -1; break; }
		const TArray<FString> Was = MenuPatterns(GMenuIn[0], GMenuIn[1], GMenuIn[2]), Now = MenuPatterns(In(0), In(1), In(2)); int16& At = MenuData(0); At = (int16)(Now.Num() == 1 ? 0 : Was.IsValidIndex(At) ? Now.IndexOfByKey(Was[At]) : -1);
		if (At >= 0 && MenuLayers(In(0)) >= 6) At = -1; *Out = At >= 0 ? MenuWeave(In(0), In(1), Now[At]) : None; break;
	}
	case MC_SCR_MERCHANT: if (GMCScr.MerchantOffers.Num()) { const FMCScrMerchantOffer* O = MenuActiveOffer(); *Out = O && !O->bOutOfStock ? O->Result : None; } break;
	default: break;
	}
	if (bNew) for (int32 i = 0; i < 3; ++i) GMenuIn[i] = In(i);
}

void MCMenu_ButtonResult()
{
	FMCRuleStack* Out = MCScreen_GetSlot(MenuResultSlot()); const FMCRuleStack* In = MCScreen_GetSlot(0); if (!Out || !In) return;
	if (GMCScr.Kind == MC_SCR_STONECUTTER) *Out = MenuCut(*In, MenuData(0));
	else if (GMCScr.Kind == MC_SCR_LOOM) { const TArray<FString> Now = MenuPatterns(*In, *MCScreen_GetSlot(1), *MCScreen_GetSlot(2)); if (Now.IsValidIndex(MenuData(0))) *Out = MenuWeave(*In, *MCScreen_GetSlot(1), Now[MenuData(0)]); }
}

void MCMenu_AnvilNamed()
{
	FMCRuleStack* Out = MCScreen_GetSlot(2); if (GMCScr.Kind != MC_SCR_ANVIL || !Out) return; const FMenuAnvil A = MenuAnvil(*MCScreen_GetSlot(0), *MCScreen_GetSlot(1)); *Out = A.Result; MenuData(0) = (int16)FMath::Min(A.Cost, 32767);
}

int32 MCMenu_Price(const FMCScrMerchantOffer& O) { const int32 Base = O.CostA.Count, Demand = FMath::Max(0, FMath::FloorToInt32(Base * O.Demand * O.PriceMultiplier)); return FMath::Clamp(Base + Demand + O.SpecialPriceDiff, 1, MCMenu_MaxStack(O.CostA)); }
bool MCMenu_CostTest(const FMCRuleStack& Cost, const FMCRuleStack& S)
{
	if (S.Count <= 0 || S.ItemId != Cost.ItemId) return false; if (!Cost.Ext.Patch.Num() || Cost.Ext.Patch == S.Ext.Patch) return true;
	FMenuPatch Want, Have; if (!Want.Read(Cost.Ext.Patch) || !Have.Read(S.Ext.Patch)) return false;
	for (const TPair<int32, TArray<uint8>>& W : Want.Added)
	{
		const TArray<uint8>* H = Have.Find(W.Key); if (!H) { if (MCMenu_Has(S, W.Key) && W.Value.Num() == 1 && W.Value[0] == 0) continue; return false; } // not in the patch: the item's own value, which the client knows here only when it is zero or empty
		if (*H == W.Value) continue; const FString Name = UTF8_TO_TCHAR(MCItemIcons::GCompTypes[W.Key].Name); int32 A = 0, B = 1; bool bA = true, bB = true; if (!H->Num() || !W.Value.Num()) return false;
		FMCReader Ra(W.Value.GetData(), W.Value.Num()), Rb(H->GetData(), H->Num()); if (!MCItemHash_Component(Ra, Name, A, bA) || !MCItemHash_Component(Rb, Name, B, bB) || !bA || !bB || A != B) return false;
	}
	return true;
}

void MCMenu_DoClick(int32 Slot, int32 Button, int32 Input, UMCConnection* Conn)
{
	if (Slot >= MCScreen_SlotCount()) return; for (int32 I = 0; I < 3; ++I) { const FMCRuleStack* S = MCScreen_GetSlot(I); GMenuIn[I] = S ? *S : FMCRuleStack(); }
	static void (* const Kinds[])(const FClick&) = { ClickPlain, ClickShift, ClickNumber, ClickCopy, ClickThrow, ClickDrag, ClickGather }; const FClick K{ Slot, Button, Conn, Slot >= 0 ? MCScreen_GetSlot(Slot) : nullptr, GMCScr.Carried };
	if (Input != 5 && GMCScr.QuickCraftMenuStatus) MCScreen_QuickCraftMenuReset(); else if (Input >= 0 && Input < UE_ARRAY_COUNT(Kinds)) Kinds[Input](K); MCMenu_SlotsChanged();
}
