#include "Gui/MCCommandParse.h"
#include "Gui/MCTooltip.h"
#include "Internationalization/Regex.h"

namespace
{
using FNode = FMCCommandNode; bool IsDigit(TCHAR C) { return C >= '0' && C <= '9'; } bool IsHex(TCHAR C) { return IsDigit(C) || (C >= 'a' && C <= 'f') || (C >= 'A' && C <= 'F'); } bool IsId(TCHAR C) { return IsDigit(C) || (C >= 'a' && C <= 'z') || C == '_' || C == ':' || C == '/' || C == '.' || C == '-'; } bool IsPlain(TCHAR C) { return IsDigit(C) || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || C == '_' || C == '-' || C == '.' || C == '+'; }
bool IsTag(TCHAR C) { return !FCString::Strchr(TEXT(" \"'[].{}"), C); } bool OneOf(const TCHAR* Words, const FString& W) { TArray<FString> All; FString(Words).ParseIntoArray(All, TEXT(" ")); return All.ContainsByPredicate([&W](const FString& A) { return A.Equals(W, ESearchCase::CaseSensitive); }); }

struct FScan // goes through the text; the first thing that is wrong stays
{
	const FString& S; int32 At = 0; FString Why; int32 WhyAt = -1; explicit FScan(const FString& Text) : S(Text) {}
	bool End() const { return At >= S.Len(); } bool Stops() const { return End() || S[At] == ' '; } bool Next(TCHAR C) const { return !End() && S[At] == C; } bool Take(TCHAR C) { const bool b = Next(C); At += b; return b; } bool Quoted() const { return Next('"') || Next('\''); }
	template <class F> FString While(F Good) { const int32 From = At; while (!End() && Good(S[At])) ++At; return S.Mid(From, At - From); } FString Word() { return While(IsPlain); } FString Rest() { return While([](TCHAR C) { return C != ' '; }); } void Blanks() { While([](TCHAR C) { return C == ' '; }); }
	bool No(const TCHAR* Key, std::initializer_list<FString> With = {}, int32 Back = -1) { if (Back >= 0) At = Back; if (WhyAt < 0) { Why = MCLang(Key, With); WhyAt = At; } return false; }

	bool Quote(FString* Out = nullptr) { const TCHAR Q = S[At++]; for (; !End(); ++At) { if (S[At] == Q) { ++At; return true; } if (S[At] == '\\' && ++At >= S.Len()) break; if (Out) Out->AppendChar(S[At]); } return No(TEXT("parsing.quote.expected.end")); }
	bool Text(FString& Out) { if (Quoted()) return Quote(&Out); Out = Word(); return true; }
	bool Inside(TCHAR Close) { const TCHAR Open = S[At++]; for (int32 Deep = 1; !End();) { if (Quoted()) { if (!Quote()) return false; continue; } const TCHAR C = S[At++]; if (C == Open) ++Deep; else if (C == Close && --Deep == 0) return true; } return No(TEXT("parsing.expected"), { FString::Chr(Close) }); } // up to the bracket that closes this one
	bool Id() { const int32 From = At; return !While(IsId).IsEmpty() || No(TEXT("argument.id.invalid"), {}, From); }
	bool Data(bool bGroup) { const int32 From = At; if (Next('{')) return Inside('}'); if (bGroup) return No(TEXT("argument.nbt.expected.compound")); if (Next('[')) return Inside(']'); if (Quoted()) return Quote(); return !While(IsTag).IsEmpty() || No(TEXT("argument.nbt.expected.value"), {}, From); }
	bool Whole(const TCHAR* Kind, int64& Out) { const int32 From = At; const bool bMinus = Take('-'); const FString D = While(IsDigit); if (D.IsEmpty()) return No(*FString::Printf(TEXT("parsing.%s.expected"), Kind), {}, From); Out = FCString::Atoi64(*D) * (bMinus ? -1 : 1); return true; }
	static bool IsNumber(const FString& T) { static const FRegexPattern P(TEXT("^[-+]?(\\d+\\.?\\d*|\\.\\d+)([eE][-+]?\\d+)?$")); return FRegexMatcher(P, T).FindNext(); }
	bool Real(const TCHAR* Kind, double& Out) { const int32 From = At; const FString T = While([](TCHAR C) { return IsDigit(C) || C == '-' || C == '+' || C == '.' || C == 'e' || C == 'E'; }); if (T.IsEmpty()) return No(*FString::Printf(TEXT("parsing.%s.expected"), Kind)); if (!IsNumber(T)) return No(*FString::Printf(TEXT("parsing.%s.invalid"), Kind), { T }, From); Out = FCString::Atod(*T); return true; }
};

// ---- numbers with limits
template <class T> FString Say(T V) { if constexpr (std::is_floating_point_v<T>) return FString::SanitizeFloat(V); else return LexToString(V); }
template <class T> bool Fits(FScan& R, const FNode& N, const TCHAR* Kind, T V, T Lo, T Hi) { auto Key = [Kind](const TCHAR* End, const TCHAR* Time) { return Kind ? FString::Printf(TEXT("argument.%s.%s"), Kind, End) : FString(Time); }; if (N.bHasMin && V < Lo) return R.No(*Key(TEXT("low"), TEXT("argument.time.tick_count_too_low")), { Say(Lo), Say(V) }); if (N.bHasMax && V > Hi) return R.No(*Key(TEXT("big"), TEXT("argument.time.tick_count_too_high")), { Say(Hi), Say(V) }); return true; }
template <int32 Which> bool Number(FScan& R, const FNode& N) { static const TCHAR* const Names[] = { TEXT("double"), TEXT("float"), TEXT("integer"), TEXT("long") }; if constexpr (Which < 2) { double V = 0; return R.Real(Names[Which], V) && Fits(R, N, Names[Which], V, N.DMin, N.DMax); } else { int64 V = 0; return R.Whole(Which == 2 ? TEXT("int") : TEXT("long"), V) && Fits(R, N, Names[Which], V, N.Min, N.Max); } }
bool Time(FScan& R, const FNode& N) { double V = 0; if (!R.Real(TEXT("float"), V)) return false; const FString Unit = R.Word(); const int32 Ticks = Unit == TEXT("d") ? 24000 : Unit == TEXT("s") ? 20 : Unit.IsEmpty() || Unit == TEXT("t") ? 1 : 0; return Ticks ? Fits(R, N, nullptr, (int64)FMath::FloorToDouble(V * Ticks + 0.5), N.Min, N.Max) : R.No(TEXT("argument.time.invalid_unit")); }
template <bool bWhole> bool Between(FScan& R, const FNode&) // 5, 1..5, ..5, 1..
{
	const int32 From = R.At; auto End = [&R] { const int32 B = R.At; while (!R.End() && (IsDigit(R.S[R.At]) || R.S[R.At] == '-' || (R.S[R.At] == '.' && !R.S.Mid(R.At).StartsWith(TEXT(".."))))) ++R.At; return R.S.Mid(B, R.At - B); }; const FString Lo = End(); FString Hi = Lo; if (R.S.Mid(R.At).StartsWith(TEXT(".."))) { R.At += 2; Hi = End(); } if (Lo.IsEmpty() && Hi.IsEmpty()) return R.No(TEXT("argument.range.empty"));
	for (const FString& T : { Lo, Hi }) if (!T.IsEmpty() && (!FScan::IsNumber(T) || (bWhole && T.Contains(TEXT("."))))) return R.No(bWhole ? TEXT("parsing.int.invalid") : TEXT("parsing.double.invalid"), { T }, From); return Lo.IsEmpty() || Hi.IsEmpty() || FCString::Atod(*Lo) <= FCString::Atod(*Hi) || R.No(TEXT("argument.range.swapped"), {}, From);
}

// ---- places: 10, ~, ~-5, or all with ^
template <int32 Count, bool bWhole, bool bLocal> bool Place(FScan& R, const FNode&)
{
	const int32 From = R.At; const TCHAR* const Short = Count == 3 ? TEXT("argument.pos3d.incomplete") : bLocal ? TEXT("argument.pos2d.incomplete") : TEXT("argument.rotation.incomplete"); if (R.End()) return R.No(Count == 3 ? (bWhole ? TEXT("argument.pos.missing.int") : TEXT("argument.pos.missing.double")) : Short); const bool bLook = bLocal && R.Next('^');
	for (int32 I = 0; I < Count; ++I)
	{
		if (I && !R.Take(' ')) return R.No(Short, {}, From); if (R.End()) return R.No(bWhole ? TEXT("argument.pos.missing.int") : TEXT("argument.pos.missing.double")); if (R.Next('^') != bLook) return R.No(TEXT("argument.pos.mixed")); const bool bFrom = R.Take('^') || R.Take('~'); if (bFrom && R.Stops()) continue;
		int64 N = 0; double V = 0; if (!(bWhole && !bFrom ? R.Whole(TEXT("int"), N) : R.Real(TEXT("double"), V))) return false;
	}
	return true;
}
bool Angle(FScan& R, const FNode&) { double V = 0; if (R.End()) return R.No(TEXT("argument.angle.incomplete")); const bool bFrom = R.Take('~'); return (bFrom && R.Stops()) || (R.Real(TEXT("float"), V) && (FMath::IsFinite(V) || R.No(TEXT("argument.angle.invalid")))); }

// ---- who
bool IsUuid(const FString& T) { static const FRegexPattern P(TEXT("^[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$")); return FRegexMatcher(P, T).FindNext(); }
bool Who(FScan& R, const FNode&) // a name, a UUID, or @a[distance=..5]
{
	const int32 From = R.At; FString Name; if (!R.Take('@')) return R.Text(Name) && ((!Name.IsEmpty() && Name.Len() <= 16) || IsUuid(Name) || R.No(TEXT("argument.entity.invalid"), {}, From)); if (R.End()) return R.No(TEXT("argument.entity.selector.missing"));
	const TCHAR Kind = R.S[R.At]; if (!FCString::Strchr(TEXT("aenprs"), Kind)) return R.No(TEXT("argument.entity.selector.unknown"), { FString::Printf(TEXT("@%c"), Kind) }, From); ++R.At; if (!R.Take('[')) return true;
	for (;;)
	{
		R.Blanks(); if (R.Take(']')) return true; if (R.End()) break; const int32 KeyAt = R.At; FString Key; if (!R.Text(Key)) return false; R.Blanks(); if (!R.Take('=')) return R.No(TEXT("argument.entity.options.valueless"), { Key }, KeyAt); R.Blanks();
		while (!R.End() && !R.Next(',') && !R.Next(']')) if (R.Quoted()) { if (!R.Quote()) return false; } else if (R.Next('{') || R.Next('[')) { if (!R.Inside(R.Next('{') ? '}' : ']')) break; } else ++R.At; if (!R.Take(',') && !R.Next(']')) break;
	}
	return R.No(TEXT("argument.entity.options.unterminated"));
}
bool Holder(FScan& R, const FNode& N) { if (R.Next('@')) return Who(R, N); R.Rest(); return true; } bool Uuid(FScan& R, const FNode&) { const int32 From = R.At; return IsUuid(R.While([](TCHAR C) { return IsHex(C) || C == '-'; })) || R.No(TEXT("argument.uuid.invalid"), {}, From); }

// ---- everything else
const TCHAR* const TeamColors = TEXT("black dark_blue dark_green dark_aqua dark_red dark_purple gold gray dark_gray blue green aqua red light_purple yellow white");
bool IsSlot(const FString& W) { static const FRegexPattern P(TEXT("^(contents|weapon(\\.(mainhand|offhand|\\*))?|armor\\.(head|chest|legs|feet|body|\\*)|saddle|horse\\.chest|player\\.cursor|(container|hotbar|inventory|enderchest|mob\\.inventory|horse|player\\.crafting)\\.(\\*|\\d+))$")); if (!FRegexMatcher(P, W).FindNext()) return false; int32 Dot = 0; if (!W.FindLastChar('.', Dot) || !W.Mid(Dot + 1).IsNumeric()) return true; static const TMap<FString, int32> Room = { { TEXT("container"), 54 }, { TEXT("hotbar"), 9 }, { TEXT("inventory"), 18 }, { TEXT("enderchest"), 27 }, { TEXT("mob.inventory"), 8 }, { TEXT("horse"), 15 }, { TEXT("player.crafting"), 4 } }; return FCString::Atoi(*W.Mid(Dot + 1)) < Room.FindRef(W.Left(Dot)); }
template <bool bMany> bool Slot(FScan& R, const FNode&) { const FString W = R.Rest(); return !IsSlot(W) ? R.No(TEXT("slot.unknown"), { W }) : bMany || !W.EndsWith(TEXT("*")) || R.No(TEXT("slot.only_single_allowed"), { W }); } bool SlotOrId(FScan& R, const FNode&) { const int32 From = R.At; if (IsSlot(R.Rest())) return true; R.At = From; return R.Id(); }
bool Bool(FScan& R, const FNode&) { const FString W = R.Word(); return OneOf(TEXT("true false"), W) || (W.IsEmpty() ? R.No(TEXT("parsing.bool.expected")) : R.No(TEXT("parsing.bool.invalid"), { W })); } bool Hex(FScan& R, const FNode&) { const FString W = R.Word(); bool b = W.Len() == 3 || W.Len() == 6; for (const TCHAR C : W) b &= IsHex(C); return b || R.No(TEXT("argument.hexcolor.invalid"), { W }); }
bool Message(FScan& R, const FNode&) { const int32 Long = R.S.Len() - R.At; if (Long > 256) return R.No(TEXT("argument.message.too_long"), { FString::FromInt(Long), TEXT("256") }); R.At = R.S.Len(); return true; } bool Everything(FScan& R, const FNode&) { R.At = FMath::Max(R.At, R.S.Len()); return true; }
bool Rule(FScan& R, const FNode&) { return !R.Rest().IsEmpty() || R.No(TEXT("argument.criteria.invalid")); } bool Operation(FScan& R, const FNode&) { return OneOf(TEXT("= += -= *= /= %= < > ><"), R.Rest()) || R.No(TEXT("arguments.operation.invalid")); } bool IdLike(FScan& R, const FNode&) { const int32 From = R.At; return !R.While([](TCHAR C) { return IsId(C) || C == '*' || C == '?'; }).IsEmpty() || R.No(TEXT("argument.id.invalid"), {}, From); }
bool Axes(FScan& R, const FNode&) { for (FString Had; !R.Stops(); ++R.At) { const TCHAR C = R.S[R.At]; if (C < 'x' || C > 'z' || Had.Contains(FString::Chr(C))) return R.No(TEXT("arguments.swizzle.invalid")); Had += C; } return true; } bool Fitting(FScan& R, const FNode& N) { FRegexMatcher M(FRegexPattern(FString::Printf(TEXT("^(?:%s)"), *N.Pattern)), R.S.Mid(R.At)); if (!M.FindNext()) return R.No(TEXT("argument.pattern.not_matched")); R.At += M.GetMatchEnding(); return true; }
bool DisplaySlot(FScan& R, const FNode&) { const FString W = R.Word(); FString Team = W; return OneOf(TEXT("list sidebar below_name"), W) || (Team.RemoveFromStart(TEXT("sidebar.team.")) && OneOf(TeamColors, Team)) || R.No(TEXT("argument.scoreboardDisplaySlot.invalid"), { W }); }
bool Path(FScan& R, const FNode&) // Items[0].tag."a b"{Count:1b}
{
	for (const int32 From = R.At; !R.Stops();)
	{
		if (R.Take('[')) { int64 N = 0; if (R.Next('{') ? !R.Inside('}') : !R.Next(']') && !R.Whole(TEXT("int"), N)) return false; if (!R.Take(']')) return R.No(TEXT("parsing.expected"), { TEXT("]") }); }
		else
		{
			FString Name; const bool bGroup = R.Next('{'); if (!bGroup && R.Quoted()) { if (!R.Quote(&Name)) return false; } else if (!bGroup) Name = R.While(IsTag); if (bGroup ? R.At != From : Name.IsEmpty()) return R.No(TEXT("arguments.nbtpath.node.invalid")); if (R.Next('{') && !R.Inside('}')) return false; // a group only at the start
		}
		if (!R.Stops() && !R.Next('[') && !R.Next('{') && !R.Take('.')) return R.No(TEXT("parsing.expected"), { TEXT(".") });
	}
	return true;
}

// ---- the kinds of values, by their number on the wire. A shape: # maybe a hash, i an id, [ maybe brackets, { maybe data, D a group of data, d any data, w a word, s a text. Or a list of words with the message for others, or a function
struct FKind { const TCHAR *Shape = nullptr, *Words = nullptr, *Else = nullptr; bool (*Read)(FScan&, const FNode&) = nullptr; bool bBack = false; }; // Back: the message points to the start of the word
FKind Like(const TCHAR* Shape) { FKind K; K.Shape = Shape; return K; } FKind By(bool (*Read)(FScan&, const FNode&)) { FKind K; K.Read = Read; return K; } FKind Among(const TCHAR* Words, const TCHAR* Else, bool bBack = false) { FKind K; K.Words = Words; K.Else = Else; K.bBack = bBack; return K; }
const TArray<FKind>& Kinds()
{
	const TCHAR* const Id = TEXT("i"), *const Thing = TEXT("i[{"), *const Data = TEXT("d"), *const Any = TEXT("argument.enum.invalid"); static const TArray<FKind> K = {
		By(Angle), By(Place<3, false, true>), Like(Thing), Like(Thing), By(Bool), By(Place<2, true, true>), Like(Data), Like(Id), Like(Id), Like(Id), Like(Id), By(Number<0>), By(Who), Among(TEXT("feet eyes"), TEXT("argument.anchor.invalid"), true), Like(Id), By(Number<1>), By(Between<false>), Like(Id), By(Holder), Among(TEXT("creative survival adventure spectator"), TEXT("argument.gamemode.invalid")),
		By(Everything), Among(TEXT("world_surface ocean_floor motion_blocking motion_blocking_no_leaves"), Any), By(Hex), By(Between<true>), By(Number<2>), Like(Thing), By(Slot<false>), By(Slot<true>), Like(TEXT("i[")), By(Number<3>), Like(Id), Like(TEXT("i{")), Like(Id), By(Message), Like(TEXT("D")), By(Path), Like(Data), Like(TEXT("w")), By(Rule), By(Operation),
		Like(TEXT("i{")), By(Fitting), Like(TEXT("s")), Like(Id), Like(Id), Like(TEXT("#i")), By(IdLike), By(Place<2, false, false>), By(Holder), By(DisplaySlot), By(SlotOrId), Like(Data), Among(TEXT("none whack stab"), TEXT("argument.swing_animation.invalid")), By(Axes), Like(TEXT("w")), Among(TeamColors, TEXT("argument.color.invalid")), Among(TEXT("none left_right front_back"), Any),
		Among(TEXT("none clockwise_90 180 counterclockwise_90"), Any), By(Time), By(Uuid), By(Place<2, false, true>), By(Place<3, false, true>), Like(TEXT("w")) }; return K;
}
bool Value(FScan& R, const FNode& N)
{
	if (!Kinds().IsValidIndex(N.ArgTypeId)) { R.Rest(); return true; } const FKind& K = Kinds()[N.ArgTypeId]; if (K.Read) return K.Read(R, N); const int32 Begin = R.At; if (K.Words) { const FString W = R.Word(); return OneOf(K.Words, W) || R.No(K.Else, { W }, K.bBack ? Begin : -1); } FString Text;
	for (const TCHAR* P = K.Shape; *P; ++P) switch (*P) { case '#': R.Take('#'); break; case 'i': if (!R.Id()) return false; break; case '[': if (R.Next('[') && !R.Inside(']')) return false; break; case '{': if (R.Next('{') && !R.Inside('}')) return false; break; case 'D': case 'd': if (!R.Data(*P == 'D')) return false; break; case 'w': R.Word(); break; default: if (!R.Text(Text)) return false; } return true;
}

// ---- what could follow
FString NameOf(const FNode& N) { return N.Type == FNode::Value ? TEXT("<") + N.Name + TEXT(">") : N.Name; } FString Maybe(const FString& T, bool b) { return b ? TEXT("[") + T + TEXT("]") : T; }
FString Usage(const FMCCommandTree& T, const FNode& N, bool bMaybe, bool bShort) // goes on as long as there is only one way
{
	const FString Self = Maybe(NameOf(N), bMaybe); if (bShort) return Self; if (N.Flags & FNode::GoesOn && T.Nodes.IsValidIndex(N.Redirect)) return Self + TEXT(" ") + (N.Redirect == T.RootIndex ? FString(TEXT("...")) : TEXT("-> ") + NameOf(T.Nodes[N.Redirect]));
	const bool bRuns = N.Flags & FNode::Runs; TArray<const FNode*> Next; for (const int32 I : N.Children) if (T.Nodes.IsValidIndex(I)) Next.Add(&T.Nodes[I]); if (!Next.Num()) return Self; if (Next.Num() == 1) return Self + TEXT(" ") + Usage(T, *Next[0], bRuns, bRuns);
	TArray<FString> Names; bool bSame = true; for (const FNode* C : Next) { Names.Add(NameOf(*C)); bSame &= Names.Last() == Names[0]; } if (bSame) return Self + TEXT(" ") + Maybe(Maybe(Names[0], bRuns), bRuns); const FString List = FString::Join(Names, TEXT("|")); return Self + TEXT(" ") + (bRuns ? Maybe(List, true) : TEXT("(") + List + TEXT(")"));
}
FString Pointed(const FString& Why, const FString& Text, int32 At) { const int32 To = FMath::Clamp(At, 0, Text.Len()), From = FMath::Max(0, To - 10); return MCLang(TEXT("command.context.parse_error"), { Why, FString::FromInt(At), (From ? TEXT("...") : TEXT("")) + Text.Mid(From, To - From) + MCLang(TEXT("command.context.here")) }); } // with the last ten letters before it
}

bool GMC_IsPlain(TCHAR C) { return IsPlain(C); } FString GMC_Pointed(const FString& Why, const FString& Text, int32 At) { return Pointed(Why, Text, At); }
bool GMC_ArgReads(int32 Kind, const FString& Text) { FNode N; N.Type = FNode::Value; N.ArgTypeId = Kind; FScan R(Text); return Value(R, N) && R.WhyAt < 0; }

void GMC_ParseCommand(const FMCCommandTree& Tree, const FString& Command, FMCParseResult& Out, bool bSlash)
{
	Out = FMCParseResult(); const TArray<FNode>& All = Tree.Nodes; int32 Here = Tree.RootIndex, At = 0; auto On = [&All](int32 I) { for (int32 Hops = 0; Hops < 8 && All.IsValidIndex(I) && All[I].Flags & FNode::GoesOn && All.IsValidIndex(All[I].Redirect); ++Hops) I = All[I].Redirect; return I; }; // some words only lead to another place in the tree
	for (Here = On(Here); All.IsValidIndex(Here); )
	{
		const FNode& N = All[Here]; int32 Best = -1, To = At, WrongAt = -1; FString Wrong; FScan First(Command); First.At = At; const FString Word = First.Rest(); for (const int32 I : N.Children) if (All.IsValidIndex(I) && All[I].Type == FNode::Word && All[I].Name.Equals(Word, ESearchCase::CaseSensitive)) { Best = I; To = First.At; break; }
		if (Best < 0) for (const int32 I : N.Children) if (All.IsValidIndex(I) && All[I].Type != FNode::Word) // no word fits: the value that reads farthest
		{
			FScan R(Command); R.At = At; if (Value(R, All[I]) && R.WhyAt < 0 && !R.Stops()) R.No(TEXT("command.expected.separator")); if (R.WhyAt < 0 && R.Stops()) { if (Best < 0 || R.At > To) { Best = I; To = R.At; } } else if (R.WhyAt > WrongAt) { WrongAt = R.WhyAt; Wrong = R.Why; }
		}
		if (Best < 0) { Out.StopPos = At; Out.StopNode = Here; Out.ErrorPos = WrongAt >= 0 ? WrongAt : At; Out.bHasError = WrongAt >= 0; if (Out.bHasError) Out.Error = Pointed(Wrong, bSlash ? TEXT("/") + Command : Command, WrongAt + bSlash); break; }
		FMCParseNode& P = Out.Nodes.AddDefaulted_GetRef(); P.Start = At; P.End = To; P.Kind = (uint8)All[Best].Type; P.Text = Command.Mid(At, To - At); P.NodeIndex = Best; P.ArgTypeId = All[Best].ArgTypeId; if (To >= Command.Len()) { Out.StopPos = To; Out.StopNode = Here; break; }
		const int32 Next = On(Best); if (!All[Next].Children.Num() || (Next == Best && Command.Len() - To < 2)) { Out.StopPos = Out.ErrorPos = To; Out.StopNode = Next; break; } At = To + 1; Here = Next;
	}
	if (All.IsValidIndex(Out.StopNode)) for (const int32 I : All[Out.StopNode].Children) if (All.IsValidIndex(I) && All[I].Type != FNode::Word) Out.Usage.Add(Usage(Tree, All[I], All[Out.StopNode].Flags & FNode::Runs, false));
}
