// The name over a creature or thing: who shows one to whom, how far away, and what stands on it.
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityEyes.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCNameTagMesh.h"
#include "Entity/MCRiders.h"
#include "Entity/MCThingVisual.h"
#include "Gui/MCHud.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h"

namespace
{
enum class EShows : uint8 { Always, Never, OwnTeam, OtherTeams }; constexpr double Usual = 64, SneaksFrom = 32; constexpr int32 NameFar = 27, BelowFar = 6; // the last two: attributes
struct FBearer // whoever may have a name over itself
{
	const FMCEntityRecord& R; const FMCVisualCtx& X; bool bFrame, bPlayer, bLives, bSneaks, bAimed; const FMCTabList::FEntry* Tab; FString Holder; double Far; // Holder: its name for teams and scores
	FBearer(const FMCEntityRecord& E, const FMCVisualCtx& C) : R(E), X(C)
	{
		bFrame = X.Type.EndsWith(TEXT("item_frame")); bPlayer = X.Type == TEXT("player"); bLives = R.IsLiving(); bSneaks = X.Int(MCKey::Entity::DATA_POSE) == 5; bAimed = GMCHud.TargetEid == R.Eid; Tab = bPlayer ? GMCHud.Tab.Known(R.Uuid) : nullptr; Holder = Tab ? Tab->Name : R.Uuid.ToString(EGuidFormats::DigitsWithHyphensLower); Far = FVector::Dist(X.CameraPos, X.At);
	}
	const FMCRichText* Given() const { const FMCMetaValue* V = R.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); return V && V->Rich ? V->Rich.Get() : nullptr; } double Reach(int32 Attr, double Otherwise) const { return bLives ? R.AttrOr(Attr, Otherwise) : Otherwise; }

	bool MaySee() const // hidden faces, sneaking, riders on top, and the rules of its team
	{
		if (!bLives || X.Type == TEXT("armor_stand")) return true; if (bSneaks && Far >= SneaksFrom) return false; const bool bUnseen = (X.Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 32) != 0; const UMCConnection* C = MCSound_Connection(); const FMCPlayerTeam* Team = C ? GMCHud.Score.TeamOf(Holder) : nullptr; if (!Team) return !bUnseen && !GMCHud.bHidden && !R.Passengers.Num();
		const FMCPlayerTeam* Mine = GMCHud.Score.TeamOf(C->GetUsername()); const bool bOwn = Mine == Team; if (bUnseen && !(bOwn && Team->bSeeFriendlyInvisibles)) return false; switch ((EShows)Team->NameTagVisibility) { case EShows::Never: return false; case EShows::OwnTeam: return !Mine || bOwn; case EShows::OtherTeams: return !Mine || !bOwn; default: return true; }
	}
	bool Shows() const { if (bFrame) { const FMCMetaValue* I = R.Metadata.Find(MCKey::ItemFrame::DATA_ITEM); return I && I->Item && !I->Item->CustomName.IsEmpty() && bAimed && !GMCHud.bHidden; } return MaySee() && (bPlayer || X.Int(MCKey::Entity::DATA_CUSTOM_NAME_VISIBLE) || (Given() && bAimed && X.Type != TEXT("armor_stand"))); }
	bool Name(FMCRichText& Out) const // false: unknown, nothing is shown then
	{
		if (bFrame) { Out = MCRichText_FromLegacy(R.Metadata.Find(MCKey::ItemFrame::DATA_ITEM)->Item->CustomName, FMCTextRun()); return true; } if (bPlayer && !Tab) return false; const FMCMetaValue* Drop = X.Type == TEXT("item") ? R.Metadata.Find(MCKey::ItemEntity::DATA_ITEM) : nullptr;
		Out = GMCHud.Score.NameWithTeam(Holder, bPlayer ? MCPlainText(Tab->Name) : Given() ? *Given() : MCPlainText(Drop && Drop->Stack() ? MCLang_ItemName(Drop->Item->ItemId) : MCLang(*(TEXT("entity.minecraft.") + X.Type)))); return true;
	}
	bool Below(FMCRichText& Out) const // what a mannequin is said to be, or the score that the server shows under names
	{
		if (X.Type == TEXT("mannequin")) { const FMCMetaValue* V = R.Metadata.Find(MCKey::Mannequin::DATA_DESCRIPTION); if (V && !V->Rich) return false; Out = V ? *V->Rich : MCPlainText(MCLang(TEXT("entity.minecraft.mannequin.label"))); return true; }
		constexpr int32 UnderNames = 2; const FString* Id = GMCHud.Score.DisplayObjectives.Find(UnderNames); const FMCObjective* Of = Id ? GMCHud.Score.Objectives.Find(*Id) : nullptr; const auto* All = Of ? GMCHud.Score.PlayerScores.Find(Holder) : nullptr; const FMCPlayerScore* S = All ? All->Find(*Id) : nullptr; if (!S) return false;
		Out = MC_FormatScoreValue(S->bHasNumberFormat ? S->NumberFormat : Of->NumberFormat, S->Value); Out.Append(MCPlainText(TEXT(" "))); Out.Append(Of->DisplayName); return true;
	}
};
}

void AMCEntityActor::DrawNameTag(const FMCEntityRecord& R, const FVector& At, float YRot)
{
	auto Nothing = [this] { if (TagComp && TagComp->GetNumSections()) TagComp->ClearAllMeshSections(); }; if (Thing && Thing->Hanging && GMCHud.TargetEid != Eid) return Nothing(); FMCVisualCtx X; X.R = &R; X.Type = ShortType; X.At = At; X.YRot = YRot; if (!MCEyes::See(GetWorld(), X)) return; X.Light = MCEyes::LightAt(GetWorld(), At);
	const FBearer B(R, X); FMCRichText Name, Under; if (!B.Shows()) return Nothing(); const bool bName = B.Far < B.Reach(NameFar, Usual), bUnder = B.Far < B.Reach(BelowFar, 10) && B.Below(Under); if ((!bName && !bUnder) || (bName && !B.Name(Name))) return Nothing(); if (!TagComp) TagComp = MakePart(-3);
	FMCItemMeshes M; MCNameTag_Mesh(Name, bUnder ? &Under : nullptr, MCRiders_NameTag(R.TypeName, R), B.bSneaks, B.Tab && B.Tab->Name == TEXT("deadmau5"), X, M); TagSections = MCItemModels::Upload(TagComp, M, TagSections);
}
