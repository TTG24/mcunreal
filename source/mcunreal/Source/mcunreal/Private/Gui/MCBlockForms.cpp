#include "Gui/MCBlockForms.h"
#include "Gui/MCCommandHelp.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "World/MCBlockRegistry.h"

static const FMCBlockState* MCForm_BlockAt(UMCConnection* C, const FIntVector& B) { return C ? GMCBlockRegistry.GetState(C->GetBlockStateAt(B.X, B.Y, B.Z)) : nullptr; }

// ---- what they have in common
FString FMCBlockForm::Say(const TCHAR* Key) { return MCLang(Key); }
void FMCBlockForm::Label(FMCGuiList& L, const TCHAR* Key, int32 X, int32 Y) { constexpr int32 Grey = 0xFFA0A0A0; L.String(MCPlainText(MCLang(Key)), X, Y, Grey); }
void FMCBlockForm::Leave(TArray<FMCFormPart>& Out, bool bCan, int32 Y) const { FMCFormPart A{ Done, -154, Y, 150, Say(TEXT("gui.done")) }; A.bActive = bCan; Out.Add(A); Out.Add({ Cancel, 4, Y, 150, Say(TEXT("gui.cancel")) }); }
TArray<FMCFormPart>& FMCBlockForm::Lay()
{
	Now.Reset(); Parts(Now); for (FMCFormPart& P : Now)
	{
		P.X += GuiW / 2; if (FMCEditBox* B = P.Box) { B->X = P.X; B->Y = P.Y; B->W = P.W; B->H = 20; B->bFocused = P.Id == Focus; if (!B->Width) B->Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; }
		if (FMCSlider* S = P.Slider) { S->X = P.X; S->Y = P.Y; S->W = P.W; S->H = 20; S->Text = MCPlainText(P.Text); S->bKeyboard = KeyFocus.bOn; if (S->bFocused != (P.Id == Focus)) S->SetFocused(P.Id == Focus, GMCArrowNavFrame != GFrameCounter); }
	} return Now;
}
void FMCBlockForm::Draw(FMCGuiList& L, int32 Wide, int32 High, double Mx, double My, double NowMs)
{
	GuiW = Wide; GuiH = High; KeyFocus.Mouse(Mx, My); L.InGameBackground(GuiW, GuiH); for (const FMCFormPart& P : Lay()) if (P.Box) P.Box->Draw(L, NowMs); else if (P.Slider) P.Slider->Draw(L, (int32)Mx, (int32)My, NowMs); else { FMCButton B; B.X = P.X; B.Y = P.Y; B.W = P.W; B.Text = MCPlainText(P.Text); B.bActive = P.bActive; B.bKeyboard = KeyFocus.bOn; B.bFocused = B.bKeyboard && P.Id == Focus; B.Draw(L, (int32)Mx, (int32)My, NowMs); } Words(L, GuiW / 2, (int32)Mx, (int32)My);
}
bool FMCBlockForm::Click(double Mx, double My, bool bShift)
{
	Lay(); if (FirstClick(Mx, My)) return true; for (const FMCFormPart& P : Lay()) if (P.bActive && Mx >= P.X && Mx < P.X + P.W && My >= P.Y && My < P.Y + 20) { Focus = P.Id; if (P.Box) { P.Box->bFocused = true; P.Box->Click(Mx, bShift); } else if (P.Slider) { P.Slider->Click(Mx); Slid(); } else { MCUi_Mark(); Do(P.Id, bShift ? -1 : 1); } return true; } return false;
}
void FMCBlockForm::Wheel(double Mx, double My, double Delta, bool bTurns) { if (Roll(Mx, My, Delta) || !bTurns) return; for (const FMCFormPart& P : Lay()) if (P.bTurns && Mx >= P.X && Mx < P.X + P.W && My >= P.Y && My < P.Y + 20) { Do(P.Id, Delta > 0 ? -1 : 1); return; } }
void FMCBlockForm::Drag(double Mx) { for (const FMCFormPart& P : Lay()) if (P.Slider && P.Slider->bDragging) { P.Slider->Drag(Mx); Slid(); } }
void FMCBlockForm::Release() { for (const FMCFormPart& P : Lay()) if (P.Slider) MCUi_SliderRelease(*P.Slider); }
bool FMCBlockForm::Key(const FKey& K, bool bShift, bool bCtrl, double Mx, double My)
{
	Lay(); if (FirstKey(K, bShift)) return true; const FMCFormPart* P = Part(Focus); FMCEditBox* B = P ? P->Box : nullptr; const bool bEnter = K == EKeys::Enter, bSpace = K == EKeys::SpaceBar; const int32 Way = K == EKeys::Up ? 0 : K == EKeys::Down ? 1 : K == EKeys::Left ? 2 : K == EKeys::Right ? 3 : -1;
	if (P && P->Slider && P->Slider->KeyPress(bEnter || bSpace, Way == 2, Way == 3)) { Slid(); return true; } if (B && B->TakeSelection(bEnter || bSpace)) return true;
	if (K == EKeys::Tab || (Way >= 0 && (Way < 2 || !B || B->NavMode()))) { FMCFocusNav N; N.ScreenW = GuiW; N.ScreenH = GuiH; for (const FMCFormPart& I : Now) { if (I.Id == Focus) N.Focused = N.Items.Num(); N.Items.Add({ I.X, I.Y, I.W, 20, I.bActive, I.Id }); } if (Way < 0) N.Tab(!bShift); else N.Arrow(Way); if (N.Has()) { const FMCFocusItem& To = N.Items[N.Focused]; Focus = To.Payload; KeyFocus.Key(Mx, My); } return true; }
	if (bEnter || (bSpace && !B)) { if (P && !B) { if (P->bActive && !P->Slider) { MCUi_Mark(); Do(Focus, bShift ? -1 : 1); } } else Enter(); return true; } if (!B || !B->Press(K, bShift, bCtrl)) return false; Edited(); return true;
}
bool FMCBlockForm::Char(TCHAR C) { Lay(); const FMCFormPart* P = Part(Focus); if (!P || !P->Box) return false; P->Box->Char(C); Edited(); return true; }

namespace
{
constexpr int32 PlaceLen = 15, MostSize = 48; const TCHAR* const Turns[] = { TEXT("0"), TEXT("90"), TEXT("180"), TEXT("270") }; const TCHAR* const TurnNames[] = { TEXT("NONE"), TEXT("CLOCKWISE_90"), TEXT("CLOCKWISE_180"), TEXT("COUNTERCLOCKWISE_90") };
int32 Whole(const FMCEditBox& B, int32 Else = 0) { int32 V; return LexTryParseString(V, *B.Value) ? V : Else; } int32 Cycle(int32 V, int32 By, int32 N) { return ((V + By) % N + N) % N; }
void Fill(FMCEditBox& B, const FString& Value, int32 Most = PlaceLen) { B.Value = Value; B.MaxLength = Most; }
FString Text(const FNbtTag& T, const TCHAR* Key, const TCHAR* Else = TEXT("")) { const FNbtTag* V = T.Find(Key); return V && V->Type == ENbtType::String ? V->Str : FString(Else); } bool Yes(const FNbtTag& T, const TCHAR* Key, bool bElse) { const FNbtTag* V = T.Find(Key); return V ? V->B != 0 : bElse; }
template<int32 N> int32 Which(const FString& S, const TCHAR* const (&Of)[N], int32 Else = 0) { for (int32 I = 0; I < N; ++I) if (S == Of[I]) return I; return Else; }

// Names of things: "space:path", or only the path.
bool InName(TCHAR C, bool bPath) { return (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_' || C == '-' || C == '.' || (bPath && C == '/'); }
bool IsName(const FString& S) { FString Space, Path = S; S.Split(TEXT(":"), &Space, &Path); for (const TCHAR C : Path) if (!InName(C, true)) return false; for (const TCHAR C : Space) if (!InName(C, false)) return false; return Space != TEXT(".."); }
FString Name(const FString& S) { FString Space, Path = S; S.Split(TEXT(":"), &Space, &Path); return (Space.IsEmpty() ? TEXT("minecraft") : Space) + TEXT(":") + Path; }

struct FStructure final : FMCBlockForm
{
	enum { Go = First, Kind, Detect, Beings, Strict, Flip, Air, Frame, Turn, Title = Turn + 4, Where, Size = Where + 3, Whole_ = Size + 3, Seed, Data }; enum { Saving, Loading, Corner, Marked }; enum { Update, SaveIt, LoadIt, Measure };
	FMCEditBox TitleBox, WhereBox[3], SizeBox[3], WholeBox, SeedBox, DataBox; int32 Mode, Mirror, Turned; bool bBeings, bStrict, bAir, bFrame;
	FStructure(const FNbtTag& T, const FIntVector& Pos)
	{
		static const TCHAR* const Modes[] = { TEXT("SAVE"), TEXT("LOAD"), TEXT("CORNER"), TEXT("DATA") }; static const TCHAR* const Mirrors[] = { TEXT("NONE"), TEXT("LEFT_RIGHT"), TEXT("FRONT_BACK") }; static const TCHAR* const Axis[] = { TEXT("X"), TEXT("Y"), TEXT("Z") }; At = Pos; Mode = Which(Text(T, TEXT("mode")), Modes, Marked); Mirror = Which(Text(T, TEXT("mirror")), Mirrors); Turned = Which(Text(T, TEXT("rotation")), TurnNames);
		bBeings = !Yes(T, TEXT("ignoreEntities"), true); bStrict = Yes(T, TEXT("strict"), false); bAir = Yes(T, TEXT("showair"), false); bFrame = Yes(T, TEXT("showboundingbox"), true); Fill(TitleBox, Text(T, TEXT("name")), 128); Fill(DataBox, Text(T, TEXT("metadata")), 128); for (int32 I = 0; I < 3; ++I) { Fill(WhereBox[I], LexToString(FMath::Clamp(T.GetInt(*(FString(TEXT("pos")) + Axis[I]), I == 1), -MostSize, MostSize))); Fill(SizeBox[I], LexToString(FMath::Clamp(T.GetInt(*(FString(TEXT("size")) + Axis[I]), 0), 0, MostSize))); }
		const FNbtTag* Part = T.Find(TEXT("integrity")); FString Shown = FString::Printf(TEXT("%.3f"), Part ? Part->F : 1.0f); while (Shown.EndsWith(TEXT("0")) && !Shown.EndsWith(TEXT(".0"))) Shown.LeftChopInline(1); Fill(WholeBox, Shown); const FNbtTag* S = T.Find(TEXT("seed")); Fill(SeedBox, LexToString(S ? S->L : (int64)0), 31); Focus = Mode == Marked ? None : Title;
	}
	void Parts(TArray<FMCFormPart>& O) override
	{
		const bool bSave = Mode == Saving, bLoad = Mode == Loading; static const TCHAR* const Names[] = { TEXT("save"), TEXT("load"), TEXT("corner"), TEXT("data") }; static const TCHAR* const Flips[] = { TEXT("mirror.none"), TEXT("mirror.left_right"), TEXT("mirror.front_back") }; auto Button = [&O](int32 Id, int32 X, int32 Y, int32 Wide, const FString& Said, bool bTurns = false) -> FMCFormPart& { FMCFormPart& P = O.Add_GetRef({ Id, X, Y, Wide, Said }); P.bTurns = bTurns; return P; }; auto Box = [&O](int32 Id, int32 X, int32 Y, int32 Wide, FMCEditBox& B) { O.Add_GetRef({ Id, X, Y, Wide }).Box = &B; };
		Leave(O); if (bSave || bLoad) Button(Go, 104, 185, 50, Say(bSave ? TEXT("structure_block.button.save") : TEXT("structure_block.button.load"))); Button(Kind, -154, 185, 50, Say(*(FString(TEXT("structure_block.mode.")) + Names[Mode])), true); if (bSave) Button(Detect, 104, 120, 50, Say(TEXT("structure_block.button.detect_size"))); if (bSave || bLoad) Button(Beings, 104, 160, 50, OnOff(bBeings), true);
		if (bLoad) { Button(Strict, 104, 120, 50, OnOff(bStrict), true); Button(Flip, -20, 185, 40, Say(Flips[Mirror]), true); Button(Frame, 104, 80, 50, OnOff(bFrame), true); static constexpr int32 TurnX[] = { -102, -61, 21, 62 }; for (int32 I = 0; I < 4; ++I) Button(Turn + I, TurnX[I], 185, 40, Turns[I]).bActive = Turned != I; } if (bSave) Button(Air, 104, 80, 50, OnOff(bAir), true);
		if (Mode != Marked) Box(Title, -152, 40, 300, TitleBox); else Box(Data, -152, 120, 240, DataBox); if (bSave || bLoad) for (int32 I = 0; I < 3; ++I) Box(Where + I, -152 + 80 * I, 80, 80, WhereBox[I]); if (bSave) for (int32 I = 0; I < 3; ++I) Box(Size + I, -152 + 80 * I, 120, 80, SizeBox[I]); if (bLoad) { Box(Whole_, -152, 120, 80, WholeBox); Box(Seed, -72, 120, 80, SeedBox); }
	}
	void Words(FMCGuiList& L, int32 Mid, int32, int32) override
	{
		static const TCHAR* const Info[] = { TEXT("structure_block.mode_info.save"), TEXT("structure_block.mode_info.load"), TEXT("structure_block.mode_info.corner"), TEXT("structure_block.mode_info.data") }; const int32 X = Mid - 153; auto Right = [&](const TCHAR* Key, int32 Y) { Label(L, Key, Mid + 154 - L.WidthOf(MCPlainText(MCLang(Key))), Y); }; L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.structure_block"))), Mid, 10, -1); Label(L, Info[Mode], X, 174);
		if (Mode == Marked) Label(L, TEXT("structure_block.custom_data"), X, 110); else Label(L, TEXT("structure_block.structure_name"), X, 30); if (Mode > Loading) return; const bool bSave = Mode == Saving; Label(L, TEXT("structure_block.position"), X, 70); Right(TEXT("structure_block.include_entities"), 150); Label(L, bSave ? TEXT("structure_block.size") : TEXT("structure_block.integrity"), X, 110); Right(bSave ? TEXT("structure_block.detect_size") : TEXT("structure_block.strict"), 110); Right(bSave ? TEXT("structure_block.show_air") : TEXT("structure_block.show_boundingbox"), 70);
	}
	void Edited() override // only what a name can have
	{
		FString Kept; for (const TCHAR C : TitleBox.Value) { int32 Colon; const bool bColon = Kept.FindChar(':', Colon); if (C == ':' ? !bColon && !Kept.Contains(TEXT("/")) : C == '/' ? !bColon || Kept.Len() > Colon : InName(C, true)) Kept.AppendChar(C); } if (Kept.Len() == TitleBox.Value.Len()) return; TitleBox.Value = Kept; TitleBox.Cursor = TitleBox.Highlight = FMath::Min(TitleBox.Cursor, Kept.Len());
	}
	void Enter() override { Do(Done, 1); }
	void Do(int32 Id, int32 By) override
	{
		if (Id >= Turn && Id < Turn + 4) { Turned = Id - Turn; return; } switch (Id)
		{
		case Kind: { const int32 N = FMCBoxInput::Alt() ? 4 : 3; Mode = Mode >= N ? (By > 0 ? 0 : N - 1) : Cycle(Mode, By, N); return; } case Beings: bBeings = !bBeings; return; case Strict: bStrict = !bStrict; return; case Air: bAir = !bAir; return; case Frame: bFrame = !bFrame; return; case Flip: Mirror = Cycle(Mirror, By, 3); return; case Cancel: bDone = true; return; default: break;
		}
		FMCWriter W; W.WriteBlock(At); W.WriteVarInt(Id == Go ? (Mode == Saving ? SaveIt : LoadIt) : Id == Detect ? Measure : Update); W.WriteVarInt(Mode); W.WriteUtf(TitleBox.Value); for (const FMCEditBox& B : WhereBox) W.WriteByte((int8)FMath::Clamp(Whole(B), -MostSize, MostSize)); for (const FMCEditBox& B : SizeBox) W.WriteByte((int8)FMath::Clamp(Whole(B), 0, MostSize));
		float Part; if (!LexTryParseString(Part, *WholeBox.Value)) Part = 1; int64 From; if (!LexTryParseString(From, *SeedBox.Value)) From = 0; W.WriteVarInt(Mirror); W.WriteVarInt(Turned); W.WriteUtf(DataBox.Value); W.WriteFloat(Part); W.WriteVarLong(From); W.WriteByte((int8)((bBeings ? 0 : 1) | bAir << 1 | bFrame << 2 | bStrict << 3)); constexpr int32 SetStructure = 0x3C; Send(SetStructure, W); bDone = true;
	}
};

struct FJigsaw final : FMCBlockForm
{
	enum { Pool = First, Title, Target, Becomes, Select, Place, Joint, Levels, Keep, Make }; static constexpr int32 MostLevels = 20; FMCEditBox Box[6]; FMCSlider Deep; bool bUpright, bAligned, bKeep = true; // the boxes in that order
	FJigsaw(const FNbtTag& T, const FIntVector& Pos, bool bUp) : bUpright(bUp) { At = Pos; static const TCHAR* const Keys[] = { TEXT("pool"), TEXT("name"), TEXT("target"), TEXT("final_state") }; for (int32 I = 0; I < 4; ++I) Fill(Box[I], Text(T, Keys[I], I == 3 ? TEXT("minecraft:air") : TEXT("minecraft:empty")), I == 3 ? 256 : 128); Fill(Box[4], LexToString(T.GetInt(TEXT("selection_priority"), 0)), 3); Fill(Box[5], LexToString(T.GetInt(TEXT("placement_priority"), 0)), 3); bAligned = Text(T, TEXT("joint"), bUp ? TEXT("rollable") : TEXT("aligned")) == TEXT("aligned"); Focus = Pool; }
	bool Fine() const { return IsName(Box[0].Value) && IsName(Box[1].Value) && IsName(Box[2].Value); } int32 Depth() const { return FMath::FloorToInt32(Deep.Value * MostLevels); }
	void Parts(TArray<FMCFormPart>& O) override
	{
		for (int32 I = 0; I < 6; ++I) O.Add_GetRef({ Pool + I, I == 5 ? -50 : -153, I < 4 ? 20 + 35 * I : 160, I < 4 ? 300 : 98 }).Box = &Box[I]; if (bUpright) O.Add_GetRef({ Joint, 54, 160, 100, Say(bAligned ? TEXT("jigsaw_block.joint.aligned") : TEXT("jigsaw_block.joint.rollable")) }).bTurns = true; O.Add_GetRef({ Levels, -154, 185, 100, Say(TEXT("jigsaw_block.levels")).Replace(TEXT("%s"), *LexToString(Depth())) }).Slider = &Deep;
		FString Kept = Say(TEXT("options.generic_value")); int32 Mark = Kept.Find(TEXT("%s")); if (Mark >= 0) Kept = Kept.Left(Mark) + Say(TEXT("jigsaw_block.keep_jigsaws")) + Kept.Mid(Mark + 2).Replace(TEXT("%s"), *OnOff(bKeep)); O.Add_GetRef({ Keep, -50, 185, 100, Kept }).bTurns = true; O.Add_GetRef({ Make, 54, 185, 100, Say(TEXT("jigsaw_block.generate")) }).bActive = Fine(); Leave(O, Fine());
	}
	void Words(FMCGuiList& L, int32 Mid, int32 Mx, int32 My) override
	{
		static const TCHAR* const Keys[] = { TEXT("jigsaw_block.pool"), TEXT("jigsaw_block.name"), TEXT("jigsaw_block.target"), TEXT("jigsaw_block.final_state"), TEXT("jigsaw_block.selection_priority"), TEXT("jigsaw_block.placement_priority") }; for (int32 I = 0; I < 6; ++I) Label(L, Keys[I], Mid + (I == 5 ? -50 : -153), I < 4 ? 10 + 35 * I : 150); if (bUpright) Label(L, TEXT("jigsaw_block.joint_label"), Mid + 53, 150);
		for (int32 I = 4; I < 6; ++I) if (Mx >= Box[I].X && Mx < Box[I].X + 98 && My >= 160 && My < 180) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, { MCPlainText(MCLang(*(FString(Keys[I]) + TEXT(".tooltip")))) });
	}
	void Enter() override { if (Fine()) Do(Done, 1); }
	void Do(int32 Id, int32) override
	{
		if (Id == Joint) { bAligned = !bAligned; return; } if (Id == Keep) { bKeep = !bKeep; return; } bDone = true; if (Id == Cancel) return; constexpr int32 SetJigsaw = 0x3B, Generate = 0x1B; FMCWriter Set; Set.WriteBlock(At); for (const int32 I : { 1, 2, 0 }) Set.WriteUtf(Name(Box[I].Value)); Set.WriteUtf(Box[3].Value); Set.WriteUtf(bAligned ? TEXT("aligned") : TEXT("rollable")); Set.WriteVarInt(Whole(Box[4])); Set.WriteVarInt(Whole(Box[5])); Send(SetJigsaw, Set);
		if (Id == Make) { FMCWriter Go; Go.WriteBlock(At); Go.WriteVarInt(Depth()); Go.WriteBool(bKeep); Send(Generate, Go); }
	}
};

const TCHAR* const TestModes[] = { TEXT("start"), TEXT("log"), TEXT("fail"), TEXT("accept") };
struct FTest final : FMCBlockForm
{
	enum { Message = First, Kind }; FMCEditBox Box; int32 Mode; FTest(const FNbtTag& T, const FIntVector& Pos) { At = Pos; Mode = Which(Text(T, TEXT("mode")), TestModes, 2); Fill(Box, Text(T, TEXT("message")), 128); Box.Hint = Say(TEXT("test_block.message")); Focus = Message; }
	void Parts(TArray<FMCFormPart>& O) override { if (Mode) O.Add_GetRef({ Message, -152, 80, 240 }).Box = &Box; O.Add_GetRef({ Kind, -154, 185, 50, Say(*(FString(TEXT("test_block.mode.")) + TestModes[Mode])) }).bTurns = true; Leave(O); }
	void Words(FMCGuiList& L, int32 Mid, int32, int32) override { L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.test_block"))), Mid, 10, -1); if (Mode) Label(L, TEXT("test_block.message"), Mid - 153, 70); Label(L, *(FString(TEXT("test_block.mode_info.")) + TestModes[Mode]), Mid - 153, 174); }
	void Do(int32 Id, int32 By) override { if (Id == Kind) { Mode = Cycle(Mode, By, 4); return; } bDone = true; if (Id == Cancel) return; FMCWriter W; W.WriteBlock(At); W.WriteVarInt(Mode); W.WriteUtf(Box.Value); constexpr int32 SetTest = 0x3D; Send(SetTest, W); }
};

struct FTestInstance final : FMCBlockForm
{
	enum { Id_ = First, Size, Turn = Size + 3, Beings, Reset, Save, Run }; enum { Init, Query, Set, ResetIt, SaveIt, Export, RunIt }; static constexpr int32 Wide = 316, InfoY = 70, InfoH = 72; FMCEditBox IdBox, SizeBox[3]; FString Asked; int32 Turned; bool bBeings; FMCRichText Trouble, Info; double Scroll = 0; TArray<FMCRichText> Lines; // Asked: the id that the server was told last
	FTestInstance(const FNbtTag& T, const FIntVector& Pos)
	{
		At = Pos; static const FNbtTag Nothing; const FNbtTag* In = T.Find(TEXT("data")); const FNbtTag& D = In ? *In : Nothing; Fill(IdBox, Text(D, TEXT("test")), 128); IdBox.Hint = Say(TEXT("test_instance_block.test_id")); Turned = Which(Text(D, TEXT("rotation")), TurnNames); bBeings = !Yes(D, TEXT("ignore_entities"), false); if (const FNbtTag* E = D.Find(TEXT("error_message"))) Trouble = MCHud_Text(*E); static const TCHAR* const Hints[] = { TEXT("structure_block.size.x"), TEXT("structure_block.size.y"), TEXT("structure_block.size.z") };
		const FNbtTag* S = D.Find(TEXT("size")); for (int32 I = 0; I < 3; ++I) { const int32 N = !S ? 0 : S->IntArray.IsValidIndex(I) ? S->IntArray[I] : S->List.IsValidIndex(I) && S->List[I] ? S->List[I]->I : 0; Fill(SizeBox[I], LexToString(N)); SizeBox[I].Hint = Say(Hints[I]); } Asked = IdBox.Value; Focus = Id_;
	}
	static FMCFormPart Cell(int32 Id, int32 I, int32 Of, int32 Y, const FString& Said = FString()) { const float Each = (float)(Wide - (Of - 1) * 8) / Of; return { Id, -Wide / 2 + (int32)(I * (8 + Each)), Y, (int32)Each, Said }; }
	void Parts(TArray<FMCFormPart>& O) override
	{
		O.Add_GetRef({ Id_, -Wide / 2, 40, Wide }).Box = &IdBox; for (int32 I = 0; I < 3; ++I) O.Add_GetRef(Cell(Size + I, I, 5, 160)).Box = &SizeBox[I]; O.Add_GetRef(Cell(Turn, 3, 5, 160, Turns[Turned])).bTurns = true; O.Add_GetRef(Cell(Beings, 4, 5, 160, OnOff(bBeings))).bTurns = true; O.Add(Cell(Reset, 0, 2, 185, Say(TEXT("test_instance.action.reset")))); O.Add_GetRef(Cell(Save, 1, 2, 185, Say(TEXT("test_instance.action.save")))).bActive = !Turned && IsName(IdBox.Value);
		O.Add(Cell(Run, 0, 3, 210, Say(TEXT("test_instance.action.run")))); O.Add(Cell(Done, 1, 3, 210, Say(TEXT("gui.done")))); O.Add(Cell(Cancel, 2, 3, 210, Say(TEXT("gui.cancel"))));
	}
	int32 Rest() const { return FMath::Max(0, Lines.Num() * 9 + 8 - InfoH); } bool OnInfo(double Mx, double My, int32 More = 0) const { const int32 X = GuiW / 2 - Wide / 2; return Mx >= X && Mx < X + Wide + More && My >= InfoY && My < InfoY + InfoH; }
	void Words(FMCGuiList& L, int32 Mid, int32 Mx, int32 My) override
	{
		const int32 X = Mid - Wide / 2; Lines.Reset(); MCGui_Split(Info, Wide - 8, Lines); Scroll = FMath::Clamp(Scroll, 0.0, (double)Rest()); L.Sprite(OnInfo(Mx, My) ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), X, InfoY, Wide, InfoH); L.Clip(X + 1, InfoY + 1, X + Wide - 1, InfoY + InfoH - 1); int32 Y = InfoY + 4 - (int32)Scroll; for (const FMCRichText& T : Lines) { L.String(T, X + 4, Y, -1); Y += 9; } L.Unclip();
		if (const int32 More = Rest()) { const int32 Bar = FMath::Clamp(InfoH * InfoH / (More + InfoH), 32, InfoH - 8); FMCBoxInput::Bar(&Info, Scroll, X + Wide, InfoY, InfoH, More, Bar); L.Sprite(TEXT("widget/scroller_background"), X + Wide, InfoY, 6, InfoH); L.Sprite(TEXT("widget/scroller"), X + Wide, InfoY + (int32)Scroll * (InfoH - Bar) / More, 6, Bar); }
		L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.test_instance_block"))), Mid, 10, -1); Label(L, TEXT("test_instance_block.test_id"), X, 30); Label(L, TEXT("test_instance_block.size"), X, 150); Label(L, TEXT("test_instance_block.rotation"), Mid + Cell(0, 3, 5, 0).X, 150); Label(L, TEXT("test_instance_block.entities"), Mid + Cell(0, 4, 5, 0).X, 150);
	}
	bool Roll(double Mx, double My, double Delta) override { if (!Rest() || !OnInfo(Mx, My, 6)) return false; Scroll = FMath::Clamp(Scroll - Delta * 9, 0.0, (double)Rest()); return true; }
	void Tell(int32 What) { const bool bNamed = IsName(IdBox.Value); FMCWriter W; W.WriteBlock(At); W.WriteVarInt(What); W.WriteBool(bNamed); if (bNamed) W.WriteUtf(Name(IdBox.Value)); for (const FMCEditBox& B : SizeBox) W.WriteVarInt(FMath::Clamp(Whole(B, 1), 1, MostSize)); W.WriteByte((int8)Turned); W.WriteBool(!bBeings); W.WriteVarInt(0); W.WriteBool(false); constexpr int32 TestAction = 0x41; Send(TestAction, W); }
	void Check() { if (IsName(IdBox.Value)) return; Info = MCPlainText(MCLang(TEXT("test_instance.description.invalid_id"))); for (FMCTextRun& R : Info) { R.bHasColor = true; R.Color = 0xFF0000; } }
	void Opened() override { Tell(Init); Check(); } void Edited() override { if (IdBox.Value == Asked) return; Asked = IdBox.Value; Tell(Query); Check(); }
	void Told(const FMCRichText& Said, const FIntVector* New) override
	{
		Info.Reset(); if (Trouble.Num()) { FString Before = MCLang(TEXT("test_instance.description.failed")), After; Before.Split(TEXT("%s"), &Before, &After); Info = MCPlainText(Before); FMCTextRun Red; Red.bHasColor = true; Red.Color = 0xFF0000; Info.Add(Red); Info.Append(Trouble); Info.Append(MCPlainText(After + TEXT("\n\n"))); } Info.Append(Said); if (New) for (int32 I = 0; I < 3; ++I) SizeBox[I].Value = LexToString((*New)[I]);
	}
	void Do(int32 Id, int32 By) override { if (Id == Turn) { Turned = Cycle(Turned, By, 4); return; } if (Id == Beings) { bBeings = !bBeings; return; } bDone = true; if (Id != Cancel) Tell(Id == Reset ? ResetIt : Id == Save ? SaveIt : Id == Run ? RunIt : Set); }
};

struct FCommand final : FMCBlockForm
{
	enum { Line = First, Last, Track, Kind, Needs, Always }; enum { Chain, Repeating, Impulse }; static constexpr int32 Longest = 32500; FMCEditBox Box, Out; FMCCommandHelp Help; FString Said; int32 Cart = -1, Mode = Impulse; bool bTrack = true, bNeeds = false, bAlways = false; // Cart: a minecart and no block; bNeeds: only after the one behind it
	FCommand(UMCConnection* C, const FString& Text, const FString& InSaid) : Said(InSaid) { Box.MaxLength = Longest; Box.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; Out.MaxLength = Longest; Out.bEditable = false; Help.Attach(Box, C, false); Help.Set(Text); Focus = Line; }
	int32 OutY() const { return Cart >= 0 ? 150 : 135; } void Opened() override { Edited(); } void Edited() override { if (Focus == Line) Help.Look(); } void Answer(FMCReader& R) override { Help.Answer(R); } bool Escape() override { if (!Help.bOpen) return false; Help.Close(); return true; } bool FirstKey(const FKey& K, bool bShift) override { return Focus == Line && Help.Key(K, bShift); } bool FirstClick(double Mx, double My) override { return Help.Click((int32)Mx, (int32)My); } bool Roll(double Mx, double My, double Delta) override { return Help.Wheel((int32)Mx, (int32)My, Delta); }
	void Tick() override { if (Cart < 0) if (const FMCBlockState* B = MCForm_BlockAt(Help.Conn, At); !B || !B->Name.EndsWith(TEXT("command_block"))) bDone = true; } // it is gone
	void Parts(TArray<FMCFormPart>& O) override
	{
		O.Add_GetRef({ Line, -150, 50, 300 }).Box = &Box; Out.Value = bTrack ? Said : TEXT("-"); if (Out.Value.Len()) O.Add_GetRef({ Last, -150, OutY(), 276 }).Box = &Out; auto Turn = [&O](int32 Id, int32 X, int32 Y, int32 Wide, const FString& T) { O.Add_GetRef({ Id, X, Y, Wide, T }).bTurns = true; }; Turn(Track, 130, OutY(), 20, bTrack ? TEXT("O") : TEXT("X"));
		if (Cart < 0) { static const TCHAR* const Kinds[] = { TEXT("advMode.mode.sequence"), TEXT("advMode.mode.auto"), TEXT("advMode.mode.redstone") }; Turn(Kind, -154, 165, 100, Say(Kinds[Mode])); Turn(Needs, -50, 165, 100, Say(bNeeds ? TEXT("advMode.mode.conditional") : TEXT("advMode.mode.unconditional"))); Turn(Always, 54, 165, 100, Say(bAlways ? TEXT("advMode.mode.autoexec.bat") : TEXT("advMode.mode.redstoneTriggered"))); } Leave(O, true, GuiH / 4 + 132);
	}
	void Words(FMCGuiList& L, int32 Mid, int32 Mx, int32 My) override { L.Centered(MCPlainText(MCLang(TEXT("advMode.setCommand"))), Mid, 20, -1); Label(L, TEXT("advMode.command"), Mid - 149, 40); if (Out.Value.Len()) Label(L, TEXT("advMode.previousOutput"), Mid - 149, OutY() - 10); Help.Draw(L, GuiW, GuiH, Mx, My); }
	void Enter() override { Do(Done, 1); }
	void Do(int32 Id, int32 By) override
	{
		switch (Id) { case Track: bTrack = !bTrack; return; case Kind: Mode = Cycle(Mode, By, 3); return; case Needs: bNeeds = !bNeeds; return; case Always: bAlways = !bAlways; return; default: break; } bDone = true; if (Id == Cancel) return; constexpr int32 SetBlock = 0x37, SetCart = 0x38; FMCWriter W; if (Cart >= 0) { W.WriteVarInt(Cart); W.WriteUtf(Box.Value); W.WriteBool(bTrack); Send(SetCart, W); return; }
		W.WriteBlock(At); W.WriteUtf(Box.Value); W.WriteVarInt(Mode); W.WriteByte((int8)((int32)bTrack | bNeeds << 1 | bAlways << 2)); Send(SetBlock, W);
	}
	static TSharedRef<FMCBlockForm> OfBlock(UMCConnection* C, const FNbtTag& T, const FIntVector& Pos, int32 InMode, bool bInNeeds, bool bInAlways) { const FNbtTag* Had = T.Find(TEXT("LastOutput")); const bool bKeeps = Yes(T, TEXT("TrackOutput"), true); TSharedRef<FCommand> F = MakeShared<FCommand>(C, Text(T, TEXT("Command")), bKeeps && Had ? MCTextString(MCHud_Text(*Had)) : FString()); F->At = Pos; F->Mode = FMath::Clamp(InMode, 0, 2); F->bNeeds = bInNeeds; F->bAlways = bInAlways; F->bTrack = bKeeps; return F; }
};
}
TSharedRef<FMCBlockForm> MCForm_Command(UMCConnection* C, const FNbtTag& T, const FIntVector& At, int32 Mode, bool bConditional, bool bAlways) { return FCommand::OfBlock(C, T, At, Mode, bConditional, bAlways); }
TSharedRef<FMCBlockForm> MCForm_CommandCart(UMCConnection* C, int32 Cart, const FString& Command, const FString& LastOutput) { TSharedRef<FCommand> F = MakeShared<FCommand>(C, Command, LastOutput); F->Cart = Cart; return F; }
TSharedRef<FMCBlockForm> MCForm_Structure(const FNbtTag& T, const FIntVector& At) { return MakeShared<FStructure>(T, At); }
TSharedRef<FMCBlockForm> MCForm_Jigsaw(const FNbtTag& T, const FIntVector& At, bool bUpright) { return MakeShared<FJigsaw>(T, At, bUpright); }
TSharedRef<FMCBlockForm> MCForm_Test(const FNbtTag& T, const FIntVector& At) { return MakeShared<FTest>(T, At); }
TSharedRef<FMCBlockForm> MCForm_TestInstance(const FNbtTag& T, const FIntVector& At) { return MakeShared<FTestInstance>(T, At); }
