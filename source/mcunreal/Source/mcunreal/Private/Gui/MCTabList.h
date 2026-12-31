// Everybody on the server: names, ping, hearts; shown while Tab is held.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCScoreboard.h"
#include "Gui/MCTabScore.h"
#include "Net/MCSignedChat.h"

int32 MCText_Compare(const FString& A, const FString& B); int32 MCText_CompareLoose(const FString& A, const FString& B); // Loose: capitals do not count
struct FMCTabList
{
	struct FEntry { FGuid Id; FString Name, SkinTexture, SkinSignature; FMCChatKey Chat; FMCRichText Display; int32 GameMode = 0, Latency = 0, ListOrder = 0; bool bListed = false, bShowHat = true, bHasDisplay = false; }; using FTeamName = TFunctionRef<FString(const FString& Player)>; using FDecorate = TFunctionRef<FMCRichText(const FEntry&)>;
	TArray<FEntry> Entries; TMap<FGuid, FEntry> Seen; TMap<FString, FGuid> Discovered; FMCRichText Header, Footer; bool bHasHeader = false, bHasFooter = false, bVisible = false; mutable TMap<FGuid, FMCTabHealth> HealthStates;
	const FEntry* Find(const FGuid& Id) const; const FEntry* Known(const FGuid& Id) const { const FEntry* E = Find(Id); return E ? E : Seen.Find(Id); } void SeeEntity(const FGuid& Id) { if (const FEntry* E = Find(Id)) Seen.Add(Id, *E); } // Seen: whoever stood in the world keeps name and skin when he leaves the list, as the figures of plugins do right after they are placed
	void ReadUpdate(FMCReader& R, FMCTextOf Text); void ReadRemove(FMCReader& R); void ReadHeaderFooter(FMCReader& R, FMCTextOf Text); void Reset();
	void SetVisible(bool bNow, FTeamName TeamName, FDecorate Decorate); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bShowHeads, const FMCScoreboard& Board, const FString* ListObjectiveName, int32 GuiTicks, FTeamName TeamName, FDecorate Decorate) const;
};
