// MCRegistryData.cpp, see MCRegistryData.h.
#include "Net/MCRegistryData.h"
#include "Gui/MCHud.h"         // MCHud_Text
#include "Net/MCBuffer.h"      // FNbtTag
#include "Net/MCServerPacks.h" // MCPackWorldTexture
#include "Net/MCTagStore.h"
#include "World/MCBlockFx.h"   // SoundName
#include "Gui/MCTooltip.h"     // MCLang
#include "Generated/MCMenuRules.generated.h"

bool MCMob_TextureExists(const FString& Name); // Entity/MCModelDraw.cpp
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // Net/MCConnection.cpp: names in the order the server synced them

static TMap<FString, TSharedPtr<FNbtTag>> GMCRegData; static int32 GMCRegVersion = 0; // "registry|namespace:path"; only the entries that came with data, copied: the connection's own list is emptied when it configures anew

static FString MCRegD_Key(const TCHAR* Registry, const FString& Id)
{
	FString R = Registry; R.RemoveFromStart(TEXT("minecraft:")); return R + TEXT("|") + (Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id);
}
void MCReg_Sync(const TMap<FString, TArray<TPair<FString, FNbtTag>>>& All)
{
	GMCRegData.Reset(); ++GMCRegVersion; static const TSet<FString> Else = { TEXT("minecraft:worldgen/biome"), TEXT("minecraft:dimension_type"), TEXT("minecraft:timeline"), TEXT("minecraft:dialog"), TEXT("minecraft:chat_type") }; // their owners read the connection's list
	for (const auto& R : All) if (!Else.Contains(R.Key)) for (const TPair<FString, FNbtTag>& E : R.Value) if (E.Value.Type == ENbtType::Compound || E.Value.Type == ENbtType::List) GMCRegData.Add(MCRegD_Key(*R.Key, E.Key), MakeShared<FNbtTag>(E.Value));
}
int32 MCReg_Version() { return GMCRegVersion; }

static TArray<TSharedPtr<FNbtTag>> GMCRegDirect; static TMap<FString, int32> GMCRegDirectOf; // [i] is number -2 - i and name "~i"; found by registry and content; never emptied: stacks keep their names over a new configuration
static const TSharedPtr<FNbtTag>* MCRegD_Direct(const FString& Id) { if (Id.Len() < 2 || Id[0] != TEXT('~')) return nullptr; const int32 I = FCString::Atoi(*Id + 1); return GMCRegDirect.IsValidIndex(I) ? &GMCRegDirect[I] : nullptr; }
static void MCRegD_Print(const FNbtTag& T, FString& Out) // content as text, to know it again
{
	Out += FString::Printf(TEXT("%d%s;%d;%d;%d;%lld;%g;%g"), (int32)T.Type, *T.Str, T.B, T.S, T.I, (long long)T.L, T.F, T.D); for (const int32 V : T.IntArray) Out += FString::Printf(TEXT(",%d"), V);
	for (const auto& E : T.List) { Out += TEXT("["); if (E) MCRegD_Print(*E, Out); } for (const auto& E : T.Compound) { Out += TEXT("{") + E.Key + TEXT("="); if (E.Value) MCRegD_Print(*E.Value, Out); }
}
int32 MCReg_Direct(const TCHAR* Registry, FNbtTag&& Data)
{
	FString Key(Registry); Key.RemoveFromStart(TEXT("minecraft:")); MCRegD_Print(Data, Key); if (const int32* I = GMCRegDirectOf.Find(Key)) return -2 - *I;
	if (GMCRegDirect.Num() >= 16384) return -1; GMCRegDirectOf.Add(MoveTemp(Key), GMCRegDirect.Num()); return -2 - GMCRegDirect.Add(MakeShared<FNbtTag>(MoveTemp(Data)));
}
FString MCReg_DirectName(const TCHAR* Registry, int32 Id) { return Id <= -2 && GMCRegDirect.IsValidIndex(-2 - Id) ? FString::Printf(TEXT("~%d"), -2 - Id) : FString(); }
int32 MCReg_ReadHolder(const TCHAR* Registry, FMCReader& R) // the number of an entry, or 0 and all that it says: then it is kept as if it stood in the registry
{
	struct FShape { const TCHAR* Registry; const TCHAR* Says; }; static const FShape Shapes[] = { { TEXT("trim_material"), TEXT("s palette_id,t description") }, { TEXT("trim_pattern"), TEXT("s asset_id,t description,b decal") }, { TEXT("instrument"), TEXT("n sound_event,f use_duration,f range,i durability_damage,t description") }, { TEXT("jukebox_song"), TEXT("n sound_event,t description,f length_in_seconds,i comparator_output") }, { TEXT("painting_variant"), TEXT("i width,i height,s asset_id,T title,T author") }, { TEXT("banner_pattern"), TEXT("s asset_id,s translation_key") } }; // s a word, i a whole number, f a number, b yes or no, t a text, T perhaps a text, n a sound
	if (const int32 Known = R.ReadVarInt()) return Known - 1; FNbtTag Entry; Entry.Type = ENbtType::Compound; TArray<FString> All; for (const FShape& S : Shapes) if (!FCString::Strcmp(S.Registry, Registry)) FString(S.Says).ParseIntoArray(All, TEXT(",")); for (const FString& One : All)
	{
		FNbtTag V; auto Is = [&V](ENbtType T) { V.Type = T; }; switch (One[0])
		{
		case 's': Is(ENbtType::String); V.Str = R.ReadUtf(); break; case 'i': Is(ENbtType::Int); V.I = R.ReadVarInt(); break; case 'f': Is(ENbtType::Float); V.F = R.ReadFloat(); break; case 'b': Is(ENbtType::Byte); V.B = R.ReadBool(); break; case 'T': if (!R.ReadBool()) continue; [[fallthrough]]; case 't': if (!FMCNbt_ReadTag(R, V, true)) continue; break;
		case 'n': Is(ENbtType::String); if (const int32 Id = R.ReadVarInt()) V.Str = MCBlockFx::SoundName(Id - 1); else { V.Str = R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); } break; default: break;
		}
		Entry.Compound.Add(One.Mid(2), MakeUnique<FNbtTag>(MoveTemp(V)));
	}
	return MCReg_Direct(Registry, MoveTemp(Entry));
}
FString MCReg_HolderName(const TCHAR* Registry, FMCReader& R) { const int32 Id = MCReg_ReadHolder(Registry, R); FString N = MCEntity_RegistryName(*(FString(TEXT("minecraft:")) + Registry), Id); N.RemoveFromStart(TEXT("minecraft:")); return N; }
const FNbtTag* MCReg_Find(const TCHAR* Registry, const FString& Id) { if (const TSharedPtr<FNbtTag>* D = MCRegD_Direct(Id)) return D->Get(); const TSharedPtr<FNbtTag>* T = GMCRegData.Num() && !Id.IsEmpty() ? GMCRegData.Find(MCRegD_Key(Registry, Id)) : nullptr; return T ? T->Get() : nullptr; }
const FNbtTag* MCReg_At(const TCHAR* Registry, int32 NetId) { return GMCRegData.Num() || NetId <= -2 ? MCReg_Find(Registry, MCEntity_RegistryName(*(FString(TEXT("minecraft:")) + Registry), NetId)) : nullptr; }

const FNbtTag* MCReg_Get(const FNbtTag* T, const TCHAR* Path)
{
	TArray<FString> P; FString(Path).ParseIntoArray(P, TEXT(".")); for (const FString& K : P) { if (!T || T->Type != ENbtType::Compound) return nullptr; T = T->Find(K); } return T;
}
FString MCReg_Str(const FNbtTag* T, const TCHAR* Path) { T = MCReg_Get(T, Path); return T && T->Type == ENbtType::String ? T->Str : FString(); }
static double MCRegD_Number(const FNbtTag* T, double Def)
{
	if (T) switch (T->Type) { case ENbtType::Byte: return T->B; case ENbtType::Short: return T->S; case ENbtType::Int: return T->I; case ENbtType::Long: return (double)T->L; case ENbtType::Float: return T->F; case ENbtType::Double: return T->D; default: break; }
	return Def;
}
double MCReg_Num(const FNbtTag* T, const TCHAR* Path, double Def) { return MCRegD_Number(MCReg_Get(T, Path), Def); }
FMCRichText MCReg_Text(const FNbtTag* T, const TCHAR* Path) { T = MCReg_Get(T, Path); return T ? MCHud_Text(*T) : FMCRichText(); }
FString MCReg_Sound(const FNbtTag* T, const TCHAR* Path) { T = MCReg_Get(T, Path); return !T ? FString() : T->Type == ENbtType::String ? T->Str : MCReg_Str(T, TEXT("sound_id")); }

static FString MCRegD_Type(const FNbtTag* T) { FString S = MCReg_Str(T, TEXT("type")); S.RemoveFromStart(TEXT("minecraft:")); return S; }
float MCReg_Level(const FNbtTag* V, int32 Level)
{
	if (!V) return 0.0f; if (V->Type != ENbtType::Compound) return (float)MCRegD_Number(V, 0.0); const FString T = MCRegD_Type(V); const auto Sub = [&](const TCHAR* K) { return MCReg_Level(V->Find(K), Level); };
	if (T == TEXT("linear")) return (float)MCReg_Num(V, TEXT("base"), 0.0) + (float)MCReg_Num(V, TEXT("per_level_above_first"), 0.0) * (Level - 1);
	if (T == TEXT("clamped")) return FMath::Clamp(Sub(TEXT("value")), (float)MCReg_Num(V, TEXT("min"), 0.0), (float)MCReg_Num(V, TEXT("max"), 0.0));
	if (T == TEXT("fraction")) { const float D = Sub(TEXT("denominator")); return D == 0.0f ? 0.0f : Sub(TEXT("numerator")) / D; }
	if (T == TEXT("levels_squared")) return (float)(Level * Level) + (float)MCReg_Num(V, TEXT("added"), 0.0);
	if (T == TEXT("exponent")) return FMath::Pow(Sub(TEXT("base")), Sub(TEXT("power")));
	if (T == TEXT("lookup")) { const FNbtTag* L = V->Find(TEXT("values")); return L && Level >= 1 && Level <= L->List.Num() ? (float)MCRegD_Number(L->List[Level - 1].Get(), 0.0) : Sub(TEXT("fallback")); }
	return (float)MCReg_Num(V, TEXT("value"), 0.0); // constant
}
float MCReg_ValueEffect(const FNbtTag* E, int32 Level, float In) // remove_binomial is random and only the server's: nothing the client works out uses it
{
	if (!E || E->Type != ENbtType::Compound) return In; const FString T = MCRegD_Type(E);
	if (T == TEXT("add")) return In + MCReg_Level(E->Find(TEXT("value")), Level); if (T == TEXT("set")) return MCReg_Level(E->Find(TEXT("value")), Level); if (T == TEXT("multiply")) return In * MCReg_Level(E->Find(TEXT("factor")), Level);
	if (T == TEXT("exponential")) return (float)(In * FMath::Pow((double)MCReg_Level(E->Find(TEXT("base")), Level), (double)MCReg_Level(E->Find(TEXT("exponent")), Level)));
	if (T == TEXT("all_of")) if (const FNbtTag* L = E->Find(TEXT("effects"))) for (const TUniquePtr<FNbtTag>& X : L->List) In = MCReg_ValueEffect(X.Get(), Level, In);
	return In;
}

FString MCReg_EntityTexture(const FString& Asset)
{
	if (Asset.IsEmpty()) return FString(); FString Ns = TEXT("minecraft"), P = Asset; Asset.Split(TEXT(":"), &Ns, &P); const FString Pre = Ns == TEXT("minecraft") || Ns.IsEmpty() ? FString() : Ns + TEXT(":");
	return P.RemoveFromStart(TEXT("entity/")) ? Pre + P : TEXT("@") + Pre + P;
}
bool MCReg_HasTexture(const FString& T) { return !T.IsEmpty() && ((!T.Contains(TEXT(":")) && !T.StartsWith(TEXT("@")) && MCMob_TextureExists(T)) || MCPackWorldTexture(TEXT("mob/") + T)); }
FString MCReg_PatternKey(const FString& Pattern)
{
	const FString Key = MCReg_Str(MCReg_Find(TEXT("banner_pattern"), Pattern), TEXT("translation_key")); return Key.IsEmpty() ? TEXT("block.minecraft.banner.") + Pattern : Key;
}
int32 MCReg_EnchantMax(const FString& Name)
{
	if (const FNbtTag* D = MCReg_Find(TEXT("enchantment"), Name)) return (int32)MCReg_Num(D, TEXT("max_level"), 1); FString N = Name; N.RemoveFromStart(TEXT("minecraft:"));
	for (const MCMenuRulesGen::FEnchant& G : MCMenuRulesGen::GEnchants) if (N == UTF8_TO_TCHAR(G.Name)) return G.MaxLevel; return 0;
}
FMCRichText MCReg_EnchantName(int32 NetId, int32 Level)
{
	const FString Full = MCEntity_RegistryName(TEXT("minecraft:enchantment"), NetId); if (Full.IsEmpty()) return FMCRichText(); const FNbtTag* D = MCReg_Find(TEXT("enchantment"), Full);
	FMCRichText T = D ? MCReg_Text(D, TEXT("description")) : MCPlainText(MCLang(*(TEXT("enchantment.") + (Full.Contains(TEXT(":")) ? Full : TEXT("minecraft:") + Full).Replace(TEXT(":"), TEXT(".")).Replace(TEXT("/"), TEXT(".")))));
	const int32 Color = GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), NetId) ? 0xFF5555 : 0xAAAAAA; for (FMCTextRun& R : T) if (!R.bHasColor) { R.bHasColor = true; R.Color = Color; } // mergeStyles: the description's own colour stays
	if (Level != 1 || MCReg_EnchantMax(Full) != 1) { FMCTextRun R; if (T.Num()) { R = T[0]; } else { R.bHasColor = true; R.Color = Color; } R.Text = TEXT(" ") + MCLang(*FString::Printf(TEXT("enchantment.level.%d"), Level)); T.Add(R); } // appended to the root: it takes the root's style
	return T;
}
FString MCReg_PatternTexture(const FString& Pattern, const TCHAR* Kind)
{
	FString Asset = MCReg_Str(MCReg_Find(TEXT("banner_pattern"), Pattern), TEXT("asset_id")); if (Asset.IsEmpty()) Asset = Pattern;
	FString Ns = TEXT("minecraft"), P = Asset; Asset.Split(TEXT(":"), &Ns, &P); return (Ns == TEXT("minecraft") || Ns.IsEmpty() ? FString() : Ns + TEXT(":")) + Kind + TEXT("/") + P;
}
