#include "Net/MCChatPackets.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCServerPacks.h"
#include "Net/MCSignedChat.h"
#include "Player/MCOptions.h"

namespace
{
constexpr int32 SigSize = 256, Kept = 128; TArray<uint8> Known[Kept]; int32 NextNumber = 0; // the signatures seen last: the server names them by their place

bool Leave(UMCConnection& C, const TCHAR* Why) { C.Disconnect(MCLang(Why)); return true; }
TArray<uint8> ReadSignature(FMCReader& R) { const int32 At = R.ReadVarInt(); return !At ? R.ReadBytes(SigSize) : At > 0 && At <= Kept ? Known[At - 1] : TArray<uint8>(); }
void Remember(TArray<TArray<uint8>> New) // the newest to the front, the others move back
{
	TArray<TArray<uint8>> All; for (int32 I = New.Num() - 1; I >= 0; --I) All.AddUnique(New[I]); for (TArray<uint8>& Old : Known) if (Old.Num()) All.AddUnique(Old); for (int32 I = 0; I < Kept; ++I) Known[I] = All.IsValidIndex(I) ? All[I] : TArray<uint8>();
}
bool Blocked(const FGuid& Id) { const FMCSocialScreen& S = GMCGameScreens.Social; return Id.IsValid() && !(GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == Id) && (S.Hidden.Contains(Id) || S.Blocked.Contains(Id)); }
bool NoColors() { return GMCOptions.Get(TEXT("chatColors")) == 0; }
FMCRichText ReadText(FMCReader& R) { FNbtTag T; FMCNbt_ReadTag(R, T, true); return MCText_Read(T, NoColors()); }

// ---- the words around a message: "<name> text", "name whispers to you: text" ----
enum EArg : int32 { Sender, Target, Words }; struct FWrap { FString Key = TEXT("chat.type.text"); TArray<int32> Args = { Sender, Words }; FMCTextRun Look; };
FMCTextRun LookOf(const FNbtTag& Style) { FNbtTag T = Style; T.Compound.Remove(TEXT("translate")); T.Compound.Remove(TEXT("with")); const TUniquePtr<FNbtTag> X = MakeUnique<FNbtTag>(); X->Type = ENbtType::String; X->Str = TEXT("x"); T.Type = ENbtType::Compound; T.Compound.Add(TEXT("text"), MakeUnique<FNbtTag>(*X)); const FMCRichText Read = MCText_Read(T); return Read.Num() ? Read[0] : FMCTextRun(); }
FWrap BuiltIn(FString Name) // for a server that does not describe them
{
	Name.RemoveFromStart(TEXT("minecraft:")); FWrap W; if (Name == TEXT("emote_command")) W.Key = TEXT("chat.type.emote"); else if (Name == TEXT("say_command")) W.Key = TEXT("chat.type.announcement"); else if (Name.StartsWith(TEXT("team_msg_command"))) { W.Key = Name.EndsWith(TEXT("outgoing")) ? TEXT("chat.type.team.sent") : TEXT("chat.type.team.text"); W.Args = { Target, Sender, Words }; }
	else if (Name.StartsWith(TEXT("msg_command"))) { const bool bOut = Name.EndsWith(TEXT("outgoing")); W.Key = bOut ? TEXT("commands.message.display.outgoing") : TEXT("commands.message.display.incoming"); W.Args[0] = bOut ? Target : Sender; W.Look.bHasColor = W.Look.bItalic = true; W.Look.Color = 0xAAAAAA; } return W;
}
FWrap ReadWrap(UMCConnection& C, FMCReader& R)
{
	const int32 Id = R.ReadVarInt();
	if (!Id) // written out in the packet, once for the chat and once for the narrator
	{
		FWrap Out; for (int32 Turn = 0; Turn < 2; ++Turn) { FWrap W; W.Key = R.ReadUtf(); W.Args.Reset(); for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) W.Args.Add(R.ReadVarInt()); FNbtTag Style; FMCNbt_ReadTag(R, Style, true); if (Style.Type == ENbtType::Compound) W.Look = LookOf(Style); if (!Turn) Out = MoveTemp(W); } return Out;
	}
	const TArray<TPair<FString, FNbtTag>>* All = C.Registries.Find(TEXT("minecraft:chat_type")); if (!All || !All->IsValidIndex(Id - 1)) return FWrap(); const TPair<FString, FNbtTag>& E = (*All)[Id - 1]; const FNbtTag* Chat = E.Value.Type == ENbtType::Compound ? E.Value.Find(TEXT("chat")) : nullptr; const FNbtTag *Key = Chat ? Chat->Find(TEXT("translation_key")) : nullptr, *Args = Chat ? Chat->Find(TEXT("parameters")) : nullptr; if (!Key || !Args) return BuiltIn(E.Key);
	FWrap W; W.Key = Key->Str; W.Args.Reset(); for (const TUniquePtr<FNbtTag>& A : Args->List) W.Args.Add(A->Str == TEXT("sender") ? Sender : A->Str == TEXT("target") ? Target : Words); if (const FNbtTag* Style = Chat->Find(TEXT("style"))) W.Look = LookOf(*Style); return W;
}
FMCRichText Dress(UMCConnection& C, FMCReader& R, const FMCRichText& Said) // reads who speaks to whom, and puts the message between them
{
	const FWrap W = ReadWrap(C, R); FMCRichText Parts[3]; Parts[Words] = Said; Parts[Sender] = ReadText(R); if (R.ReadBool()) Parts[Target] = ReadText(R); TArray<FMCRichText> Args; for (const int32 A : W.Args) { FMCRichText Part = A >= 0 && A < 3 ? Parts[A] : FMCRichText(); for (FMCTextRun& Run : Part) { if (!Run.bHasColor && W.Look.bHasColor) { Run.bHasColor = true; Run.Color = W.Look.Color; } Run.bItalic |= W.Look.bItalic; Run.bBold |= W.Look.bBold; } Args.Add(MoveTemp(Part)); }
	return MCText_Fill(MCLang(*W.Key), Args, W.Look);
}

bool FromPlayer(FMCHud& Hud, UMCConnection& C, FMCReader& R)
{
	const int32 Number = NextNumber++; if (R.ReadVarInt() != Number) return Leave(C, TEXT("multiplayer.disconnect.bad_chat_index")); // one is missing
	const FGuid Who = R.ReadUUID(); const int32 Index = R.ReadVarInt(); FMCChat::FMsg M; if (R.ReadBool()) M.Sig = R.ReadBytes(SigSize); const TArray<uint8> Raw = M.Sig; const FString Signed = R.ReadUtf(256); const int64 Time = R.ReadLong(), Salt = R.ReadLong();
	TArray<TArray<uint8>> Seen; for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) { Seen.Add(ReadSignature(R)); if (!Seen.Last().Num()) return Leave(C, TEXT("multiplayer.disconnect.invalid_packet")); }
	FMCRichText Said = MCPlainText(Signed); bool bStyled = false; if (R.ReadBool()) { Said = ReadText(R); for (const FMCTextRun& Run : Said) bStyled |= Run.Font != 0; } enum EFilter { Pass, All, Partly }; const int32 Filter = R.ReadVarInt(); if (Filter == Partly) R.Skip(R.ReadVarInt());
	FMCTabList::FEntry* From = Hud.Tab.Entries.FindByPredicate([&Who](const FMCTabList::FEntry& E) { return E.Id == Who; }); bool bWrong = !From; if (From && From->Chat.Has()) bWrong = !GMCSignedChat.Verify(From->Chat, Who, Index, Salt, Time, Signed, Seen, M.Sig); else if (From) { bWrong = GMCSignedChat.bEnforced; M.Sig.Reset(); }
	if (bWrong) { Said = MCPlainText(MCLang(TEXT("chat.validation_error"))); for (FMCTextRun& Run : Said) { Run.bHasColor = Run.bItalic = true; Run.Color = 0xFF5555; } } M.Text = Dress(C, R, Said); if (Raw.Num()) Seen.Add(Raw); Remember(MoveTemp(Seen));
	const bool bMayShow = !Blocked(Who) && MCChat_Allows(false); if (bWrong) { GMCSignedChat.Processed(Raw, false); M.Sig.Reset(); M.Tag = FMCChat::Error; if (bMayShow) Hud.Chat.Hear(MoveTemp(M)); return true; }
	constexpr int64 TooOld = 7 * 60 * 1000; const int64 Now = (int64)(FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds(); const bool bOwn = Who == C.GetProfileId() && GMCServerPacks.ServerKey == MCOwnWorldKey(); if (!bOwn) M.Tag = !M.Sig.Num() || Now > Time + TooOld ? FMCChat::NotSecure : bStyled || !MCTextString(M.Text).Contains(Signed, ESearchCase::CaseSensitive) ? FMCChat::Modified : FMCChat::None;
	if (Filter == All || !bMayShow || (M.Tag == FMCChat::NotSecure && GMCOptions.Get(TEXT("onlyShowSecureChat")) > 0.5)) { GMCSignedChat.Processed(M.Sig, false); return true; } if (M.Tag == FMCChat::Modified) M.Original = Signed; Hud.Chat.Hear(MoveTemp(M)); return true;
}
void FromServer(FMCHud& Hud, FMCReader& R)
{
	FNbtTag T; FMCNbt_ReadTag(R, T, true); const FMCRichText Said = MCText_Read(T, NoColors()); if (R.ReadBool()) { Hud.Titles.SetActionBar(MCText_Read(T), false); return; }
	if (GMCOptions.Get(TEXT("hideMatchedNames")) != 0) { const FString Plain = MCTextString(Said); int32 A, B; if (Plain.FindChar('<', A) && (B = Plain.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, A)) > A) { const FString Name = Plain.Mid(A + 1, B - A - 1); for (const FMCTabList::FEntry& E : Hud.Tab.Entries) if (E.Name == Name && Blocked(E.Id)) return; } } // a server may write a blocked player's words itself
	Hud.Chat.FromServer(Said);
}
}
void MCChat_ForgetPackets() { NextNumber = 0; for (TArray<uint8>& S : Known) S.Reset(); }
bool MCChat_Packet(FMCHud& Hud, UMCConnection& C, uint8 Id, FMCReader& R)
{
	switch (Id)
	{
	case MC264::PLAY_CB_PLAYER_CHAT: return FromPlayer(Hud, C, R);
	case MC264::PLAY_CB_SYSTEM_CHAT: FromServer(Hud, R); return true;
	case MC264::PLAY_CB_DISGUISED_CHAT: { const FMCRichText Said = ReadText(R); FMCChat::FMsg M; M.Text = Dress(C, R, Said); M.Tag = FMCChat::System; if (MCChat_Allows(false)) Hud.Chat.Hear(MoveTemp(M)); return true; }
	case MC264::PLAY_CB_DELETE_CHAT: { const TArray<uint8> Sig = ReadSignature(R); if (!Sig.Num()) return Leave(C, TEXT("multiplayer.disconnect.invalid_packet")); Hud.Chat.Delete(Sig); return true; }
	default: return false;
	}
}
