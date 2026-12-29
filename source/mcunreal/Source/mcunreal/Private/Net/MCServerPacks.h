// MCServerPacks.h: the resource packs in use: those of the options (PackRepository) and the server's (ServerPackManager, DownloadedPackSource), what the
// game takes from them, and the reload with its overlay (Minecraft.reloadResourcePacks). Atlases and single files: MCPackAtlas.h.
#pragma once

#include "CoreMinimal.h"
#include "Sound/MCSoundEngine.h" // FMCSoundFile: the sounds.json entry fields (Q266)

class UMCConnection;

// The own world's Paper server: 127.0.0.1, this port, its console on the next one. Tests pass -mc.worldport= to stay clear of a game being played.
int32 MCOwnWorldPort();
FString MCOwnWorldKey(); // "127.0.0.1:<port>", as GMCServerPacks.ServerKey holds it

// Play-phase resource pack ids (MCProtocol.h is frozen; counted from the m264 GameProtocols.java addPacket order):
// SERVERBOUND_RESOURCE_PACK at GameProtocols.java:119 -> SB order 50 -> 0x32 (anchor RENAME_ITEM :118 = 0x31 exists);
// CLIENTBOUND_RESOURCE_PACK_POP at :223 -> id = 223 - 141 = 0x52; PUSH at :224 -> 0x53 (anchor RESET_SCORE :222 = 0x51).
namespace GMCServerPackIds
{
	constexpr uint8 PLAY_SB_RESOURCE_PACK = 0x32;
	constexpr uint8 PLAY_CB_RESOURCE_PACK_POP = 0x52;
	constexpr uint8 PLAY_CB_RESOURCE_PACK_PUSH = 0x53;
}

// ServerboundResourcePackPacket.Action ordinals (m264 ServerboundResourcePackPacket.java:32-40).
namespace GMCServerPackAction
{
	constexpr int32 SUCCESSFULLY_LOADED = 0, DECLINED = 1, FAILED_DOWNLOAD = 2, ACCEPTED = 3, DOWNLOADED = 4, INVALID_URL = 5, FAILED_RELOAD = 6, DISCARDED = 7;
}

// ServerData.ServerPackStatus (c264 ServerData.java:139-142); a server defaults to PROMPT (ServerData.java:31).
enum class EMCServerPackStatus : uint8 { Enabled = 0, Disabled = 1, Prompt = 2 };

// ServerPackManager.PackPromptStatus (ServerPackManager.java:332-336); the manager starts PENDING (DownloadedPackSource.java:97).
enum class EMCServerPackPrompt : uint8 { Pending = 0, Allowed = 1, Declined = 2 };

// One pushed pack: ServerPackManager.ServerPackData (ServerPackManager.java:353-378).
struct FMCGMCServerPack
{
	TArray<uint8> Id;              // the 16 raw UUID bytes (UUIDUtil.STREAM_CODEC, ClientboundResourcePackPushPacket.java:18)
	FString Url, Hash;             // packet fields (ClientboundResourcePackPushPacket.java:20-23)
	FString Path;                  // downloaded zip path (ServerPackData.path, ServerPackManager.java:357, set in onDownload :189)
	bool bPromptAccepted = false;  // promptAccepted (ServerPackManager.java:361, set by acceptPack :85-88)
	int32 Removal = -1;            // removalReason: DOWNLOAD_FAILED, ACTIVATION_FAILED, DECLINED, DISCARDED, SERVER_REMOVED, SERVER_REPLACED; -1 = null
	uint8 Active = 0;              // activationStatus: 0 INACTIVE, 1 PENDING, 2 ACTIVE
	bool bToLoad = false, bToUnload = false; // packsToLoad / packsToUnload of the reload under way
	int32 DownloadStatus = 0;      // 0 REQUESTED / 1 PENDING / 2 DONE (ServerPackManager.java:326-330)
	int32 Serial = 0;              // which ServerPackData this is: a download answers this very push, not a later one with the same id
	bool bDownloading = false;     // between its request and the end of its batch (the join timeout waits for it)
};

// A screen wait: PackConfirmScreen.PendingRequest (ClientCommonPacketListenerImpl.java:497-498).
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

// One sounds.json registration (SoundEventRegistration, built by SoundEventRegistrationSerializer.java:22-62).
struct FMCGPackSoundReg
{
	bool bReplace = false;         // "replace", default false (SoundEventRegistrationSerializer.java:24)
	FString Subtitle;              // "subtitle", null -> empty (SoundEventRegistrationSerializer.java:25)
	TArray<FMCSoundFile> Sounds;   // the "sounds" list (:30-47), defaults volume/pitch 1, weight 1, attenuation 16 (:39,52-60)
};

// Pack sound registrations keyed by the lowercase Identifier "ns/event" (SoundManager.java:90), in Packs
// order (ascending priority). The engine merges them with the vanilla events at lookup (MCSoundEngine.cpp).
extern TMap<FString, TArray<FMCGPackSoundReg>> GMCServerPackSounds;

// Every .ogg below any namespace's sounds/ folder of an accepted pack, keyed by the lowercase Identifier
// "ns/sounds/x.ogg" (Sound.SOUND_LISTER = FileToIdConverter("sounds", ".ogg"), Sound.java:12; the cache is
// SoundManager.java:255 listMatchingResources). The sound engine reads these instead of the disk files.
extern TMap<FString, TArray<uint8>> GMCServerPackOgg;

// en_us.json translation overrides, Packs order with the last (highest) pack winning (ClientLanguage.java:57-71:
// the stack puts vanilla first, then each pack overwrites). Empty = the generated vanilla table is used.
extern TMap<FString, FString> GMCServerPackLang;
extern TMap<FString, FString> GMCServerPackLangOwn; // the same for the chosen language, above its translations
TArray<FString> MCPacks_Selected(); // options.resourcePacks
FString MCPacks_ListText(const TArray<FString>& Ids); // the same as text for the options
bool MCPacks_Range(const class FJsonObject& O, int32 LastPre, bool bPack, bool bNeedOld, int64& Lo, int64& Hi, bool* bNone, int32* LowestMajor); // PackFormat: the versions of a "pack" section or an overlay as major << 32 | minor; false = an error in them
void MCPacks_Reload();       // Minecraft.reloadResourcePacks (F3+T): behind the loading overlay, over several frames
void MCPacks_LoadNow();      // the first load, before anything is shown
bool MCPacks_OverlayUp();    // gui.overlay() != null: no handleKeybinds, no mouse and no typed text for screens

// Bumped by every ApplyPackSounds rebuild so the MCLang_ItemName cache (MCTooltip.cpp) drops its entries.
extern int32 GMCServerPackLangVersion;

// Q515: assets/<ns>/items/**.json and assets/<ns>/models/**.json kept as text (the model loader reads them later,
// World/MCPackModels.cpp), keyed by the lowercase "<namespace>:<path below items or models, without .json>"
// (the models lister is FileToIdConverter.json("models"), ModelManager.java:61,150-173; the items lister the same
// below items/). Rebuilt from scratch in Packs order (a higher pack wins, ApplyPackTextures) and emptied with the
// same clearing; MCPackModels_Clear drops the baked model cache there too.
extern TMap<FString, FString> GMCServerPackModelJson;

struct FMCGMCServerPacks
{
	// Per-server pack status keyed by "host:port" — FMCServerEntry has no pack field (MCMainMenu.h:81-97, frozen),
	// so the setResourcePackStatus calls of the confirm result (ClientCommonPacketListenerImpl.java:450,459) and the
	// ServerList.saveSingleServer persistence (:467-469) live here, in memory only.
	TMap<FString, uint8> ServerStatus;
	FString ServerKey;                          // this connection's "host:port" key (serverData stand-in, CCPLI:189)
	UMCConnection* Conn = nullptr;              // the feedback sender connection (DownloadedPackSource.java:353-355)
	EMCServerPackPrompt PromptStatus = EMCServerPackPrompt::Pending; // packPromptStatus (ServerPackManager.java:20, initial PENDING DownloadedPackSource.java:97)
	TArray<FMCGMCServerPack> Packs;             // the packs list (ServerPackManager.java:21)
	TArray<FMCGMCServerPackRequest> PromptRequests; // PackConfirmScreen.requests (CCPLI:434, accumulated by addOrUpdatePackPrompt :398-405)
	bool bPromptRequired = false;               // required flag of the newest push (CCPLI:403,494)

	uint8 GetStatus(const FString& Key) const;                  // ServerData.getResourcePackStatus, default PROMPT (ServerData.java:31,56)
	void SetStatus(const FString& Key, uint8 Status);           // ServerData.setResourcePackStatus (CCPLI:450,459)
	void BeginConnection(UMCConnection* InConn, const FString& Key, uint8 Status); // ConnectScreen.java:136 configureForServerControl + convertPackStatus (:185-191)
	void AddPromptRequest(const TArray<uint8>& Id, const FString& Url, const FString& Hash, bool bRequired); // CCPLI:398-405
	void ResolvePrompt(bool bYes);                              // the PackConfirmScreen result consumer (CCPLI:445-469)
	void Push(UMCConnection* InConn, const TArray<uint8>& Id, const FString& Url, const FString& Hash); // ServerPackManager.pushPack (:49-55) + pushNewPack (:75-83)
	void Pop(const TArray<uint8>* Id);                          // CCPLI.handleResourcePackPop (:198-201) -> popPack (:100-106) / popAll (:108-114); SERVER_REMOVED gets no server response (:343)
	void Allow(UMCConnection* InConn);                          // allowServerPacks (ServerPackManager.java:116-126)
	void Reject();                                              // rejectServerPacks (ServerPackManager.java:128-138): no server response either
	void TickDownloads(UMCConnection* InConn);                  // updateDownloads (ServerPackManager.java:199-227): REQUESTED + accepted packs start downloading
	void EndConnection();                      // DownloadedPackSource.cleanupAfterDisconnect: the server's packs go
	void RunUpdates();                         // ServerPackManager.tick as often as something changed
	struct FGot { TArray<uint8> Id; int32 Serial = 0; FString Path; bool bFailed = false; }; void OnDownload(const TArray<FGot>& Got); // onDownload: the result of a whole batch
	void OnReloadSuccess(); void OnRecovery(); void OnRecoveryFailure(); // called by the reload
	void ApplyPackTextures();                  // Minecraft.reloadResourcePacks
	void ApplyPackSounds();                    // the same, after a change of the language
	TArray<FString> Source;                    // packSource: the files of the server's packs in use, lowest first
private:
	bool bHasUpdates = false, bPending = false, bFeedback = false; // createUpdateScheduler.hasUpdates, pendingReload != null, packFeedback answers the server
	void NeedUpdate(); void Respond(const TArray<uint8>& Id, int32 Action); void Accept(FMCGMCServerPack& P); void PushNew(FMCGMCServerPack&& P); bool UpdateDownloads(); void TriggerReload(); bool UseLoading(); void OnFailure(bool bRecovery);
};

extern FMCGMCServerPacks GMCServerPacks;