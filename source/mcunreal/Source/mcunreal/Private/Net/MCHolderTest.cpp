// Test commands for data that no command of a server can make: a song or a painting written in place on an item, and one on a painting that hangs.
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Gui/MCHudState.h"
#include "Gui/MCItemValues.h"
#include "Net/MCConnection.h"
#include "Net/MCItemHash.h"
#include "Net/MCRegistryData.h"
#include "World/MCItemModels.h"
#include "MCUnreal.h"

bool MCConnection_StackFromPatch(const UMCConnection* Conn, int32 ItemId, int32 Count, const TArray<uint8>& Patch, FMCHudState::FSlot& Out);
UMCConnection* MCSound_Connection();

static TArray<uint8> MCHoldT_Hex(const FString& S) { TArray<uint8> B; B.SetNumUninitialized(S.Len() / 2); HexToBytes(S, B.GetData()); return B; }
static FAutoConsoleCommand MCHoldTSlot(TEXT("mc.test.slothex"), TEXT("mc.test.slothex SLOT ITEM HEX: a stack with these patch bytes in a slot of the inventory (0-45)"), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A)
{
	if (A.Num() < 3) return; const int32 Slot = FMath::Clamp(FCString::Atoi(*A[0]), 0, 45); const TArray<uint8> P = MCHoldT_Hex(A[2]); FMCHudState::FSlot S; const bool bOk = MCConnection_StackFromPatch(MCSound_Connection(), MCItemModels::IdOf(A[1]), 1, P, S); if (bOk) GMCHudState.Inventory[Slot] = S;
	FMCHashedPatch H; const bool bHash = MCItemHash_Patch(P, H); UE_LOG(LogMCUnreal, Log, TEXT("SLOTHEX %s: read %d, kept %d of %d bytes the same %d, hashed %d"), *A[1], bOk, S.Ext.Patch.Num(), P.Num(), S.Ext.Patch == P, bHash);
}));
static FAutoConsoleCommand MCHoldTMeta(TEXT("mc.test.metahex"), TEXT("mc.test.metahex EID HEX: a frame of entity data for an entity"), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A)
{
	UMCConnection* C = MCSound_Connection(); FMCEntityRecord* E = A.Num() > 1 && C ? C->EntityStore.Find(FCString::Atoi(*A[0])) : nullptr; if (!E) { UE_LOG(LogMCUnreal, Log, TEXT("METAHEX no entity")); return; }
	const TArray<uint8> B = MCHoldT_Hex(A[1]); FMCReader R(B.GetData(), B.Num()); const bool bOk = FMCEntityStore::ReadMetadataFrame(R, *E, C->EntityStore.Registries); UE_LOG(LogMCUnreal, Log, TEXT("METAHEX %s: %d, %d bytes left"), *E->TypeName, bOk, R.Remaining());
}));
static FAutoConsoleCommand MCHoldTInv(TEXT("mc.test.slotinfo"), TEXT("mc.test.slotinfo SLOT: the holders of a stack"), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A)
{
	const FMCHudState::FSlot& S = GMCHudState.Inventory[A.Num() ? FMath::Clamp(FCString::Atoi(*A[0]), 0, 45) : 36]; const FNbtTag* M = MCReg_Find(TEXT("trim_material"), S.Ext.TrimMaterial), *P = MCReg_Find(TEXT("trim_pattern"), S.Ext.TrimPattern), *I = MCReg_At(TEXT("instrument"), S.Ext.Instrument);
	UE_LOG(LogMCUnreal, Log, TEXT("SLOTINFO %s x%d trim %s (%s) %s (%s) instrument %d (%s)"), *MCItemModels::NameOf(S.ItemId), S.Count, *S.Ext.TrimMaterial, *MCReg_Str(M, TEXT("palette_id")), *S.Ext.TrimPattern, *MCReg_Str(P, TEXT("asset_id")), S.Ext.Instrument, *MCReg_Sound(I, TEXT("sound_event")));
}));
