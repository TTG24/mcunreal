#include "Gui/MCArgSuggest.h"
#include "Net/MCMods.h"
#include "World/MCItemModels.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCHud.h"
#include "Gui/MCTabList.h"
#include "Gui/MCTooltip.h"
#include "Internationalization/LocKeyFuncs.h"
#include "Net/MCConnection.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockRegistry.h"

static bool Begins(const FString& Name, const FString& Written) { return Written.IsEmpty() || Name.StartsWith(Written); } // for Unreal nothing begins with an empty text
bool MCSugg_Fits(const FString& Written, const FString& Name) { for (int32 I = 0; I <= Name.Len(); ++I) if ((!I || Name[I - 1] == '.' || Name[I - 1] == '_' || Name[I - 1] == '/') && FStringView(Name).Mid(I).StartsWith(Written, ESearchCase::CaseSensitive)) return true; return false; }

namespace MCSuggest
{
enum EKind { BlockPos = 1, BlockState = 3, Bool = 4, ColumnPos = 5, Double = 11, Entity = 12, Float = 15, GameMode = 19, Greedy = 20, HeightMap = 21, HexColor = 22, Integer = 24, ItemStack = 28, Long = 29, Quoted = 42, Time = 58, Vec2 = 60, Vec3 = 61, Word = 62 };
using FNames = TArray<FString>; struct FOut { FNames Items; int32 Off = 0; }; // Off: where in the argument they go

const TCHAR* const Space = TEXT("minecraft:"); const FNames Modes = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }, Orders = { TEXT("nearest"), TEXT("furthest"), TEXT("random"), TEXT("arbitrary") }, Selectors = { TEXT("@p"), TEXT("@a"), TEXT("@r"), TEXT("@s"), TEXT("@e"), TEXT("@n") };
template <class F> FNames Named(int32 N, F Name) { FNames R; for (int32 I = 0; I < N; ++I) R.Add(FString(Space) + UTF8_TO_TCHAR(Name(I))); return R; }
const FNames& Items() { static const FNames N = [] { FNames R; for (int32 I = 0; I < MCItem_Count(); ++I) { const FString& Name = MCItemModels::NameOf(I); R.Add(Name.Contains(TEXT(":")) ? Name : Space + Name); } return R; }(); return N; }
const FNames& Components() { static const FNames N = Named(MCItemIcons::GCompTypeCount, [](int32 I) { return MCItemIcons::GCompTypes[I].Name; }); return N; }
const FNames& Entities() { static const FNames N = Named(MCEntityTypes::GEntityTypeIdCount, [](int32 I) { return MCEntityTypes::GEntityTypeIds[I]; }); return N; }
using FProps = TArray<TPair<FString, FNames>>; const TMap<FString, FProps>& Blocks() // each with its properties and what they can be
{
	static TMap<FString, FProps> All; if (!All.Num()) for (const FMCBlockState& S : GMCBlockRegistry.States) { FProps& P = All.FindOrAdd(FString(Space) + S.Name); for (const auto& V : S.Props) { auto* Of = P.FindByPredicate([&V](const auto& O) { return O.Key == V.Key; }); if (!Of) Of = &P.Emplace_GetRef(V.Key, FNames()); Of->Value.AddUnique(V.Value); } } return All;
}
FString Full(const FString& Id) { return Id.Contains(TEXT(":")) ? Id : Space + Id; }

void Offer(const FNames& From, const FString& Written, FNames& To) { const FString W = Written.ToLower(); for (const FString& N : From) if (MCSugg_Fits(W, N.ToLower())) To.Add(N); }
void OfferIds(const FNames& From, const FString& Written, FNames& To, const TCHAR* Before = TEXT(""), const TCHAR* After = TEXT("")) { const FString W = Written.ToLower(); const bool bWhole = W.Contains(TEXT(":")); for (const FString& N : From) { FString S, P = N; N.Split(TEXT(":"), &S, &P); if (bWhole ? MCSugg_Fits(W, N) : MCSugg_Fits(W, S) || MCSugg_Fits(W, P)) To.Add(Before + N + After); } }

struct FScan // goes along an argument
{
	const FString& S; int32 At = 0; explicit FScan(const FString& In) : S(In) {} bool End() const { return At >= S.Len(); } TCHAR Now() const { return End() ? 0 : S[At]; } bool Take(TCHAR C) { if (Now() != C) return false; ++At; return true; } void Blanks() { while (Now() == ' ') ++At; } FString Rest() const { return S.Mid(At); }
	template <class F> FString While(F Good) { const int32 From = At; while (!End() && Good(S[At])) ++At; return S.Mid(From, At - From); } FString Id() { return While([](TCHAR C) { return (C >= '0' && C <= '9') || (C >= 'a' && C <= 'z') || C == '_' || C == ':' || C == '/' || C == '.' || C == '-'; }); } FString Bare() { return While([](TCHAR C) { return GMC_IsPlain(C); }); }
	FString Text() { const TCHAR Q = Now(); if (Q != '"' && Q != '\'') return Bare(); ++At; const FString V = While([Q](TCHAR C) { return C != Q; }); Take(Q); return V; }
	void Value() { int32 Deep = 0; while (!End()) { const TCHAR C = Now(); if (C == '"' || C == '\'') { Text(); continue; } if (!Deep && (C == ' ' || C == ',' || C == ']' || C == '}')) return; ++At; if (C == '{' || C == '[') ++Deep; else if ((C == '}' || C == ']') && --Deep == 0) return; } } // of any kind, with all that is inside
};
// "[key=value,key=value]" as items, blocks and selectors have it. Where does the writing end?
enum class EPlace { Key, Equals, Value, After, Done };
struct FList { EPlace Place = EPlace::Key; FString Key; bool bNot = false, bFirst = true; }; // Key: the one whose value is due
FList Walk(FScan& R, bool bNots, TFunctionRef<FString()> ReadKey, TFunctionRef<bool(const FString& Key, bool bNot)> Known, TFunctionRef<bool(const FString& Key)> ReadValue)
{
	FList L; for (;; L.bFirst = false)
	{
		L.Place = EPlace::Key; R.Blanks(); if (L.bFirst && R.Take(']')) { L.Place = EPlace::Done; return L; } L.bNot = bNots && R.Take('!'); const int32 KeyAt = R.At; L.Key = ReadKey(); if (L.Key.IsEmpty() || !Known(L.Key, L.bNot)) { R.At = KeyAt; return L; }
		if (!L.bNot) { R.Blanks(); L.Place = EPlace::Equals; if (!R.Take('=')) return L; R.Blanks(); L.Place = EPlace::Value; const int32 ValueAt = R.At; if (!ReadValue(L.Key)) { R.At = ValueAt; return L; } } R.Blanks(); L.Place = EPlace::After; if (R.Take(']')) { L.Place = EPlace::Done; return L; } if (!R.Take(',')) return L;
	}
}

void Item(const FString& Written, FOut& O)
{
	FScan R(Written); if (!Items().Contains(Full(R.Id()))) { OfferIds(Items(), Written, O.Items); return; } if (!R.Take('[')) { if (R.End()) O.Items.Add(TEXT("[")); O.Off = R.At; return; } TSet<FString> Had; auto Known = [&Had](const FString& K, bool) { bool bTwice = false; if (!Components().Contains(Full(K))) return false; Had.Add(Full(K), &bTwice); return !bTwice; };
	const FList L = Walk(R, true, [&R] { return R.Id(); }, Known, [&R](const FString&) { const int32 From = R.At; R.Value(); return R.At > From; }); O.Off = R.At; const FString Rest = R.Rest(); if (L.Place == EPlace::Key) { if (!L.bNot && Rest.IsEmpty()) O.Items.Add(TEXT("!")); OfferIds(Components(), Rest, O.Items, TEXT(""), L.bNot ? TEXT("") : TEXT("=")); } else if (Rest.IsEmpty() && L.Place == EPlace::Equals) O.Items.Add(TEXT("=")); else if (Rest.IsEmpty() && L.Place == EPlace::After) O.Items = { TEXT(","), TEXT("]") };
}
void Block(const FString& Written, FOut& O)
{
	FScan R(Written); const FProps* P = Blocks().Find(Full(R.Id())); if (!P) { FNames Ids; Blocks().GetKeys(Ids); OfferIds(Ids, Written, O.Items); return; } if (!R.Take('[')) { if (R.End() && P->Num()) O.Items.Add(TEXT("[")); O.Off = R.At; return; } FNames Had; auto Values = [P](const FString& K) { const auto* V = P->FindByPredicate([&K](const auto& I) { return I.Key == K; }); return V ? &V->Value : nullptr; };
	const FList L = Walk(R, false, [&R] { return R.Text(); }, [&](const FString& K, bool) { return Values(K) && !Had.Contains(K); }, [&](const FString& K) { if (!Values(K)->Contains(R.Text())) return false; Had.Add(K); return true; }); O.Off = R.At; const FString Rest = R.Rest(), Low = Rest.ToLower();
	if (L.Place == EPlace::Key) { if (L.bFirst && Rest.IsEmpty()) O.Items.Add(TEXT("]")); for (const auto& I : *P) if (!Had.Contains(I.Key) && Begins(I.Key, Low)) O.Items.Add(I.Key + TEXT("=")); } else if (L.Place == EPlace::Value) O.Items = *Values(L.Key); else if (Rest.IsEmpty() && L.Place == EPlace::Equals) O.Items.Add(TEXT("=")); else if (Rest.IsEmpty() && L.Place == EPlace::After) { O.Items.Add(TEXT("]")); if (Had.Num() < P->Num()) O.Items.Add(TEXT(",")); }
}

// Where the player looks.
struct FSight { UMCConnection* Conn = MCSound_Connection(); FVector Eye, Way; FSight() : Eye(GMCPlayer.Pos + FVector(0, GMCPlayer.EyeHeight(), 0)) { const double P = FMath::DegreesToRadians((double)GMCPlayer.XRot), Y = FMath::DegreesToRadians((double)GMCPlayer.YRot); Way = FVector(-FMath::Sin(Y) * FMath::Cos(P), -FMath::Sin(P), FMath::Cos(Y) * FMath::Cos(P)); } bool Block(double Far, FMCBlockHit& H) const { return Conn && MCRaycastBlocks(*Conn, Eye, Way, Far, H); } };
FNames Who(bool bPlayers) // the names on the server, and what one looks at
{
	FNames N; for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) N.Add(E.Name); const FSight S; if (bPlayers || !S.Conn) return N; double Far = FMath::Max(GMCPlayer.AttrBlockRange, GMCPlayer.AttrEntityRange); FMCBlockHit B; if (S.Block(Far, B)) Far = FVector::Dist(S.Eye, FVector(B.PosX + B.CursorX, B.PosY + B.CursorY, B.PosZ + B.CursorZ));
	MCEntityPick::FHit H; if (MCEntityPick::Look(S.Conn->EntityStore, S.Eye, S.Way, Far, H) && H.DistSqr < FMath::Square(GMCPlayer.AttrEntityRange)) if (const FMCEntityRecord* E = S.Conn->EntityStore.Entities.Find(H.Owner)) N.Add(E->Uuid.ToString(EGuidFormats::DigitsWithHyphens)); return N;
}
enum class EValue { Name, Number, Range, Count, Order, Mode, Type, Map, Any }; struct FOption { const TCHAR* Name; EValue Is; bool bOften = false, bNotSelf = false; }; // bOften: as many times as one likes; bNotSelf: not for @s
const FOption Options[] = { { TEXT("name"), EValue::Name }, { TEXT("distance"), EValue::Range }, { TEXT("level"), EValue::Range }, { TEXT("x"), EValue::Number }, { TEXT("y"), EValue::Number }, { TEXT("z"), EValue::Number }, { TEXT("dx"), EValue::Number }, { TEXT("dy"), EValue::Number }, { TEXT("dz"), EValue::Number }, { TEXT("x_rotation"), EValue::Number }, { TEXT("y_rotation"), EValue::Number }, { TEXT("limit"), EValue::Count, false, true }, { TEXT("sort"), EValue::Order, false, true }, { TEXT("gamemode"), EValue::Mode },
	{ TEXT("team"), EValue::Name }, { TEXT("type"), EValue::Type }, { TEXT("tag"), EValue::Name, true }, { TEXT("nbt"), EValue::Any, true }, { TEXT("scores"), EValue::Map }, { TEXT("advancements"), EValue::Map }, { TEXT("predicate"), EValue::Any, true } };
void Target(const FString& Written, bool bPlayers, FOut& O)
{
	FScan R(Written); if (!R.Take('@')) { Offer(Who(bPlayers), Written, O.Items); if (Written.IsEmpty()) O.Items.Append(Selectors); return; } if (!Selectors.Contains(Written.Left(2))) { O.Items = Selectors; return; } const bool bSelf = R.Now() == 's'; ++R.At; if (!R.Take('[')) { if (R.End()) O.Items.Add(TEXT("[")); O.Off = R.At; return; }
	TSet<FString> Is, IsNot; auto Of = [](const FString& K) { return Algo::FindByPredicate(Options, [&K](const FOption& I) { return K == I.Name; }); }; auto May = [&](const FOption& I) { return (I.bOften || !Is.Contains(I.Name)) && !(bSelf && I.bNotSelf); }; const FList L = Walk(R, false, [&R] { return R.Text(); }, [&](const FString& K, bool) { const FOption* I = Of(K); return I && May(*I); }, [&](const FString& K)
	{
		const EValue V = Of(K)->Is; const bool bNot = (V == EValue::Name || V == EValue::Mode || V == EValue::Type || V == EValue::Any) && R.Take('!'); if (!bNot && !Of(K)->bOften && IsNot.Contains(K)) return false; R.Blanks(); const int32 From = R.At; auto Digits = [&R](const TCHAR* More) { return R.While([More](TCHAR C) { return FChar::IsDigit(C) || FCString::Strchr(More, C); }); }; bool bFine = true; switch (V)
		{
		case EValue::Name: R.Text(); break; case EValue::Number: bFine = Digits(TEXT(".-+eE")).Len() > 0; break; case EValue::Range: { const FString N = Digits(TEXT(".-+*")); bFine = N.Len() && !N.StartsWith(TEXT("-")); break; } case EValue::Count: bFine = FCString::Atoi(*Digits(TEXT("-"))) >= 1; break; case EValue::Order: bFine = Orders.Contains(R.Bare()); break; case EValue::Mode: bFine = Modes.Contains(R.Bare().ToLower()); break;
		case EValue::Type: bFine = R.Take('#') ? R.Id().Len() > 0 : Entities().Contains(Full(R.Id())); break; case EValue::Map: bFine = R.Now() == '{'; R.Value(); break; default: R.Value(); bFine = R.At > From; break;
		} if (bFine) (bNot ? IsNot : Is).Add(K); return bFine;
	});
	O.Off = R.At; const FString Rest = R.Rest(), Low = Rest.ToLower(); if (L.Place == EPlace::Key) { if (L.bFirst && Rest.IsEmpty()) O.Items.Add(TEXT("]")); for (const FOption& I : Options) if (May(I) && Begins(I.Name, Low)) O.Items.Add(FString(I.Name) + TEXT("=")); return; } if (Rest.IsEmpty() && L.Place == EPlace::Equals) { O.Items.Add(TEXT("=")); return; } if (Rest.IsEmpty() && L.Place == EPlace::After) { O.Items = { TEXT(","), TEXT("]") }; return; } if (L.Place != EPlace::Value) return;
	const EValue V = Of(L.Key)->Is; const bool bNot = Low.StartsWith(TEXT("!")), bPlain = !bNot && !IsNot.Contains(L.Key), bTurned = bNot || Low.IsEmpty(); if (V == EValue::Order) Offer(Orders, Rest, O.Items); else if (V == EValue::Mode) { for (const FString& M : Modes) if (Begins(M, Low.Mid(bNot))) { if (bTurned) O.Items.Add(TEXT("!") + M); if (bPlain) O.Items.Add(M); } } else if (V == EValue::Type) { if (bTurned) OfferIds(Entities(), Rest.Mid(bNot), O.Items, TEXT("!")); if (bPlain) OfferIds(Entities(), Rest, O.Items); }
}

void Place(int32 Kind, const FString& Written, FOut& O) // the block that one looks at, or "~ ~ ~"
{
	const bool bFlat = Kind == ColumnPos || Kind == Vec2, bExact = Kind == Vec2 || Kind == Vec3; const TCHAR* Here = Written.StartsWith(TEXT("^")) ? TEXT("^") : TEXT("~"); FNames All = { Here, Here, Here }; FMCBlockHit H; if (*Here == '~' && FSight().Block(GMCPlayer.AttrBlockRange, H)) { const int32 B[] = { H.PosX, H.PosY, H.PosZ }; const double In[] = { H.CursorX, H.CursorY, H.CursorZ }; for (int32 I = 0; I < 3; ++I) All[I] = bExact ? FString::Printf(TEXT("%.2f"), B[I] + In[I]) : LexToString(B[I]); } if (bFlat) All.RemoveAt(1);
	FNames Has; Written.ParseIntoArray(Has, TEXT(" ")); if (Has.Num() >= All.Num()) return; for (int32 I = 0; I < Has.Num(); ++I) All[I] = Has[I]; if (!GMC_ArgReads(Kind, FString::Join(All, TEXT(" ")))) return; FNames Ways; for (int32 N = Has.Num() + 1; N <= All.Num(); ++N) Ways.Add(FString::Join(MakeArrayView(All.GetData(), N), TEXT(" "))); Offer(Ways, Written, O.Items);
}
bool Argument(int32 Kind, const FString& Written, bool bPlayers, FOut& O) // false: only the server knows
{
	switch (Kind)
	{
	case ItemStack: Item(Written, O); return true; case BlockState: Block(Written, O); return true; case Entity: Target(Written, bPlayers, O); return true; case BlockPos: case ColumnPos: case Vec2: case Vec3: Place(Kind, Written, O); return true; case Bool: for (const TCHAR* V : { TEXT("true"), TEXT("false") }) if (Begins(V, Written)) O.Items.Add(V); return true; case GameMode: Offer(Modes, Written, O.Items); return true;
	case HexColor: Offer({ TEXT("F00"), TEXT("FF0000") }, Written, O.Items); return true; case HeightMap: Offer({ TEXT("world_surface"), TEXT("ocean_floor"), TEXT("motion_blocking"), TEXT("motion_blocking_no_leaves") }, Written, O.Items); return true; case Time: { constexpr int32 AnyNumber = 15; int32 N = 0; while (N < Written.Len() && (FChar::IsDigit(Written[N]) || FCString::Strchr(TEXT("+-.eE"), Written[N]))) ++N; if (N > 0 && GMC_ArgReads(AnyNumber, Written.Left(N))) { O.Off = N; Offer({ TEXT("d"), TEXT("s"), TEXT("t"), TEXT("") }, Written.Mid(O.Off), O.Items); } return true; }
	case Double: case Float: case Integer: case Long: case Greedy: case Quoted: case Word: return true; default: return false;
	}
}
FMCRichText TipFor(const FString& T) { static const TPair<const TCHAR*, const TCHAR*> At[] = { { TEXT("@p"), TEXT("nearestPlayer") }, { TEXT("@a"), TEXT("allPlayers") }, { TEXT("@r"), TEXT("randomPlayer") }, { TEXT("@s"), TEXT("self") }, { TEXT("@e"), TEXT("allEntities") }, { TEXT("@n"), TEXT("nearestEntity") } }; for (const auto& I : At) if (T == I.Key) return MCPlainText(MCLang(*(FString(TEXT("argument.entity.selector.")) + I.Value))); return T.EndsWith(TEXT("=")) ? MCPlainText(MCLang(*(TEXT("argument.entity.options.") + T.LeftChop(1) + TEXT(".description")))) : FMCRichText(); }
}

bool MCSugg_Local(const FString& Command, int32 Cursor, const FMCParseResult& Parse, FMCCommandHelp& Out)
{
	using namespace MCSuggest; const TArray<FMCCommandNode>& Tree = GMCCommandTree.Nodes; if (!Tree.IsValidIndex(GMCCommandTree.RootIndex)) return true; const int32 Slash = Command.StartsWith(TEXT("/")), At = Cursor - Slash; int32 Node = GMCCommandTree.RootIndex, From = 0; // the node before the word at the cursor
	for (const FMCParseNode& P : Parse.Nodes) { if (!Tree.IsValidIndex(P.NodeIndex)) break; From = P.Start; if (At <= P.End) break; constexpr uint8 Redirects = 8; const FMCCommandNode& N = Tree[P.NodeIndex]; Node = (N.Flags & Redirects) && Tree.IsValidIndex(N.Redirect) ? N.Redirect : P.NodeIndex; From = P.End + 1; } From = FMath::Clamp(From, 0, FMath::Max(At, 0));
	const FString Written = Command.Mid(Slash + From); struct FOne { FString Text; int32 Off; FMCRichText Tip; }; TArray<FOne> All; bool bAsk = false; constexpr int32 Literal = 1; for (const int32 Child : Tree[Node].Children) if (Tree.IsValidIndex(Child))
	{
		const FMCCommandNode& N = Tree[Child]; if (N.Type == Literal) { if (Begins(N.Name, Written)) All.Add({ N.Name, 0 }); continue; } FOut O; if (N.SuggestTypeId >= 0 || !Argument(N.ArgTypeId, Written, N.bPlayersOnly, O)) { bAsk = true; continue; } for (const FString& T : O.Items) All.Add({ T, O.Off, N.ArgTypeId == Entity ? TipFor(T) : FMCRichText() });
	}
	All.RemoveAll([&Written](const FOne& I) { return I.Text.Equals(Written.Mid(I.Off)); }); int32 Low = Written.Len(); for (const FOne& I : All) Low = FMath::Min(Low, I.Off); for (FOne& I : All) I.Text = Written.Mid(Low, I.Off - Low) + I.Text; All.StableSort([](const FOne& A, const FOne& B) { return MCText_CompareLoose(A.Text, B.Text) < 0; }); // all of them for the same part of the text
	TSet<FString, FLocKeySetFuncs> Had; for (FOne& I : All) { bool bTwice = false; Had.Add(I.Text, &bTwice); if (!bTwice) { Out.Items.Add(I.Text); Out.Tips.Add(MoveTemp(I.Tip)); } } Out.Start = Slash + From + Low; Out.Length = Command.Len() - Out.Start; return bAsk;
}
