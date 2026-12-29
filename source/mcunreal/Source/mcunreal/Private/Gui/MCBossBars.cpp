#include "Gui/MCBossBars.h"

void FMCBossBars::Read(FMCReader& R, double NowMs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	enum { Add, Remove, Progress, Rename, Restyle, Remood }; const FGuid Id = R.ReadUUID(); const int32 What = R.ReadVarInt(); if (What == Remove) { Events.RemoveAll([&Id](const FMCBossEvent& E) { return E.Id == Id; }); return; } FMCBossEvent* E = Events.FindByPredicate([&Id](const FMCBossEvent& O) { return O.Id == Id; }); if (!E) { if (What != Add) return; E = &Events.AddDefaulted_GetRef(); E->Id = Id; }
	if (What == Add || What == Rename) { FNbtTag T; if (FMCNbt_ReadTag(R, T, true)) E->Name = Text(T); } if (What == Add || What == Progress) { E->From = E->GetProgress(NowMs); E->To = R.ReadFloat(); E->SetMs = NowMs; if (What == Add) E->From = E->To; }
	if (What == Add || What == Restyle) { E->Color = FMath::Clamp(R.ReadVarInt(), 0, 6); E->Overlay = FMath::Clamp(R.ReadVarInt(), 0, 4); } if (What == Add || What == Remood) { const uint8 F = R.ReadUByte(); E->bDarkenScreen = F & 1; E->bPlayBossMusic = (F & 2) != 0; E->bCreateWorldFog = (F & 4) != 0; }
}
void FMCBossBars::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs) const // one below the other, in the upper third
{
	static const TCHAR* Inks[] = { TEXT("pink"), TEXT("blue"), TEXT("red"), TEXT("green"), TEXT("yellow"), TEXT("purple"), TEXT("white") }; static const int32 Notches[] = { 0, 6, 10, 12, 20 }; constexpr int32 Wide = 182, High = 5, Step = 19, First = 12; int32 Y = First; for (const FMCBossEvent& E : Events)
	{
		const float P = E.GetProgress(NowMs); auto Bar = [&](const TCHAR* Part, int32 W) { if (W <= 0) return; L.SpriteRegion(FString::Printf(TEXT("boss_bar/%s_%s"), Inks[E.Color], Part), Wide, High, 0, 0, GuiW / 2 - Wide / 2, Y, W, High); if (E.Overlay) L.SpriteRegion(FString::Printf(TEXT("boss_bar/notched_%d_%s"), Notches[E.Overlay], Part), Wide, High, 0, 0, GuiW / 2 - Wide / 2, Y, W, High); };
		Bar(TEXT("background"), Wide); Bar(TEXT("progress"), P > 0 ? FMath::FloorToInt32(P * (Wide - 1)) + 1 : 0); L.String(E.Name, GuiW / 2 - L.WidthOf(E.Name) / 2, Y - 9, -1); Y += Step; if (Y >= GuiH / 3) break;
	}
}
