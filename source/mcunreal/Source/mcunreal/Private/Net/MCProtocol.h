// MCProtocol.h: what both sides have to agree on: the version, and the number of every packet by phase and direction ("In" comes from the server, "Out" goes to it).
#pragma once

#define MC_VERSION_NAME TEXT("26.4.1")

namespace MCWire
{
	constexpr int32 Protocol = 779, World = 5141; // World: the version of saved worlds and of data in them

	enum EWhy : int32 { ToStatus = 1, ToPlay = 2, ToPlayMovedHere = 3 };  // what a connection is for
	enum EOption : uint8 { Secret = 1, Packed = 2 };                      // how the bytes travel after the login
	enum EMode : uint8 { Survival, Creative, Adventure, Spectator };
	enum EDig : uint8 { DigStart, DigOtherSide, DigStop, DigDone };
	enum ESide : uint8 { Down, Up, North, South, West, East };

	namespace LoginIn { enum : uint8 { Leave, Key, Done, Threshold, Question, CookieAsk, Options }; }
	namespace LoginOut { enum : uint8 { Hello, Key, Answer, Ready, Cookie, OptionsSet }; }

	namespace SetupIn { enum : uint8 { CookieAsk, Channel, Leave, Done, Alive, Ping, ChatReset, Registry, PackRemove, PackAdd, Shaders, CookieKeep, Transfer, Features, Tags, KnownPacks, ReportDetails, Links, DialogClose, Dialog, Conduct, Commands }; }
	namespace SetupOut { enum : uint8 { Options, Cookie, Channel, Done, Alive, Pong, Pack, KnownPacks, DialogClick, ConductAccept }; }

	namespace In
	{
		enum : uint8
		{
			Bundle = 0x00, EntityNew, EntityPush, EntityAct, Statistics, BlockAnswer, BlockCracks, BlockData, BlockAct, BlockNew, BossBar, Difficulty, ChunksDone, ChunksBegin, ChunkBiomes, TitleClear,
			Suggestions = 0x10, Commands, MenuClose, MenuAll, MenuValue, MenuSlot, CookieAsk, Cooldown, ChatWords, Channel, EntityDamage, DebugBlock, DebugChunk, DebugEntity, DebugEvent, DebugTimes,
			ChatRemove = 0x20, Leave, ChatAs, EntityEvent, EntityPlace, Explosion, BlockPassing, ChunkForget, GameEvent, RuleValues, TestMark, MenuMount, EntityHurt, Border, Alive, Chunk,
			WorldEvent = 0x30, Particles, Light, Join, DiskFull, Map, Trades, EntityStep, EntityStepTurn, CartPath, EntityTurn, VehicleMove, BookOpen, MenuOpen, SignOpen, Ping,
			Pong = 0x40, RecipeGhost, Abilities, ChatPlayer, FightEnd, FightBegin, Killed, TabRemove, TabUpdate, LookAt, SelfPlace, SelfTurn, RecipesAdd, RecipesRemove, RecipesSettings, EntityGone,
			EffectEnd = 0x50, ScoreReset, PackRemove, PackAdd, Shaders, Respawn, EntityHead, BlocksNew, AdvancementTab, ServerData, ActionBar, BorderCenter, BorderMove, BorderSize, BorderWarnTime, BorderWarnFar,
			Camera = 0x60, ViewCenter, ViewDistance, Cursor, SpawnPoint, ScoreShow, EntityValues, EntityLeash, EntityMotion, EntityWears, Experience, Health, HeldSlot, ScoreGoal, Riders, OwnSlot,
			Team = 0x70, Score, TickDistance, Subtitle, Time, Title, TitleTimes, SoundEntity, Sound, SetupAgain, SoundStop, CookieKeep, EntitySwing, ChatServer, TabTexts, TagAnswer,
			ItemTaken = 0x80, EntityTeleport, TestWords, TickRate, TickSteps, Transfer, Advancements, Attributes, Effect, Recipes, Tags, Thrust, ReportDetails, Links, Waypoint, DialogClose,
			Dialog = 0x90, Count
		};
	}
	namespace Out
	{
		enum : uint8
		{
			PlaceTaken = 0x00, Attack = 0x01, BlockTagAsk = 0x02, Command = 0x07, CommandSigned = 0x08, Chat = 0x09, ChunksTaken = 0x0B, Request = 0x0C, TickEnd = 0x0D, Options = 0x0E, SuggestAsk = 0x0F,
			SetupTaken = 0x10, MenuButton = 0x11, MenuClick = 0x12, MenuClose = 0x13, MenuSlotState = 0x14, Cookie = 0x15, Channel = 0x16, DebugWants = 0x17, Book = 0x18, EntityTagAsk = 0x19, Interact = 0x1A, Alive = 0x1C, MovePlace = 0x1E, MoveBoth = 0x1F,
			MoveTurn = 0x20, MoveGround = 0x21, MoveVehicle = 0x22, PickBlock = 0x24, PickEntity = 0x25, PingAsk = 0x26, Abilities = 0x28, Dig = 0x29, SelfAct = 0x2A, Keys = 0x2B, Loaded = 0x2C, Pong = 0x2D, Punch = 0x2E,
			ItemName = 0x31, Pack = 0x32, AdvancementTab = 0x33, Trade = 0x34, Beacon = 0x35, HeldSlot = 0x36, CreativeSlot = 0x39, RulesSet = 0x3A, Sign = 0x3E, UseOn = 0x42, Use = 0x43
		};
	}
}

// The clock of the world as the server runs it: how fast, and whether it stands still.
struct FMCWorldPace
{
	float TickRate = 20; bool bFrozen = false; int32 StepsLeft = 0; // Steps: ticks that still run while it is frozen
	bool RunsNormally() const { return bRuns; } bool IsSteppingForward() const { return StepsLeft > 0; }
	void Tick() { bRuns = !bFrozen || StepsLeft > 0; StepsLeft = FMath::Max(StepsLeft - 1, 0); }
	bool StandsStill(int32 Eid, int32 OwnEid, const TArray<int32>& Carriers) const { return !bRuns && Eid != OwnEid && !Carriers.Contains(Eid); } // the player and what carries them always move
private:
	bool bRuns = true;
};
extern FMCWorldPace GMCPace;
