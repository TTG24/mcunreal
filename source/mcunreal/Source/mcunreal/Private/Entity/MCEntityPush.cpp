#include "Entity/MCEntityPush.h"
#include "Entity/MCBabyDims.h"
#include "Gui/MCHud.h"

namespace
{
enum ERule { Everybody, Nobody, OtherTeams, OwnTeam }; // whom the members of a team push
bool Allowed(const FMCPlayerTeam* A, const FMCPlayerTeam* B)
{
	const int32 Ra = A ? A->CollisionRule : Everybody, Rb = B ? B->CollisionRule : Everybody; if (Ra == Nobody || Rb == Nobody) return false; return A && B && A->Name == B->Name ? Ra != OwnTeam && Rb != OwnTeam : Ra != OtherTeams && Rb != OtherTeams; // the names of these two rules say it the other way round in the game
}
}

void MCEntityPush_Tick(FMCEntityStore& Store, const FMCScoreboard& SB, const FMCPhysWorld& World, FMCPlayerPhysics& Player, const FString& MeName)
{
	if (!Player.bValid || Player.bSpectator || !Player.IsPushable(World)) return; const FBox3d Me = Player.Bounds(); const FMCPlayerTeam* Mine = SB.TeamOf(MeName); static const TSet<FString> Never = { TEXT("ender_dragon"), TEXT("vex"), TEXT("bat"), TEXT("armor_stand"), TEXT("parrot") };
	for (const auto& Pair : Store.Entities)
	{
		const FMCEntityRecord& E = Pair.Value; if (E.Eid == Store.PlayerEid || FVector::DistSquared(E.Pos, Player.Pos) > 1024 || Store.IsEntityFrozen(E) || (Player.bPassenger && Store.PlayerRideChain.Contains(E.Eid))) continue; FString Type = E.TypeName; Type.RemoveFromStart(TEXT("minecraft:")); const bool bBoat = Type.EndsWith(TEXT("boat")) || Type.EndsWith(TEXT("raft")), bPlayer = Type == TEXT("player");
		if (Never.Contains(Type) || !(bBoat || bPlayer || E.IsLiving()) || (bBoat ? Player.Pos.Y > E.Pos.Y : Player.bSleeping)) continue; FVector2f Size = MCEntity_Box(E); if (bBoat) Size += FVector2f(0.4f, -0.02f); const FVector Half(Size.X / 2, 0, Size.X / 2), Lo = E.Pos - Half, Hi = E.Pos + Half + FVector(0, Size.Y, 0); // whoever stands on a boat is left alone
		if (Lo.X >= Me.Max.X || Hi.X <= Me.Min.X || Lo.Y >= Me.Max.Y || Hi.Y <= Me.Min.Y || Lo.Z >= Me.Max.Z || Hi.Z <= Me.Min.Z) continue; const FMCTabList::FEntry* Known = bPlayer ? GMCHud.Tab.Known(E.Uuid) : nullptr; if (Allowed(SB.TeamOf(Known ? Known->Name : E.Uuid.ToString(EGuidFormats::DigitsWithHyphensLower)), Mine)) Player.PushedBy(E.Pos.X, E.Pos.Z, World);
	}
}
