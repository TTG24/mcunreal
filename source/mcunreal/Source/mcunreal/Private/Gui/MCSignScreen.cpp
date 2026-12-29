#include "Gui/MCSignScreen.h"
#include "Gui/MCHud.h"
#include "Gui/MCMenuPages.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "World/MCSpecialBlocks.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTextEdit.h"
#include "Gui/MCWidgets.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformTime.h"
#include "Net/MCServerPacks.h"

namespace { constexpr int32 Longest = 384, LineCount = 4; int32 Wide(const FString& S) { return MCGui_Width(MCPlainText(S)); } bool Gap(TCHAR C) { return C == ' '; } int32 Room(bool bHanging) { return bHanging ? 60 : 90; } FMCButton DoneButton(int32 W, int32 H) { FMCButton B; B.W = 150; B.X = (W - B.W) / 2; B.Y = H - 26; return B; } }

FIntRect FMCSignScreen::LineRect(int32 I, int32 W, int32 H) const { const int32 Step = bHanging ? 9 : 10, Half = FMath::Clamp(Wide(Lines[I]), Room(bHanging), W) / 2, Y = H / 2 - (bHanging ? 40 : 46) + I * Step; return FIntRect(W / 2 - Half, Y, W / 2 + Half, Y + Step); } // as wide as its words, in the middle
int32 FMCSignScreen::PosAt(double Mx, int32 GuiH) const { const FString& V = Lines[Line]; return MCTextEdit::Fit(V, 0, V.Len(), (float)Mx - (GuiWidth - Wide(V)) / 2, [](const FString& S) { return (float)Wide(S); }); }
void FMCSignScreen::Focus(int32 I) { Line = I; bOnDone = false; Move(Lines[I].Len(), false); }
void FMCSignScreen::Move(int32 To, bool bMarks) { Cursor = FMath::Clamp(To, 0, Lines[Line].Len()); if (!bMarks) Selection = Cursor; }
FString FMCSignScreen::Marked() const { return Lines[Line].Mid(FMath::Min(Cursor, Selection), FMath::Abs(Cursor - Selection)); }
void FMCSignScreen::Insert(const FString& New) // only what still fits on the wood
{
	FString& V = Lines[Line]; const int32 From = FMath::Min(Cursor, Selection), To = FMath::Max(Cursor, Selection); FString Plain; for (int32 I = 0; I < New.Len(); ++I) if (New[I] == 167 && I + 1 < New.Len() && FChar::IsAlnum(New[I + 1])) ++I; else Plain.AppendChar(New[I]); Plain = MCTextEdit::Cut(MCTextEdit::Clean(Plain, false), Longest - V.Len() + To - From);
	const FString Now = V.Left(From) + Plain + V.Mid(To); const int32 W = Wide(Now); if (W > Room(bHanging) && W > Wide(V)) return; V = Now; Move(From + Plain.Len(), false);
}
void FMCSignScreen::Erase(int32 To) { if (Selection == Cursor) Selection = To; if (Selection != Cursor) Insert(FString()); }
void FMCSignScreen::Char(TCHAR C) { if (!bOnDone && !MCPacks_OverlayUp()) Insert(FString::Chr(C)); }
bool FMCSignScreen::Click(double Mx, double My, int32 GuiH)
{
	for (int32 I = 0; I < LineCount; ++I) if (LineRect(I, GuiWidth, GuiH).Contains(FIntPoint((int32)Mx, (int32)My))) { if (I != Line || bOnDone) Focus(I); const int32 At = PosAt(Mx, GuiH); if (FMCBoxInput::Press(this)) { Move(MCTextEdit::Word(Lines[I], At, true, Gap), false); Move(MCTextEdit::Word(Lines[I], At, false, Gap), true); } else Move(At, FMCBoxInput::Shift()); return true; } return false;
}
void FMCSignScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	enum { Back = 8, Tab = 9, Enter = 13, Home = 33, End = 35, Left = 37, Right = 39, Del = 46, UpKey = 1073741906, DownKey = 1073741905 }; if (Vk == Tab || Vk == UpKey || Vk == DownKey) { const int32 Now = bOnDone ? LineCount : Line, To = Now + (Vk == DownKey || (Vk == Tab && !bShift) ? 1 : -1); if (Vk != Tab && (To < 0 || To > LineCount)) return; if ((To + LineCount + 1) % (LineCount + 1) == LineCount) { Focus(LineCount - 1); bOnDone = true; } else Focus((To + LineCount + 1) % (LineCount + 1)); return; } // the button comes after the lines
	if (bOnDone) return; const FString& V = Lines[Line]; auto Next = [&](bool bBack) { return bCtrl ? MCTextEdit::Word(V, Cursor, bBack, Gap) : MCTextEdit::Step(V, Cursor, bBack ? -1 : 1); }; switch (Vk) { case Enter: Focus((Line + 1) % LineCount); return; case Back: Erase(Next(true)); return; case Del: Erase(Next(false)); return; case Home: Move(0, bShift); return; case End: Move(V.Len(), bShift); return; case Left: Move(Next(true), bShift); return; case Right: Move(Next(false), bShift); return; default: break; }
	if (!bCtrl || bShift || FMCBoxInput::Alt()) return; if (Vk == 'A') { Move(V.Len(), false); Selection = 0; } else if (Vk == 'V') { FString Clip; FPlatformApplicationMisc::ClipboardPaste(Clip); Insert(Clip); } else if (Vk == 'C' || Vk == 'X') { FPlatformApplicationMisc::ClipboardCopy(*Marked()); if (Vk == 'X') Insert(FString()); }
}

int32 FMCSignScreen::SignTextColor(int32 Dye, bool bGlowing) { static constexpr int32 Inks[] = { 0xFFFFFF, 0xFF681F, 0xFF00FF, 0x9AC0CD, 0xFFFF00, 0xBFFF00, 0xFF69B4, 0x808080, 0xD3D3D3, 0x00FFFF, 0xA020F0, 0x0000FF, 0x8B4513, 0x00FF00, 0xFF0000, 0x000000 }; const int32 C = Inks[Dye & 15]; if (bGlowing) return (int32)(0xFF000000 | C); uint32 Dark = 0xFF; for (const int32 S : { 16, 8, 0 }) Dark = Dark << 8 | (uint32)((C >> S & 255) * 0.4f); return (int32)Dark; }
void FMCSignScreen::Draw(FMCGuiList& L, int32 W, int32 H, TFunctionRef<FString(const FString& Key)> Translate) const
{
	L.Gradient(0, 0, W, H, 0xC0101010, 0xD0101010); L.OX = W / 2.0; L.OY = H / 2.0; L.Scale = bHanging ? 4.5 : 3.9; if (bHanging) L.Texture(TEXT("textures/gui/hanging_signs/") + Wood + TEXT(".png"), -8, -16, 0, 0, 16, 16, 16, 16); else L.Texture(TEXT("textures/gui/signs/") + Wood + TEXT(".png"), -12, -13, 0, 0, 24, Frame ? 26 : 12, 24, 26); L.Restore(); L.Centered(MCPlainText(Translate(bHanging ? TEXT("hanging_sign.edit") : TEXT("sign.edit"))), W / 2, 12, -1);
	double Mx = -1, My = -1; MCGui_MouseNow(Mx, My); for (int32 I = 0; I < LineCount; ++I)
	{
		const FIntRect R = LineRect(I, W, H); const FString& V = Lines[I]; const int32 X = (W - Wide(V)) / 2, Y = R.Min.Y; if (R.Contains(FIntPoint((int32)Mx, (int32)My))) MCGui_RequestCursor(EMCCursor::IBeam); L.String(MCPlainText(V), X, Y, TextColor, false); if (I != Line || bOnDone) continue; const int32 At = X + Wide(V.Left(Cursor)); if (Selection != Cursor) { const int32 To = X + Wide(V.Left(Selection)); L.Fill(FMath::Min(At, To), Y - 1, FMath::Max(At, To), Y + 10, 0xFF0000FF); }
		if (!MCTextEdit::Blink(FPlatformTime::Seconds() * 1000)) continue; if (Cursor < V.Len()) L.Fill(At, Y - 1, At + 1, Y + 10, TextColor); else L.String(MCPlainText(TEXT("_")), At, Y, TextColor, false);
	}
	FMCButton B = DoneButton(W, H); B.Text = MCPlainText(Translate(TEXT("gui.done"))); if (bOnDone) B.bKeyboard = B.bFocused = true; B.Draw(L, (int32)Mx, (int32)My, 0);
}

// ---- the sign in the world ----
static FString WordsOf(const FNbtTag& T) { FString S = T.Str; if (T.Type == ENbtType::Compound) for (const TCHAR* Key : { TEXT(""), TEXT("text"), TEXT("extra") }) if (const FNbtTag* In = T.Find(Key)) S += WordsOf(*In); for (const TUniquePtr<FNbtTag>& E : T.List) if (E) S += WordsOf(*E); return S; }
void FMCSignScreen::Open(const UMCConnection& C, const FIntVector& Where, bool bInFront)
{
	*this = FMCSignScreen(); Place = Where; bFront = bInFront; const FNbtTag* Data = MCSpecial::Data(Place); const FNbtTag* Side = Data ? Data->Find(bFront ? TEXT("front_text") : TEXT("back_text")) : nullptr; auto In = [Side](const TCHAR* Key) { return Side && Side->Type == ENbtType::Compound ? Side->Find(Key) : nullptr; };
	const FNbtTag *Said = In(TEXT("messages")), *Dye = In(TEXT("color")), *Glows = In(TEXT("has_glowing_text")); if (Said) for (int32 I = 0; I < FMath::Min(LineCount, Said->List.Num()); ++I) Lines[I] = WordsOf(*Said->List[I]); TextColor = SignTextColor(Dye ? FMath::Max(0, MCDye_Of(Dye->Str)) : 15, Glows && Glows->B);
	const FMCBlockState* Block = GMCBlockRegistry.GetState(C.GetBlockStateAt(Place.X, Place.Y, Place.Z)); Wood = Block ? Block->Name : TEXT("oak_sign"); bHanging = Wood.EndsWith(TEXT("hanging_sign")); Frame = !(Block && Block->Props.Contains(TEXT("facing"))); for (const TCHAR* End : { TEXT("_sign"), TEXT("_hanging"), TEXT("_wall") }) Wood.RemoveFromEnd(End); bOpen = true; SetInitialFocus();
}
void FMCSignScreen::Close() { if (!bOpen) return; bOpen = false; if (UMCConnection* C = GMCHud.Chat.Conn) C->SendSignUpdate(Place.X, Place.Y, Place.Z, bFront, TArray<FString>(Lines, LineCount)); }
void FMCSignScreen::Press(int32 GuiW, int32 GuiH, double X, double Y) { constexpr int32 W = 150; GuiWidth = GuiW; if (Click(X, Y, GuiH) || X < (GuiW - W) / 2 || X >= (GuiW - W) / 2 + W || Y < GuiH - 26 || Y >= GuiH - 6) return; MCSoundManager::PlayUi(); Close(); }
void FMCSignScreen::Type(int32 Vk, bool bShift, bool bCtrl) { constexpr int32 Enter = 13; if (bOnDone && Vk == Enter) { MCSoundManager::PlayUi(); Close(); } else Key(Vk, bShift, bCtrl); }
bool FMCSignScreen::OutOfReach(const UMCConnection& C, const FVector& Eye) const { const FMCBlockState* Block = GMCBlockRegistry.GetState(C.GetBlockStateAt(Place.X, Place.Y, Place.Z)); return !Block || !Block->Name.EndsWith(TEXT("_sign")) || FMath::Sqrt(FBox(FVector(Place), FVector(Place) + 1).ComputeSquaredDistanceToPoint(Eye)) >= GMCPlayer.AttrBlockRange + 4; }
