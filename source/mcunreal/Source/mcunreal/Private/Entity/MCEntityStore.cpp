#include "Entity/MCEntityStore.h"
#include "Net/MCMods.h"
#include "Net/MCStacks.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCProjectileMotion.h"
#include "Entity/MCSkins.h"
#include "Gui/MCHud.h"
#include "MCUnreal.h"
#include "Net/MCRegistryData.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCParticles.h"
#include "World/Motes/MCMote.h"

namespace
{
constexpr double Fine = 4096; double Moved(double From, int32 By) { return By ? (FMath::FloorToDouble(From * Fine + 0.5) + By) / Fine : From; } // steps are sent as whole parts of a block, counted from the last place that was sent
FVector ReadStep(FMCReader& R, const FVector& From) { FVector To; for (int32 A = 0; A < 3; ++A) To[A] = Moved(From[A], R.ReadShort()); return To; } FVector ReadPlace(FMCReader& R) { FVector P; for (int32 A = 0; A < 3; ++A) P[A] = R.ReadDouble(); return P; }
}
uint8 FMCEntityRecord::Sort(const FString& T) { auto Ends = [&T](std::initializer_list<const TCHAR*> All) { for (const TCHAR* W : All) if (T.EndsWith(W)) return true; return false; }; return Told | (Ends({ TEXT("player") }) ? Player : 0) | (Ends({ TEXT("minecart") }) ? Cart : 0) | (Ends({ TEXT("boat"), TEXT("raft") }) ? Boat : 0) | (Ends({ TEXT("strider") }) ? Strider : 0) | (Ends({ TEXT("interaction") }) ? Touch : 0); }
FMCEntityRecord* FMCEntityStore::GetOrAdd(int32 Eid) { FMCEntityRecord& R = Entities.FindOrAdd(Eid); R.Eid = Eid; return &R; }
void FMCEntityStore::Remove(int32 Eid)
{
	FMCEntityRecord Gone; if (!Entities.RemoveAndCopyValue(Eid, Gone)) return; if (FMCEntityRecord* V = Find(Gone.Vehicle)) V->Passengers.Remove(Eid); for (const int32 I : Gone.Passengers) if (FMCEntityRecord* P = Find(I); P && P->Vehicle == Eid) P->Vehicle = 0; Carts.Remove(Eid); MCEntityPick::DragonForget(Eid); MCProjectileMotion_Forget(Eid);
}
FString FMCEntityStore::ResolveRegistryName(const FString& Registry, int32 Id) const { const auto* All = Registries ? Registries->Find(Registry) : nullptr; return All && All->IsValidIndex(Id) ? (*All)[Id].Key : FString(); }
bool FMCEntityStore::IsEntityFrozen(const FMCEntityRecord& E) const // while time stands still only players move, and what carries one
{
	if (E.Is(FMCEntityRecord::Player) || !TickManager || !TickManager->StandsStill(E.Eid, PlayerEid, PlayerRideChain)) return false; TArray<int32> On = E.Passengers; for (int32 I = 0; I < On.Num() && I < 32; ++I) { if (On[I] == PlayerEid) return false; if (const FMCEntityRecord* P = Find(On[I])) { if (P->Is(FMCEntityRecord::Player)) return false; On.Append(P->Passengers); } } return true;
}

float FMCEntityRecord::ModSize() const { return Mod->Tall; }
FVector FMCEntityStore::ReadLpVec3(FMCReader& R) // a direction in six bytes: 15 bits for each axis, and how long it is
{
	const uint64 A = R.ReadUByte(); if (!A) return FVector::ZeroVector; uint64 All = A | (uint64)R.ReadUByte() << 8; All |= (uint64)(uint32)R.ReadUInt() << 16; int32 Long = A & 3; if (A & 4) Long |= R.ReadVarInt() << 2; FVector V; for (int32 I = 0; I < 3; ++I) V[I] = (FMath::Min<uint32>(All >> (3 + 15 * I) & 0x7FFF, 32766) / 16383.0 - 1) * Long; return V;
}
void FMCEntityStore::ReadVecDelta(FMCReader& R, FMCEntityRecord& E, int32 Count, bool& bAtOnce, TArray<FMCEntityStep>& Path, FVector& End) { Path.Reset(); End = E.DeltaBase; bAtOnce = Count > 0 && R.ReadBool(); if (Count <= 0) End = ReadStep(R, End); for (; Count > 0; --Count) { FMCEntityStep& S = Path.AddDefaulted_GetRef(); S.Weight = (float)R.ReadVarInt(); S.Pos = End = ReadStep(R, End); } E.DeltaBase = End; }
void FMCEntityStore::ReadPositionPath(FMCReader& R, TArray<FMCEntityStep>& Path, FVector& End, bool& bAtOnce, bool& bSteps)
{
	Path.Reset(); bAtOnce = false; End = FVector::ZeroVector; const int32 Kind = R.ReadVarInt(); bSteps = Kind == 1; if (!Kind) { End = ReadPlace(R); return; } for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) { FMCEntityStep& S = Path.AddDefaulted_GetRef(); S.Pos = End = ReadPlace(R); S.Weight = (float)R.ReadVarInt(); } bAtOnce = R.ReadBool();
}
bool FMCEntityStore::ReadMetadataFrame(FMCReader& R, FMCEntityRecord& E, const FMCRegistries* Regs) // numbered values, each with the kind it is of
{
	static const char Kinds[] = "bnlfstTiy3pPnunnmMInnnnnnnnnnnnnnghnnnn34rnn"; constexpr uint8 End = 255; // by the number of the kind. b: a byte; n, l: a number, a long one; f, 3, 4: so many with a point; s: a word; t: a text; i: an item; y: yes or no; p: a place; u: a player's number; m: a particle, M: several; I: three numbers; g: a place in some world; h: a painting; r: a profile. A capital T or P may be missing
	while (!R.Eof())
	{
		const uint8 Key = R.ReadUByte(); if (Key == End) return true; const int32 Kind = R.ReadVarInt(); if (const FMCModPart* Strange = Kind >= UE_ARRAY_COUNT(Kinds) - 1 ? MCMods_Parts(TEXT("value")).Find(Kind) : nullptr; Strange && MCStack_SkipShape(R, Strange->Shape)) continue; if (Kind < 0 || Kind >= UE_ARRAY_COUNT(Kinds) - 1) { UE_LOG(LogMCUnreal, Warning, TEXT("ENTITY %d: value %d is of the unknown kind %d"), E.Eid, Key, Kind); return false; } FMCMetaValue V; V.SerializerId = Kind; auto Floats = [&](int32 N) { while (N--) V.Floats.Add(R.ReadFloat()); };
		switch (Kinds[Kind])
		{
		case 'b': V.IntVal = R.ReadByte(); break; case 'n': V.IntVal = R.ReadVarInt(); break; case 'l': V.LongVal = R.ReadVarLong(); break; case 'f': Floats(1); break; case '3': Floats(3); break; case '4': Floats(4); break; case 's': V.Str = R.ReadUtf(); break; case 'y': V.IntVal = R.ReadBool(); break; case 'p': V.LongVal = R.ReadLong(); break;
		case 'P': if (R.ReadBool()) { V.IntVal = 1; V.LongVal = R.ReadLong(); } break; case 'u': if (R.ReadBool()) { V.IntVal = 1; V.Str = R.ReadUUID().ToString(); } break; case 'I': for (int32 I = 0; I < 3; ++I) V.IntArr.Add(R.ReadVarInt()); break; case 'g': if (R.ReadBool()) { R.ReadUtf(); V.LongVal = R.ReadLong(); } break; case 'h': V.IntVal = MCReg_ReadHolder(TEXT("painting_variant"), R); break; case 'i': V.IntVal = R.ReadVarInt(); if (V.IntVal <= 0) break; V.Item = MakeShared<FMCEquipItem>(); V.Item->Count = V.IntVal; V.Item->ItemId = R.ReadVarInt(); if (!MC_ReadItemPatch(R, Regs, V.Item.Get())) return false; break;
		case 'T': if (!R.ReadBool()) break; [[fallthrough]]; case 't': { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; V.Rich = MakeShared<FMCRichText>(MCHud_Text(T)); break; } case 'r': { const TSharedPtr<FMCProfile> P = MakeShared<FMCProfile>(); P->Read(R); V.Str = P->Name; V.Profile = P; break; }
		case 'm': case 'M': { UMCConnection* C = MCSound_Connection(); if (!C) return false; V.Particles = MakeShared<TArray<FMCMoteSpec>>(); for (int32 N = Kinds[Kind] == 'm' ? 1 : R.ReadVarInt(); N > 0; --N) if (!MCParticles::Read(R, V.Particles->AddDefaulted_GetRef(), *C)) return false; break; } default: break;
		}
		if (E.Mod && Key >= E.Mod->Same) continue; E.Metadata.Add(Key, MoveTemp(V)); ++E.MetaSerial; E.MetaNew |= 1ull << (Key & 63);
	}
	UE_LOG(LogMCUnreal, Warning, TEXT("ENTITY %d: its values end too early"), E.Eid); return false;
}
