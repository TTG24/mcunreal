#include "Gui/MCServerForms.h"
#include "Net/MCServerAddress.h"
#include "Player/MCOptions.h"

namespace { constexpr int32 Wide = 200, Gray = 0xFFA0A0A0; bool Works(const FString& Address) { FString Host; uint16 Port; return MCServerAddress_Parse(Address, Host, Port); } FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } }
void FMCManageServerScreen::Open(const TCHAR* TitleKey, const FServer& Is, TFunction<void(const FServer*)> Done) { bOpen = true; Title = MCLang(TitleKey); Name.Hint = MCLang(TEXT("selectServer.defaultName")); Put(Name, Is.Name); Put(Address, Is.Address, 128); Packs = FMath::Clamp(Is.Packs, 0, 2); Focus = NameBox; bKeys = false; OnDone = MoveTemp(Done); }
void FMCManageServerScreen::End(bool bOk) { bOpen = false; const FServer Now = { Name.Value.IsEmpty() ? Name.Hint : Name.Value, Address.Value, Packs }; const TFunction<void(const FServer*)> F = OnDone; if (F) F(bOk ? &Now : nullptr); }
TArray<FMCFormPage::FPart> FMCManageServerScreen::Parts()
{
	static const TCHAR* const Ways[] = { TEXT("manageServer.resourcePack.enabled"), TEXT("manageServer.resourcePack.disabled"), TEXT("manageServer.resourcePack.prompt") }; const int32 X = (GuiW - Wide) / 2, Y = GuiH / 4; return { Box(NameBox, Name, X, 66, Wide), Box(AddressBox, Address, X, 106, Wide), Button(PacksB, MCLang(TEXT("options.generic_value"), { MCLang(TEXT("manageServer.resourcePack")), MCLang(Ways[Packs]) }), X, Y + 72, Wide), Button(DoneB, MCLang(TEXT("gui.done")), X, Y + 114, Wide, Works(Address.Value)), Button(CancelB, MCLang(TEXT("gui.cancel")), X, Y + 138, Wide) };
}
void FMCManageServerScreen::Press(int32 Id, int32 By) { if (Id == PacksB) Packs = (Packs + By + 3) % 3; else End(Id == DoneB); }
void FMCManageServerScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) { GuiW = W; GuiH = H; L.MenuBackground(W, H, false); L.Centered(MCPlainText(Title), W / 2, 17, -1); L.String(Say(TEXT("manageServer.enterName")), W / 2 - 99, 53, Gray); L.String(Say(TEXT("manageServer.enterIp")), W / 2 - 99, 94, Gray); DrawParts(L, Mx, My, NowMs, false); }

void FMCDirectJoinScreen::Open(TFunction<void(const FString*)> Done) { bOpen = true; Put(Address, GMCOptions.Strings.FindRef(TEXT("lastServer")), 128); Focus = AddressBox; bKeys = false; OnDone = MoveTemp(Done); }
void FMCDirectJoinScreen::End(bool bOk) { bOpen = false; const FString Now = Address.Value; GMCOptions.Strings.Add(TEXT("lastServer"), Now); const TFunction<void(const FString*)> F = OnDone; if (F) F(bOk ? &Now : nullptr); }
void FMCDirectJoinScreen::EnterIn(int32) { if (Works(Address.Value)) End(true); }
TArray<FMCFormPage::FPart> FMCDirectJoinScreen::Parts() { const int32 X = (GuiW - Wide) / 2, Y = GuiH / 4; return { Box(AddressBox, Address, X, 116, Wide), Button(JoinB, MCLang(TEXT("selectServer.select")), X, Y + 108, Wide, Works(Address.Value)), Button(CancelB, MCLang(TEXT("gui.cancel")), X, Y + 132, Wide) }; }
void FMCDirectJoinScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) { GuiW = W; GuiH = H; L.MenuBackground(W, H, false); L.Centered(Say(TEXT("selectServer.direct")), W / 2, 20, -1); L.String(Say(TEXT("manageServer.enterIp")), W / 2 - 99, 100, Gray); DrawParts(L, Mx, My, NowMs, false); }
