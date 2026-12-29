// MCDoer.h: one moment of the player's hands: breaking (MCMining.cpp), using things on blocks and entities (MCUseBlock.cpp) and in the air (MCUseItem.cpp).
// Everything is done here at once and told to the server; what the server says afterwards counts.
#pragma once
#include "CoreMinimal.h"
#include "Player/MCAim.h"
#include "Player/MCBlockTouch.h"

class AMCUnrealPlayerController;
struct FMCActionState;
enum class EMCUsed : uint8 { Pass, Fail, Done, Swing, Server }; // Done: without a swing; Server: the server swings the arm

struct FMCClicked // a block that was clicked
{
	FIntVector At; uint32 State = 0; const struct FMCBlockState* Block = nullptr; FString Name; TMap<FString, FString> Props;
	FString Prop(const TCHAR* K) const { return Props.FindRef(K); } bool On(const TCHAR* K) const { return Prop(K) == TEXT("true"); } int32 Num(const TCHAR* K) const { return FCString::Atoi(*Prop(K)); }
	uint32 With(const TCHAR* K, const FString& V) const; FVector Middle() const { return FVector(At) + 0.5; }
};
struct FMCDoer
{
	using FStack = FMCHudState::FSlot;
	AMCUnrealPlayerController& Player; UMCConnection& C; FMCActionState& Act; const FVector Eye, Way; const bool bFree, bAdventure; // bFree: nothing is used up
	explicit FMCDoer(AMCUnrealPlayerController& InPlayer);
	FMCAim Aim() const { return MCAim_From(C, Eye, Way); }

	static FStack& Stack(int32 Hand); static FString Item(int32 Hand); void TakeOne(int32 Hand) const; void Swing(int32 Hand) const; bool Sneaks() const; // Sneaks: with something in the hands, so blocks are not used
	uint32 At(const FIntVector& B) const; FMCClicked Clicked(const FIntVector& B) const; void Put(const FIntVector& B, uint32 State) const;
	void Tell(uint8 Action, const FIntVector& B = FIntVector::ZeroValue, int32 Face = 0, int32 Number = 0) const;

	void Strike(const FMCBlockHit& H); bool Dig(const FMCBlockHit& H); void StopDigging(); void Break(const FIntVector& B) const; // Strike: the first hit; Dig: goes on, true: the arm swings

	void Use();                                                   // the right button, both hands in turn
	bool OnEntity(const FMCAim& A, int32 Hand); bool OnBlock(const FMCBlockHit& H, int32 Hand); // true: the click is over
	EMCUsed InAir(int32 Hand); bool Finish(int32 Hand, EMCUsed Result) const;
private:
	void OpenPage(const FMCAim& A) const; EMCBlockTouch Touch(const FMCClicked& B, const FMCBlockHit& H, int32 Hand); bool Bite() const; void Sign(const FMCClicked& B, int32 Hand) const;
	bool Tool(const FMCClicked& B, const FMCBlockHit& H, int32 Hand, bool bMay); int32 OtherItem(const FMCClicked& B, const FMCBlockHit& H, int32 Hand, uint32& Becomes) const; bool Place(FMCBlockHit H, int32 Hand);
	EMCUsed Start(int32 Hand) const; EMCUsed Eat(int32 Hand); EMCUsed Horn(int32 Hand); EMCUsed Scoop(int32 Hand); EMCUsed Pour(int32 Hand); EMCUsed OnWater(int32 Hand); EMCUsed PutOn(int32 Hand) const;
	bool Hits(FMCBlockHit& H) const; void Receive(FStack New) const; void Turn(int32 Hand, const FStack& Into) const; class UMCWorldManager* World() const;
};
