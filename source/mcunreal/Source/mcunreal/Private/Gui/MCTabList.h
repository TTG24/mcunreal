// Everybody on the server: names, ping, hearts; shown while Tab is held.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCSignedChat.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCScoreboard.h"
#include "Gui/MCTabScore.h"
#include "Net/MCBuffer.h"

int32 MCText_Compare(const FString& A, const FString& B);
int32 MCText_CompareLoose(const FString& A, const FString& B);

struct FMCTabList
{
	struct FEntry
	{
		FGuid Id;
		FString Name;
		FString SkinTexture;
		int32 GameMode = 0;
		int32 Latency = 0;
		int32 ListOrder = 0;
		bool bListed = false;
		bool bShowHat = true;
		FMCRichText Display;
		FMCChatKey Chat; FString SkinSignature;
		bool bHasDisplay = false;
	};

	TMap<FGuid, FEntry> Seen;
	const FEntry* Known(const FGuid& Id) const { const FEntry* E = Find(Id); return E ? E : Seen.Find(Id); } // for a player that stands there: his name and skin stay when he is taken out of the list, as plugins do with their figures right after placing them
	TMap<FString, FGuid> Discovered;
	void SeeEntity(const FGuid& Id) { if (const FEntry* E = Find(Id)) Seen.Add(Id, *E); }
	TArray<FEntry> Entries;
	FMCRichText Header;
	FMCRichText Footer;
	bool bHasHeader = false;
	bool bHasFooter = false;

	void ReadUpdate(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void ReadRemove(FMCReader& R);
	void ReadHeaderFooter(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	mutable TMap<FGuid, FMCTabHealth> HealthStates;
	bool bVisible = false;
	void Reset();
	const FEntry* Find(const FGuid& Id) const;
	void SetVisible(bool bNow, TFunctionRef<FString(const FString&)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate);
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bShowHeads, const FMCScoreboard& Board, const FString* ListObjectiveName, int32 GuiTicks, TFunctionRef<FString(const FString& Name)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate) const;
};