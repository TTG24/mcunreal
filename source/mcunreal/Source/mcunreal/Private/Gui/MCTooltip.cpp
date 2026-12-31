#include "Gui/MCTooltip.h"
#include "Net/MCMods.h"
#include "Dom/JsonObject.h"
#include "Generated/MCItemIcons.generated.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString MCPack_LangFormat(const FString& S); // %1$d and the like as %s
namespace
{
using FTexts = TMap<FString, FString>; using FRow = FMCLanguageRow; const FString Usual = TEXT("en_us"); FTexts Chosen; FString Code = Usual, Wanted = Usual; bool bFromRight = false; // Chosen: the translations of the language that is on. Wanted may be one that no pack brings at the moment
FString InData(const FString& Name) { return FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/lang") / Name + TEXT(".json"); }
bool Read(const FString& Of, FTexts& To, bool bFormats) // all texts of a language, from the player's own copy; none of them is in the program
{
	FString Text; TSharedPtr<FJsonObject> J; if (!FFileHelper::LoadFileToString(Text, *InData(Of)) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J) return false; To.Reserve(J->Values.Num()); for (const auto& V : J->Values) if (FString S; V.Value->TryGetString(S)) To.Add(FString(V.Key), bFormats ? MCPack_LangFormat(S) : S); return true;
}
const FTexts& English() { static const FTexts T = [] { FTexts E; if (!Read(Usual, E, false)) UE_LOG(LogMCUnreal, Error, TEXT("LANG: %s is missing, the launcher makes it again"), *InData(Usual)); return E; }(); return T; }
const TArray<FRow>& Own() // the languages of the game itself: [code, name, region, from the right]
{
	static const TArray<FRow> All = [] { TArray<FRow> R; FString Text; TSharedPtr<FJsonValue> V; const TArray<TSharedPtr<FJsonValue>>*L = nullptr, *C = nullptr; if (FFileHelper::LoadFileToString(Text, *InData(TEXT("index"))) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), V) && V && V->TryGetArray(L)) for (const auto& E : *L) if (E->TryGetArray(C) && C->Num() == 4) R.Add({ (*C)[0]->AsString(), (*C)[1]->AsString(), (*C)[2]->AsString(), (*C)[3]->AsBool() }); if (!R.Num()) R.Add({ Usual, TEXT("English"), TEXT("US"), false }); return R; }(); return All;
}
const FRow* RowOf(const TArray<FRow>& In, const FString& Of) { return In.FindByPredicate([&Of](const FRow& R) { return R.Code.Equals(Of, ESearchCase::CaseSensitive); }); }
}

// ---- which language ----

FString MCLang_Code() { return Code; } FString MCLang_Selected() { return Wanted; } bool MCLang_RightToLeft() { return bFromRight; }
const TArray<FMCLanguageRow>& MCLang_All() // with those of the packs, by their codes
{
	static TArray<FRow> All; static int32 Of = -1; if (Of == MCPacks_Version()) return All; Of = MCPacks_Version(); All = Own(); for (const FMCPackLanguage& L : MCPacks_Languages()) if (!RowOf(All, L.Code)) All.Add({ L.Code, L.Name, L.Region, L.bRightToLeft }); All.StableSort([](const FRow& A, const FRow& B) { return A.Code.Compare(B.Code, ESearchCase::CaseSensitive) < 0; }); return All;
}
void MCLang_Select(const FString& New)
{
	Wanted = New.IsEmpty() ? Usual : New; Chosen.Empty(); Code = Usual; bFromRight = false; ++GMCServerPackLangVersion; const FRow* R = Wanted == Usual ? nullptr : RowOf(MCLang_All(), Wanted); if (!R) return; const bool bOfPack = !RowOf(Own(), Wanted); if (!bOfPack && !Read(Wanted, Chosen, true)) { UE_LOG(LogMCUnreal, Warning, TEXT("LANG: cannot read %s"), *Wanted); return; } // the texts of one that only a pack has are among those of the pack
	Code = Wanted; bFromRight = R->bRightToLeft; UE_LOG(LogMCUnreal, Log, TEXT("LANG: %s, %d translations%s"), *Code, Chosen.Num(), bOfPack ? TEXT(", of a resource pack") : TEXT(""));
}
void MCLang_PacksChanged() { const FRow* R = RowOf(MCLang_All(), Wanted); if ((R ? Wanted : Usual) != Code || (R && Code != Usual && R->bRightToLeft != bFromRight)) MCLang_Select(FString(Wanted)); }

// ---- texts ----

bool MCLang_Has(const TCHAR* Key) { return English().Contains(Key) || GMCServerPackLang.Contains(Key) || GMCServerPackLangOwn.Contains(Key); } // packs and mods bring texts too
FString MCLang(const TCHAR* Key) { const FString K(Key); for (const FTexts* T : { (const FTexts*)&GMCServerPackLangOwn, (const FTexts*)&Chosen, (const FTexts*)&GMCServerPackLang, &English() }) if (T->Num()) if (const FString* S = T->Find(K)) return *S; return K; } // what a pack says comes before the game
FString MCLang(const TCHAR* Key, std::initializer_list<FString> With) { return MCLang_Fill(MCLang(Key), With); }
FString MCLang_Fill(const FString& T, TConstArrayView<FString> With)
{
	FString Out; int32 Next = 0; const int32 Num = T.Len(); for (int32 I = 0; I < Num; ++I)
	{
		if (T[I] != '%' || I + 1 == Num) { Out.AppendChar(T[I]); continue; } int32 At = I + 1, Which = 0; while (At < Num && FChar::IsDigit(T[At])) Which = Which * 10 + T[At++] - '0'; const bool bNumbered = Which > 0 && At + 1 < Num && T[At] == '$'; At = bNumbered ? At + 1 : I + 1;
		if (T[I + 1] == '%') { Out.AppendChar('%'); ++I; } else if (At < Num && (T[At] == 's' || T[At] == 'd')) { const int32 Take = bNumbered ? Which - 1 : Next++; if (With.IsValidIndex(Take)) Out += With[Take]; I = At; } else Out.AppendChar('%');
	}
	return Out;
}
FString MCLang_ItemName(int32 Item)
{
	static TArray<FString> Names; static int32 Of = -1; if (Item < 0 || Item >= MCItem_Count()) return FString(); if (Of != GMCServerPackLangVersion) { Of = GMCServerPackLangVersion; Names.Reset(); Names.SetNum(MCItem_Count()); } FString& N = Names[Item]; if (N.IsEmpty()) { const FString Id = Item < (int32)MCItemIcons::GItemCount ? TEXT("minecraft:") + FString(MCItemIcons::GItemNames[Item]) : MCMods_Items().Contains(Item) ? MCMods_Items()[Item].Name : FString(), End = TEXT(".") + Id.Replace(TEXT(":"), TEXT(".")).Replace(TEXT("/"), TEXT(".")), Block = TEXT("block") + End; N = MCLang(MCLang_Has(*Block) ? *Block : *(TEXT("item") + End)); } return N;
}

// ---- effects on the player ----

TArray<FMCLangEffect> GMCLEffects;
void MCLang_ApplyEffect(int32 Id, int32 Amplifier, int32 Duration, uint8 Flags) { FMCLangEffect* E = GMCLEffects.FindByPredicate([Id](const FMCLangEffect& X) { return X.EffectId == Id; }); (E ? *E : GMCLEffects.AddDefaulted_GetRef()) = { Id, Amplifier, Duration, Flags }; }
void MCLang_RemoveEffect(int32 Id) { GMCLEffects.RemoveAll([Id](const FMCLangEffect& E) { return E.EffectId == Id; }); }
void MCLang_TickEffects() { GMCLEffects.RemoveAll([](FMCLangEffect& E) { return E.Duration > 0 && !--E.Duration; }); } // below nothing: without end

static FAutoConsoleCommand GMCTestLangs(TEXT("mc.test.langs"), TEXT("Loads every language in turn and logs a few of its lines"), FConsoleCommandDelegate::CreateLambda([]
{
	const FString Was = MCLang_Code();
	for (const FMCLanguageRow& R : MCLang_All()) { MCLang_Select(R.Code); UE_LOG(LogMCUnreal, Log, TEXT("LANGTEST %s|%d|%s|%s|%s"), *R.Code, MCLang_RightToLeft() ? 1 : 0, *MCLang(TEXT("menu.singleplayer")), *MCLang(TEXT("block.minecraft.stone")), *MCLang(TEXT("options.title"))); }
	MCLang_Select(Was);
}));
