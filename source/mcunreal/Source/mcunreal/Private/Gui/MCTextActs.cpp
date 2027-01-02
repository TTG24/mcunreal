#include "Gui/MCTextActs.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "Net/MCConnection.h"
#include "Net/MCDialog.h"
#include "Net/MCProtocol.h"
#include "Player/MCOptions.h"
#include "World/MCItemModels.h"

TSharedPtr<const FMCTextActs> MCText_ActsAt(const FMCRichText& Line, double X)
{
	if (X >= 0) for (const FMCTextRun& R : Line) { const double W = MCGui_WidthF({ R }); if (X < W) { if (R.Acts && R.Acts->Click) MCGui_RequestCursor(EMCCursor::PointingHand); return R.Acts; } X -= W; } return nullptr;
}

// ---- pointing at it ----
static void ReadBundle(const FNbtTag& Parts, TArray<FMCHudState::FMCBundleSlotEntry>& Out)
{
	auto In = [](const FNbtTag& T, const TCHAR* Key) { const FNbtTag* Found = T.Type == ENbtType::Compound ? T.Find(FString(TEXT("minecraft:")) + Key) : nullptr; return Found || T.Type != ENbtType::Compound ? Found : T.Find(Key); }; const FNbtTag* All = In(Parts, TEXT("bundle_contents")); if (!All || All->Type != ENbtType::List) return;
	for (const TUniquePtr<FNbtTag>& T : All->List) if (const FNbtTag* Id = T ? In(*T, TEXT("id")) : nullptr; Id && Id->Type == ENbtType::String) { FMCHudState::FMCBundleSlotEntry E; E.ItemId = MCItemModels::IdOf(Id->Str); if (E.ItemId < 0) continue; const FNbtTag *N = In(*T, TEXT("count")), *More = In(*T, TEXT("components")); E.Count = N && N->Type == ENbtType::Int ? N->I : 1; if (More) { E.bBees = In(*More, TEXT("bees")) != nullptr; ReadBundle(*More, E.Nested); } Out.Add(E); }
}
void MCText_Explain(FMCGuiList& L, const FMCTextActs& A, int32 GuiW, int32 GuiH, int32 Mx, int32 My)
{
	TArray<FMCRichText> Lines; const bool bDetails = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0; if (A.Hover == FMCTextActs::Words) MCGui_Split(A.Said, FMath::Max(GuiW / 2, 200), Lines);
	if (A.Hover == FMCTextActs::Entity && bDetails) { FString Kind = A.Thing; Kind.RemoveFromStart(TEXT("minecraft:")); if (A.Said.Num()) Lines.Add(A.Said); Lines.Add(MCPlainText(MCLang(TEXT("gui.entity_tooltip.type"), { MCLang(*(TEXT("entity.minecraft.") + Kind)) }))); Lines.Add(MCPlainText(A.Uuid)); }
	if (A.Hover == FMCTextActs::Item)
	{
		FMCHudState::FSlot S; S.ItemId = MCItemModels::IdOf(A.Thing); S.Count = A.Count; if (S.ItemId < 0) return; const int32 Head = MCItemTooltip_Wrap(S, Lines); if (!MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("bundle"))) { MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Lines, FString(), Head); return; }
		TArray<FMCHudState::FMCBundleSlotEntry> In; ReadBundle(A.Parts, In); FMCBundleView View; int64 Full = 0, Of = 1; for (const auto& E : In) { View.Items.Emplace(E.ItemId, E.Count); MCItemBundleEntryWeight(E, Full, Of); } View.WeightNum = (int32)Full; View.WeightDen = (int32)Of; MCTooltip_DrawBundle(L, GuiW, GuiH, Mx, My, Lines, View, FString(), Head); return;
	}
	if (Lines.Num()) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Lines);
}

// ---- clicking it ----
static bool Runs(const FMCCommandTree& Tree, const FString& Command, FMCParseResult& Out) // read to its end, and the end can be run
{
	constexpr uint8 CanRun = 4; GMC_ParseCommand(Tree, Command, Out); return !Out.bHasError && Out.Nodes.Num() && Command.Mid(Out.StopPos).TrimStart().IsEmpty() && Tree.Nodes.IsValidIndex(Out.Nodes.Last().NodeIndex) && (Tree.Nodes[Out.Nodes.Last().NodeIndex].Flags & CanRun);
}
void MCCommand_FromLink(const FString& Command, UMCConnection* C)
{
	constexpr uint8 OnlyOperators = 32; constexpr int32 Message = 33; FMCParseResult Read; auto Ask = [&](const TCHAR* Why, bool bSigned = false, bool bToChat = false) { GMCGameScreens.OpenCommandConfirm(Command, Why, bSigned, bToChat, C); }; if (!Runs(GMCCommandTree, Command, Read)) return Ask(TEXT("multiplayer.confirm_command.parse_errors"));
	if (Read.Nodes.ContainsByPredicate([](const FMCParseNode& N) { return N.Kind == 2 && N.ArgTypeId == Message; })) return Ask(TEXT("multiplayer.confirm_command.signature_required"), true, !GMCChatOpen && GMCGameScreens.Kind != FMCGameScreens::EKind::Dialog && MCChat_Allows(true)); // it would be signed with the player's name
	FMCCommandTree Open = GMCCommandTree; for (FMCCommandNode& N : Open.Nodes) N.Children.RemoveAll([&Open](int32 I) { return Open.Nodes.IsValidIndex(I) && (Open.Nodes[I].Flags & OnlyOperators); }); if (FMCParseResult Again; !Runs(Open, Command, Again)) return Ask(TEXT("multiplayer.confirm_command.permissions_required"));
	GMCHud.Book.Close(); if (C) C->SendChatCommand(Command, true);
}
void MCText_Follow(const FMCTextActs& A, UMCConnection* C, FMCEditBox* Box)
{
	switch (A.Click)
	{
	case FMCTextActs::Run: { FString Command = A.Target; Command.RemoveFromStart(TEXT("/")); MCCommand_FromLink(Command, C); break; }
	case FMCTextActs::Suggest: if (Box) { Box->Value = A.Target.Left(Box->MaxLength); Box->DisplayPos = Box->Highlight = 0; Box->Cursor = 0; FString None; Box->Key(1073741901, false, false, None); } break;
	case FMCTextActs::OpenUrl: GMCGameScreens.OpenLinkConfirm(A.Target); break;
	case FMCTextActs::OpenFile: if (FPaths::DirectoryExists(A.Target)) FPlatformProcess::ExploreFolder(*A.Target); else if (FPaths::FileExists(A.Target)) FPlatformProcess::LaunchFileInDefaultExternalApplication(*FPaths::ConvertRelativePathToFull(A.Target)); break; // a picture in the viewer the user has chosen for pictures, as in Java. Only the game itself makes such links (MCDebugCombos.cpp File): the words of a server cannot
	case FMCTextActs::Copy: FPlatformApplicationMisc::ClipboardCopy(*A.Target); break;
	case FMCTextActs::ShowDialog: if (FMCDialogData D; A.bData && C && FMCDialogData::Read(A.Data, &C->Registries, D)) GMCGameScreens.ShowDialog(MoveTemp(D)); break;
	case FMCTextActs::Custom: if (C) { FMCWriter W; FMCAction::WriteCustom(W, A.Target, A.bData ? &A.Data : nullptr); C->SendPlayPacket(C->IsInPlay() ? 0x44 : MCWire::SetupOut::DialogClick, W.Data); } break;
	default: break;
	}
}
