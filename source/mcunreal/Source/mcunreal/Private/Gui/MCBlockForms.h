// The screens of blocks that only operators can set up: structure, jigsaw and test blocks. Each lists its parts once; drawing, clicks, keys and the focus follow from that.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Net/MCBuffer.h"

class UMCConnection;
struct FMCFormPart { int32 Id = 0, X = 0, Y = 0, W = 0; FString Text; FMCEditBox* Box = nullptr; FMCSlider* Slider = nullptr; bool bActive = true, bTurns = false; }; // X: from the middle of the screen; bTurns: the wheel goes through its values

class FMCBlockForm
{
public:
	TFunction<void(int32 Packet, const TArray<uint8>& Body)> Sends; bool bDone = false; // bDone: it wants to close
	virtual ~FMCBlockForm() = default; virtual void Opened() {} virtual bool Escape() { return false; } virtual void Tick() {} virtual void Answer(FMCReader& R) {} // Escape: true when that key was only for something in it; Answer: suggestions for a command
	void Draw(FMCGuiList& L, int32 Wide, int32 High, double Mx, double My, double NowMs); bool Click(double Mx, double My, bool bShift); void Wheel(double Mx, double My, double Delta, bool bTurns); void Drag(double Mx); void Release(); bool Key(const FKey& K, bool bShift, bool bCtrl, double Mx, double My); bool Char(TCHAR C);
	virtual void Told(const FMCRichText& Text, const FIntVector* Size) {} // an answer from the server
protected:
	enum { None, Done, Cancel, First }; FIntVector At; int32 Focus = None, GuiW = 0, GuiH = 0;
	virtual void Parts(TArray<FMCFormPart>& Out) = 0; virtual void Do(int32 Id, int32 By) = 0; virtual void Words(FMCGuiList& L, int32 Mid, int32 Mx, int32 My) = 0; virtual void Edited() {} virtual void Enter() {} virtual void Slid() {} virtual bool FirstKey(const FKey& K, bool bShift) { return false; } virtual bool FirstClick(double Mx, double My) { return false; } virtual bool Roll(double Mx, double My, double Delta) { return false; } // Enter: that key in a box
	void Send(int32 Packet, const FMCWriter& W) { if (Sends) Sends(Packet, W.Data); } void Leave(TArray<FMCFormPart>& Out, bool bCan = true, int32 Y = 210) const; static FString Say(const TCHAR* Key); static FString OnOff(bool b) { return Say(b ? TEXT("options.on") : TEXT("options.off")); } static void Label(FMCGuiList& L, const TCHAR* Key, int32 X, int32 Y);
private:
	struct { bool bOn = false; double X = 0, Y = 0; void Key(double Mx, double My) { bOn = true; X = Mx; Y = My; } void Mouse(double Mx, double My) { bOn = bOn && FMath::Abs(Mx - X) + FMath::Abs(My - Y) <= 3; } } KeyFocus; // keys were used last: until the mouse has really moved
	 TArray<FMCFormPart> Now; TArray<FMCFormPart>& Lay(); FMCFormPart* Part(int32 Id) { return Now.FindByPredicate([Id](const FMCFormPart& P) { return P.Id == Id; }); }
};

TSharedRef<FMCBlockForm> MCForm_Structure(const FNbtTag& Nbt, const FIntVector& At); TSharedRef<FMCBlockForm> MCForm_Jigsaw(const FNbtTag& Nbt, const FIntVector& At, bool bUpright); TSharedRef<FMCBlockForm> MCForm_Test(const FNbtTag& Nbt, const FIntVector& At); TSharedRef<FMCBlockForm> MCForm_TestInstance(const FNbtTag& Nbt, const FIntVector& At);
TSharedRef<FMCBlockForm> MCForm_Command(UMCConnection* Conn, const FNbtTag& Nbt, const FIntVector& At, int32 Mode, bool bConditional, bool bAlways); TSharedRef<FMCBlockForm> MCForm_CommandCart(UMCConnection* Conn, int32 Cart, const FString& Command, const FString& LastOutput); // Mode: 0 chain, 1 repeating, 2 impulse; // bUpright: it looks up or down
