// MCServerPacks.h: packs that a server sends or the player chose: loads them, and gives their pictures, models, sounds and words before our own.
#pragma once

#include "CoreMinimal.h"
#include "Sound/MCSoundEngine.h"

class UMCConnection;

int32 MCOwnWorldPort();
FString MCOwnWorldKey(); // "127.0.0.1:<port>", as GMCServerPacks.ServerKey holds it

namespace MCPackSays { enum : int32 { Loaded, Declined, NoDownload, Accepted, Downloaded, BadAddress, NoReload, Dropped }; } // the answers that a server gets about a pack

enum class EMCServerPackStatus : uint8 { Enabled = 0, Disabled = 1, Prompt = 2 }; // what the player has said about the packs of a server

struct FMCServerPack // one that a server wants the player to have
{
	enum EStage : uint8 { Asked, Fetching, Here, InUse }; // Asked: the player has not said yes yet, or its turn to be fetched has not come
	TArray<uint8> Id; FString Url, Hash, Path; int32 Serial = 0; EStage Stage = Asked; bool bAgreed = false;
};

// One decoded pack texture override (BGRA top-down, PNG decoded by MCDecodePngToBGRA).
struct FMCPackTexture
{
	int32 W = 0, H = 0;
	TArray<uint8> BGRA;
};

// All pack texture overrides, keyed by the full lowercase zip path "assets/<ns>/textures/....png".
// Rebuilt by every reload (MCPacks_Reload), the highest pack wins; sprites a pack's atlases/*.json takes from elsewhere are here under their own name (MCPackAtlas_Apply).
extern TMap<FString, FMCPackTexture> GMCServerPackTextures;
extern TMap<FString, FString> GMCServerPackMeta; // the .mcmeta of those pictures as text, same keys

// Find an override by its path below assets/minecraft/ ("textures/gui/book.png"), other namespaces "ns:textures/...". Null when no pack provides it.
const FMCPackTexture* MCPack_Texture(const FString& RelPath);
const FMCPackTexture* MCPackWorldTexture(const FString& Name); // a world texture name: "mob/x" = textures/entity/x.png, "mob/ns:x" = the same of another namespace, "item/x" = textures/item/x.png

struct FMCPackSound
{
	bool bReplace = false;
	FString Subtitle;
	TArray<FMCSoundFile> Sounds;
};

extern TMap<FString, TArray<FMCPackSound>> GMCServerPackSounds;

extern TMap<FString, TArray<uint8>> GMCServerPackOgg;

extern TMap<FString, FString> GMCServerPackLang;
extern TMap<FString, FString> GMCServerPackLangOwn; // the same for the chosen language, above its translations
TArray<FString> MCPacks_Selected();
FString MCPacks_ListText(const TArray<FString>& Ids); // the same as text for the options
bool MCPacks_Range(const class FJsonObject& O, int32 LastPre, bool bPack, bool bNeedOld, int64& Lo, int64& Hi, bool* bNone, int32* LowestMajor); // the versions of a "pack" section or an overlay as major << 32 | minor; false = an error in them
void MCPacks_Reload();
void MCPacks_LoadNow();      // the first load, before anything is shown
bool MCPacks_OverlayUp();    // gui.overlay() != null

// Bumped by every ApplyPackSounds rebuild so the MCLang_ItemName cache (MCTooltip.cpp) drops its entries.
extern int32 GMCServerPackLangVersion;

extern TMap<FString, FString> GMCServerPackModelJson;

void MCPacks_NeedTick();                                                                          // game thread: from now on Settle runs every frame

// The packs of the servers. The server says which ones it wants; Settle compares that with what is in use, fetches what is missing and loads the packs anew when the two differ.
struct FMCServerPackList
{
	TArray<FMCServerPack> Packs; TArray<FString> Source; FString ServerKey; UMCConnection* Conn = nullptr; // Source: the files in use, lowest first; ServerKey: "host:port" of the connection

	uint8 GetStatus(const FString& Key) const { const uint8* S = Status.Find(Key); return S ? *S : (uint8)EMCServerPackStatus::Prompt; }
	void SetStatus(const FString& Key, uint8 To) { Status.Add(Key, To); }
	void BeginConnection(UMCConnection* C, const FString& Key, uint8 Says); void EndConnection();

	void Push(UMCConnection* C, const TArray<uint8>& Id, const FString& Url, const FString& Hash); void Pop(const TArray<uint8>* Id); // null: all
	void AddPromptRequest(const TArray<uint8>& Id, const FString& Url, const FString& Hash, bool bMust); void ResolvePrompt(bool bYes); void Allow(UMCConnection* = nullptr);
	bool Fetching() const { return Packs.ContainsByPredicate([](const FMCServerPack& P) { return P.Stage == FMCServerPack::Fetching; }); }

	void TickDownloads(UMCConnection*) { Settle(); } void Settle();
	void ApplyPackTextures(); void ApplyPackSounds();                                             // something else about the packs has changed
	void Reloaded(bool bGood);                                                                    // called when loading is over
	void Fetched(int32 Serial, const FString& Path);                                              // empty: it could not be fetched
private:
	enum class ESays : uint8 { Nothing, Yes, No }; TMap<FString, uint8> Status; TArray<FMCServerPack> Waiting; ESays Says = ESays::Nothing; bool bMust = false, bAnswers = false, bDirty = false, bLoading = false; // Waiting: behind the question to the player
	void Answer(const FMCServerPack& P, int32 What); void Add(FMCServerPack&& P);
};
extern FMCServerPackList GMCServerPacks;
