// What the player does, told to the server.
#include "Net/MCConnection.h"
#include "Gui/MCCommandParse.h"
#include "MCUnreal.h"
#include "Net/MCCommandTree.h"
#include "Net/MCItemHash.h"
#include "Net/MCSignedChat.h"
#include "Gui/MCDebugCharts.h"
#include "Gui/MCServerDebug.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"

extern bool GMCF3Open;
using namespace MCWire;
using C = UMCConnection;
using P = FMCPacket;

// ---- moving and doing ----

void C::SendMovePlayerRot(float Yaw, float Pitch, bool bOnGround) { Send(P(Out::MoveTurn).Real(Yaw, Pitch).Byte((bOnGround ? 1 : 0) + (bClientHorizontalCollision ? 2 : 0))); }
void C::SendPlayerCommand(EPlayerCommand Action, int32 Data) { Send(P(Out::SelfAct).Num(JoinGamePlayerId, Action, Data)); }
void C::SendPlayerInput(uint8 Keys) { Send(P(Out::Keys).Byte(Keys)); }
void C::SendPlayerAbilities(bool bFlying) { Send(P(Out::Abilities).Byte(bFlying ? 2 : 0)); }
void C::SendPlayerAction(uint8 Action, int32 X, int32 Y, int32 Z, int8 Face, int32 Sequence) { Send(P(Out::Dig).Byte(Action).Block(X, Y, Z).Byte(Face).Num(Sequence)); }
void C::SendUseItemsOn(int32 X, int32 Y, int32 Z, int8 Face, uint8 Hand, float InX, float InY, float InZ, bool bInside, bool bBorder, int32 Sequence) { Send(P(Out::UseOn).Byte(Hand).Block(X, Y, Z).Byte(Face).Real(InX, InY, InZ).Yes(bInside, bBorder).Num(Sequence)); }
void C::SendUseItem(uint8 Hand, int32 Sequence, float Yaw, float Pitch) { Send(P(Out::Use).Num(Hand, Sequence).Real(Yaw, Pitch)); }
void C::SendAttack(int32 Eid) { Send(P(Out::Attack).Num(Eid)); }
void C::SendPunch() { Send(P(Out::Punch)); }
void C::SendSetCarriedItem(int16 Slot) { P K(Out::HeldSlot); K.W.WriteShort(Slot); Send(K); }

// A small direction in six bytes: 15 bits an axis as a share of the longest one, which goes in front, rounded up. Its two lowest bits stand beside the axes, with a third that says whether the rest follows.
static void WriteSmall(FMCWriter& W, FVector V)
{
	constexpr double Most = 1.7179869183e10, Least = 1.0 / 32766; for (int32 A = 0; A < 3; ++A) V[A] = FMath::IsFinite(V[A]) ? FMath::Clamp(V[A], -Most, Most) : 0;
	const double Longest = V.GetAbsMax(); if (Longest < Least) { W.WriteByte(0); return; }
	const uint64 Long = (uint64)FMath::CeilToDouble(Longest); const bool bMore = Long > 3; uint64 All = (Long & 3) | (uint64)bMore << 2;
	for (int32 A = 0; A < 3; ++A) All |= (uint64)FMath::RoundToDouble((V[A] / Long + 1) * 16383) << (3 + 15 * A);
	W.WriteByte((int8)All); W.WriteByte((int8)(All >> 8)); W.WriteUInt((uint32)(All >> 16)); if (bMore) W.WriteVarInt((int32)(Long >> 2));
}
void C::SendInteract(int32 Eid, uint8 Hand, double X, double Y, double Z, bool bShift) { P K(Out::Interact); K.Num(Eid, Hand); WriteSmall(K.W, FVector(X, Y, Z)); Send(K.Yes(bShift)); }

// ---- menus ----

void C::SendContainerClick(int32 Menu, int32 StateId, int32 Slot, int8 Button, int32 Input, const TArray<TPair<int32, FMCHudState::FSlot>>& Changed, const FMCHudState::FSlot& Carried)
{
	P K(Out::MenuClick); K.Num(Menu, StateId).W.WriteShort((int16)Slot); K.Byte(Button).Num(Input, Changed.Num()); // what the client expects to find after the click: the server sends only what is different
	for (const auto& S : Changed) { K.W.WriteShort((int16)S.Key); MCItemHash_WriteStack(K.W, S.Value); } MCItemHash_WriteStack(K.W, Carried); Send(K);
}
void C::SendSetCreativeModeSlot(int16 Slot, const FMCHudState::FSlot& Stack)
{
	P K(Out::CreativeSlot); K.W.WriteShort(Slot); FString Doubt; if (MCItemHash_WriteUntrusted(K.W, Stack, Doubt)) { Send(K); return; }
	UE_LOG(LogMCUnreal, Warning, TEXT("CREATIVE: slot %d not sent, the stack is not certain: %s of %s"), Slot, *Doubt, *MCItemModels::NameOf(Stack.ItemId)); // one that the server cannot read would end the connection
}
void C::SendContainerClose(int32 Menu) { Send(P(Out::MenuClose).Num(Menu)); }
void C::SendContainerButtonClick(int32 Menu, int32 Button) { Send(P(Out::MenuButton).Num(Menu, Button)); }
void C::SendContainerSlotStateChanged(int32 Slot, int32 Menu, bool bEnabled) { Send(P(Out::MenuSlotState).Num(Slot, Menu).Yes(bEnabled)); }
void C::SendRenameItem(const FString& Name) { Send(P(Out::ItemName).Text(Name)); }
void C::SendSelectTrade(int32 Trade) { Send(P(Out::Trade).Num(Trade)); }
void C::SendSetBeacon(int32 First, int32 Second) { P K(Out::Beacon); for (const int32 Effect : { First, Second }) { K.Yes(Effect != 0); if (Effect) K.Num(Effect); } Send(K); }

// ---- words ----

void C::SendChat(const FString& Message) { P K(Out::Chat); GMCSignedChat.WriteChat(K.W, Message); Send(K); }
void C::SendChatCommand(const FString& Command, bool bUnattended)
{
	constexpr int32 MessageKind = 33; TArray<TPair<FString, FString>> Signed; // words that others will read as the player's are signed like chat
	if (!bUnattended) { FMCParseResult Parsed; GMC_ParseCommand(GMCCommandTree, Command, Parsed, false); for (const FMCParseNode& N : Parsed.Nodes) if (N.ArgTypeId == MessageKind && GMCCommandTree.Nodes.IsValidIndex(N.NodeIndex)) Signed.Emplace(GMCCommandTree.Nodes[N.NodeIndex].Name, N.Text); }
	if (!Signed.Num()) { Send(P(Out::Command).Text(Command, 32767)); return; } P K(Out::CommandSigned); GMCSignedChat.WriteCommand(K.W, Command, Signed); Send(K);
}
void C::SendEditBook(int32 Slot, const TArray<FString>& Pages, bool bSign, const FString& Title)
{
	const int32 Num = FMath::Min(Pages.Num(), 100); P K(Out::Book); K.Num(Slot, Num); for (int32 I = 0; I < Num; ++I) K.Text(Pages[I], 1024); K.Yes(bSign); if (bSign) K.Text(Title, 32); Send(K);
}
void C::SendSignUpdate(int32 X, int32 Y, int32 Z, bool bFront, const TArray<FString>& Lines) { P K(Out::Sign); K.Block(X, Y, Z); for (int32 I = 0; I < 4; ++I) K.Text(Lines.IsValidIndex(I) ? Lines[I] : FString(), 384); Send(K.Byte(bFront)); }
void C::SendSeenAdvancements(const FString& Tab, bool bClosed) { P K(Out::AdvancementTab); K.Yes(bClosed); if (!bClosed) K.Text(Tab); Send(K); }

// ---- the line, and questions ----

void C::SendPong(uint8 Id, int32 Number) { P K(Id); K.W.WriteInt(Number); Send(K); }
void C::SendPingRequest(int64 Time) { P K(Out::PingAsk); K.W.WriteLong(Time); Send(K); }
void C::SendPlayerLoaded() { Send(P(Out::Loaded)); }
void C::SendClientCommand(int32 What) { Send(P(Out::Request).Num(What)); }
void C::QueryEntityTag(int32 Eid, TFunction<void(const FNbtTag*)> Then) { OnAnswer = MoveTemp(Then); Send(P(Out::EntityTagAsk).Num(++Question, Eid)); }
void C::QueryBlockEntityTag(int32 X, int32 Y, int32 Z, TFunction<void(const FNbtTag*)> Then) { OnAnswer = MoveTemp(Then); Send(P(Out::BlockTagAsk).Num(++Question).Block(X, Y, Z)); }

void C::TickDebug(double Now) // which of its inner values the server should send, for the pictures of F3
{
	GMCServerDebug.Tick(*this, GMCF3Open); if (MCDChart_ShowFps() == bAsksTicks) return; bAsksTicks = !bAsksTicks; P K(Out::DebugWants); K.Num(bAsksTicks); if (bAsksTicks) K.Num(0); Send(K); // 0: how long its ticks take. The others are for developers of the game itself
}
