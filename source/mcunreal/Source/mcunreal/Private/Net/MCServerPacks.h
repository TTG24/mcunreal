// MCServerPacks.h: packs that a server sends or the player chose: loads them, and gives their pictures, models, sounds and words before our own.
#pragma once

#include "CoreMinimal.h"
#include "Sound/MCSoundEngine.h"

class UMCConnection;

int32 MCOwnWorldPort();
FString MCOwnWorldKey(); // "127.0.0.1:<port>", as GMCServerPacks.ServerKey holds it

namespace GMCServerPackIds
{
	constexpr uint8 PLAY_SB_RESOURCE_PACK = 0x32;
	constexpr uint8 PLAY_CB_RESOURCE_PACK_POP = 0x52;
	constexpr uint8 PLAY_CB_RESOURCE_PACK_PUSH = 0x53;
}

namespace GMCServerPackAction
{
	constexpr int32 SUCCESSFULLY_LOADED = 0, DECLINED = 1, FAILED_DOWNLOAD = 2, ACCEPTED = 3, DOWNLOADED = 4, INVALID_URL = 5, FAILED_RELOAD = 6, DISCARDED = 7;
}

enum class EMCServerPackStatus : uint8 { Enabled = 0, Disabled = 1, Prompt = 2 };

enum class EMCServerPackPrompt : uint8 { Pending = 0, Allowed = 1, Declined = 2 };

struct FMCGMCServerPack
{
	TArray<uint8> Id;
	FString Url, Hash;
	FString Path;
	bool bPromptAccepted = false;
	int32 Removal = -1;            // removalReason: DOWNLOAD_FAILED, ACTIVATION_FAILED, DECLINED, DISCARDED, SERVER_REMOVED, SERVER_REPLACED; -1 = null
	uint8 Active = 0;              // activationStatus: 0 INACTIVE, 1 PENDING, 2 ACTIVE
	bool bToLoad = false, bToUnload = false; // packsToLoad / packsToUnload of the reload under way
	int32 DownloadStatus = 0;
	int32 Serial = 0;              // which ServerPackData this is: a download answers this very push, not a later one with the same id
	bool bDownloading = false;     // between its request and the end of its batch (the join timeout waits for it)
};

struct FMCGMCServerPackRequest
{
	TArray<uint8> Id;
	FString Url, Hash;
};

// One decoded pack texture override (BGRA top-down, PNG decoded by MCDecodePngToBGRA).
struct FMCGPackTexture
{
	int32 W = 0, H = 0;
	TArray<uint8> BGRA;
};

// All pack texture overrides, keyed by the full lowercase zip path "assets/<ns>/textures/....png".
// Rebuilt by every reload (MCPacks_Reload), the highest pack wins; sprites a pack's atlases/*.json takes from elsewhere are here under their own name (MCPackAtlas_Apply).
extern TMap<FString, FMCGPackTexture> GMCServerPackTextures;
extern TMap<FString, FString> GMCServerPackMeta; // the .mcmeta of those pictures as text, same keys

// Find an override by its path below assets/minecraft/ ("textures/gui/book.png"), other namespaces "ns:textures/...". Null when no pack provides it.
const FMCGPackTexture* MCGMCPackTextureFind(const FString& RelPath);
const FMCGPackTexture* MCPackWorldTexture(const FString& Name); // a world texture name: "mob/x" = textures/entity/x.png, "mob/ns:x" = the same of another namespace, "item/x" = textures/item/x.png

struct FMCGPackSoundReg
{
	bool bReplace = false;
	FString Subtitle;
	TArray<FMCSoundFile> Sounds;
};

extern TMap<FString, TArray<FMCGPackSoundReg>> GMCServerPackSounds;

extern TMap<FString, TArray<uint8>> GMCServerPackOgg;

extern TMap<FString, FString> GMCServerPackLang;
extern TMap<FString, FString> GMCServerPackLangOwn; // the same for the chosen language, above its translations
TArray<FString> MCPacks_Selected(); // options.resourcePacks
FString MCPacks_ListText(const TArray<FString>& Ids); // the same as text for the options
bool MCPacks_Range(const class FJsonObject& O, int32 LastPre, bool bPack, bool bNeedOld, int64& Lo, int64& Hi, bool* bNone, int32* LowestMajor); // PackFormat: the versions of a "pack" section or an overlay as major << 32 | minor; false = an error in them
void MCPacks_Reload();
void MCPacks_LoadNow();      // the first load, before anything is shown
bool MCPacks_OverlayUp();    // gui.overlay() != null: no handleKeybinds, no mouse and no typed text for screens

// Bumped by every ApplyPackSounds rebuild so the MCLang_ItemName cache (MCTooltip.cpp) drops its entries.
extern int32 GMCServerPackLangVersion;

extern TMap<FString, FString> GMCServerPackModelJson;

struct FMCGMCServerPacks
{
	TMap<FString, uint8> ServerStatus;
	FString ServerKey;                          // this connection's "host:port" key (serverData stand-in, CCPLI:189)
	UMCConnection* Conn = nullptr;
	EMCServerPackPrompt PromptStatus = EMCServerPackPrompt::Pending;
	TArray<FMCGMCServerPack> Packs;
	TArray<FMCGMCServerPackRequest> PromptRequests;
	bool bPromptRequired = false;               // required flag of the newest push (CCPLI:403,494)

	uint8 GetStatus(const FString& Key) const;
	void SetStatus(const FString& Key, uint8 Status);
	void BeginConnection(UMCConnection* InConn, const FString& Key, uint8 Status);
	void AddPromptRequest(const TArray<uint8>& Id, const FString& Url, const FString& Hash, bool bRequired); // CCPLI:398-405
	void ResolvePrompt(bool bYes);                              // the PackConfirmScreen result consumer (CCPLI:445-469)
	void Push(UMCConnection* InConn, const TArray<uint8>& Id, const FString& Url, const FString& Hash);
	void Pop(const TArray<uint8>* Id);
	void Allow(UMCConnection* InConn);
	void Reject();
	void TickDownloads(UMCConnection* InConn);
	void EndConnection();
	void RunUpdates();
	struct FGot { TArray<uint8> Id; int32 Serial = 0; FString Path; bool bFailed = false; }; void OnDownload(const TArray<FGot>& Got); // onDownload: the result of a whole batch
	void OnReloadSuccess(); void OnRecovery(); void OnRecoveryFailure(); // called by the reload
	void ApplyPackTextures();
	void ApplyPackSounds();                    // the same, after a change of the language
	TArray<FString> Source;                    // packSource: the files of the server's packs in use, lowest first
private:
	bool bHasUpdates = false, bPending = false, bFeedback = false; // createUpdateScheduler.hasUpdates, pendingReload != null, packFeedback answers the server
	void NeedUpdate(); void Respond(const TArray<uint8>& Id, int32 Action); void Accept(FMCGMCServerPack& P); void PushNew(FMCGMCServerPack&& P); bool UpdateDownloads(); void TriggerReload(); bool UseLoading(); void OnFailure(bool bRecovery);
};

extern FMCGMCServerPacks GMCServerPacks;