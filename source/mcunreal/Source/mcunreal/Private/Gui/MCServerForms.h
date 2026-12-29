// The two pages where the address of a server is typed: to keep it in the list, and to join it at once.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFormPage.h"

struct FMCManageServerScreen : FMCFormPage // adds a server or changes one
{
	struct FServer { FString Name, Address; int32 Packs = 2; }; bool bOpen = false; TFunction<void(const FServer*)> OnDone; // Packs: the server's own look: 0 always, 1 never, 2 ask; OnDone: null when the player goes back
	void Open(const TCHAR* TitleKey, const FServer& Is, TFunction<void(const FServer*)> Done); virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override;
private:
	enum { NameBox, AddressBox, PacksB, DoneB, CancelB }; FString Title; FMCEditBox Name, Address; int32 Packs = 2; void End(bool bOk); virtual TArray<FPart> Parts() override; virtual void Press(int32 Id, int32 By) override; virtual void Leave() override { End(false); }
};
struct FMCDirectJoinScreen : FMCFormPage
{
	bool bOpen = false; TFunction<void(const FString*)> OnDone; void Open(TFunction<void(const FString*)> Done); virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; // OnDone: the address, or null
private:
	enum { AddressBox, JoinB, CancelB }; FMCEditBox Address; void End(bool bOk); virtual TArray<FPart> Parts() override; virtual void Press(int32 Id, int32) override { End(Id == JoinB); } virtual void Leave() override { End(false); } virtual void EnterIn(int32) override;
};
