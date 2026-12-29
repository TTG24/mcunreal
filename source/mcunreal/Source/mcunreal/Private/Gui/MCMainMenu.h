// The menu before a world or a server is joined. It is a pile of pages: the first one of the list that is open is drawn and gets every key and click.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCDisconnectScreen.h"
#include "Gui/MCErrorScreens.h"
#include "Gui/MCFriendsScreen.h"
#include "Gui/MCKeyBindsScreen.h"
#include "Gui/MCLoadingOverlay.h"
#include "Gui/MCOptionsScreens.h"
#include "Gui/MCServerForms.h"
#include "Gui/MCServerMenu.h"
#include "Gui/MCServerNotices.h"
#include "Gui/MCTitleScreen.h"
#include "Gui/MCWorldFiles.h"
#include "Gui/MCWorldMenu.h"
#include "Net/MCWorldServer.h"
#include "MCMainMenu.generated.h"

class UMCConnection;
UENUM()
enum class EMCMenuScreen : uint8 { Title, ServerList, WorldList, CreateWorld, EditWorld }; // where the player is; other pages may lie over it
extern EMCMenuScreen GMCMenuScreen; extern UMCConnection* GMCMenuConnection; extern FMCOptionsScreens GMCMenuOptions; extern FMCKeyBindsScreen GMCMenuKeyBinds; extern FMCFriendsScreen GMCMenuFriends; extern FMCManageServerScreen GMCMenuAddScreen; extern FMCDirectJoinScreen GMCMenuDirect; extern FMCDisconnectScreen GMCMenuDisconnect; extern FMCLoadingOverlay GMCMenuLoading;
extern bool GMCMenuOptionsOpen, GMCMenuWarningOpen, GMCMenuCodeOfConductOpen, GMCMenuDisconnectOpen, GMCMenuJoinWasTransfer, GMCChatOpen; extern FString GMCConnectStatusKey; // JoinWasTransfer: the server had sent the player on to the one that failed; ConnectStatusKey: what the joining page says

void MCMenu_Wait(const TCHAR* Key, TFunction<void()> Then); // says what is done now, and does it once that has been seen
void MCMenu_OpenCodeOfConduct(const FString& Text); void MCMenu_RequestConnect(const FString& Host, int32 Port);
void MCMenu_Dragged(double Mx, double My, double Dx, double Dy); void MCMenu_Released(double Mx, double My); bool MCMenu_Wheel(double By); bool MCMenu_WantsKeys(); // from the player controller
bool MCChatTakesInput(); void MCMenu_OpenChat(const FString& Initial); void MCMenu_CloseChat(); void MCMenu_ChatSubmit(const FString& Line);
TSharedPtr<class SWidget> MCMenu_KeyLeaf(); bool MCMenu_TestKey(const FKey& Key); bool MCMenu_TestChars(const FString& Text); // KeyLeaf: has the keyboard while the menu or the chat is open; the others press keys in it

UCLASS()
class UMCMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetConnection(UMCConnection* InConnection); bool HandleMenuClick(int32 GuiX, int32 GuiY, int32 Button = 0); void WinToGui(float WinX, float WinY, int32& GuiX, int32& GuiY) const;
protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override; virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	TWeakObjectPtr<UMCConnection> Connection; mutable float PerGui = 1; FVector2D Mouse = FVector2D(-1, -1); // PerGui: how many pixels of the window one point of the menu takes
};
