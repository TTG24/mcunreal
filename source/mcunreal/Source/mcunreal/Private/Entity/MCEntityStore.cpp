#include "MCEntityStore.h"
#include "Net/MCRegistryData.h" // MCReg_ReadHolder
#include "Entity/MCEntityPick.h"
#include "Entity/MCProjectileMotion.h"
#include "Entity/MCSkins.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCBabyDims.h" // MCEntity_Box: the bounding box shouldRenderAtSqrDistance measures
#include "World/MCEnvironment.h" // FMCEnvironment::Get().RenderDistance = the effective render distance (LevelExtractor.java:262)
#include "Player/MCOptions.h" // GMCOptions.Get("entityDistanceScaling") (LevelExtractor.java:262)
#include "Sound/MCSoundLoops.h"
#include "World/MCParticles.h"
#include "World/Particles/MCFireworkExplosion.h"
#include "MCUnreal.h"
#include "Gui/MCHud.h" // MCHud_Text

// MCEntityStore — client-side replica of MC 26.4 entity interpolation + synched entity data.
// Cites: m264 = deobfuscated server/common sources, c264 = client sources
// (<java-source>/{m264,c264}/net/minecraft/...).

// World feature flag MINECART_IMPROVEMENTS (AbstractMinecart.useExperimentalMovement, AbstractMinecart.java:594-596).
// Set from the server's ClientboundUpdateEnabledFeaturesPacket (MCConnection.cpp): on only in worlds with the experiment
// (NewMinecartBehavior); everywhere else carts have OldMinecartBehavior. Extern-declared in Entity/MCVehicleVisual.cpp.
bool GMCMinecartImprovements = false;

static void MCEntLog(FString Msg)
{
	UE_LOG(LogMCUnreal, Log, TEXT("%s"), *Msg);
}

// Mth.wrapDegrees (Mth.java): ((d % 360) + 540) % 360 - 180
static float MCWrapDegrees(float D)
{
	D = FMath::Fmod(D, 360.0f);
	if (D <= -180.0f) D += 360.0f;
	if (D > 180.0f) D -= 360.0f;
	return D;
}

// Mth.rotLerp(t, from, to) = from + wrapDegrees(to - from) * t
static float MCRotLerp(float A, float From, float To)
{
	return From + MCWrapDegrees(To - From) * A;
}

// VecDeltaCodec.encode (VecDeltaCodec.java:18-20): Math.round(input * 4096.0)
static int64 MCEncodePos(double Input)
{
	return (int64)FMath::FloorToDouble(Input * 4096.0 + 0.5);
}

// VecDeltaCodec.decode(v) = v / 4096.0 (:22-24)
static double MCDecodePos(int64 V)
{
	return (double)V / 4096.0;
}

// VecDeltaCodec.decode(xa, ya, za) (:31-40): all-zero -> base; per axis delta 0 keeps base
// component, else decode(encode(base) + delta).
static FVector MCDecodeDelta(const FVector& Base, int32 Xa, int32 Ya, int32 Za)
{
	if (Xa == 0 && Ya == 0 && Za == 0) return Base;
	double X = Xa == 0 ? Base.X : MCDecodePos(MCEncodePos(Base.X) + Xa);
	double Y = Ya == 0 ? Base.Y : MCDecodePos(MCEncodePos(Base.Y) + Ya);
	double Z = Za == 0 ? Base.Z : MCDecodePos(MCEncodePos(Base.Z) + Za);
	return FVector(X, Y, Z);
}

FMCEntityRecord* FMCEntityStore::GetOrAdd(int32 Eid)
{
	FMCEntityRecord* R = Entities.Find(Eid);
	if (!R)
	{
		FMCEntityRecord& New = Entities.Add(Eid);
		New.Eid = Eid;
		return &New;
	}
	return R;
}

FString FMCEntityStore::ResolveRegistryName(const FString& RegistryId, int32 NetId) const
{
	if (!Registries) return FString();
	const TArray<TPair<FString, FNbtTag>>* Arr = Registries->Find(RegistryId);
	if (!Arr || !Arr->IsValidIndex(NetId)) return FString();
	return (*Arr)[NetId].Key;
}

// --- Interpolation state machine -------------------------------------------------------

bool FMCEntityStore::IsEntityFrozen(const FMCEntityRecord& E) const
{
	// TickRateManager.isEntityFrozen (TickRateManager.java:63-65).
	if (E.TypeName.EndsWith(TEXT(":player")) || E.TypeName == TEXT("player")) return false; // !(entity instanceof Player): other players keep moving
	if (!TickManager || !TickManager->IsEntityFrozen(E.Eid, PlayerEid, PlayerRideChain.GetData(), PlayerRideChain.Num())) return false;
	// countPlayerPassengers() > 0 keeps it ticking (Entity.java:3683-3685): any player among the direct or indirect passengers.
	TArray<int32> Open(E.Passengers); int32 Guard = 0;
	while (Open.Num() > 0 && Guard++ < 32)
	{
		const int32 Id = Open.Pop(); if (Id == PlayerEid) return false;
		if (const FMCEntityRecord* P = Find(Id)) { if (P->TypeName.EndsWith(TEXT(":player"))) return false; Open.Append(P->Passengers); }
	}
	return true;
}

void FMCEntityStore::Remove(int32 Eid)
{
	if (const FMCEntityRecord* E = Entities.Find(Eid))
	{
		if (FMCEntityRecord* V = E->Vehicle ? Entities.Find(E->Vehicle) : nullptr) V->Passengers.Remove(Eid);
		for (const int32 P : E->Passengers) if (FMCEntityRecord* K = Entities.Find(P); K && K->Vehicle == Eid) K->Vehicle = 0;
	}
	Entities.Remove(Eid);
	MinecartLerps.Remove(Eid);
	MCEntityPick::DragonForget(Eid); MCProjectileMotion_Forget(Eid);
}

void FMCEntityStore::SnapTo(FMCEntityRecord& E, const FVector& Pos, float Yaw, float Pitch)
{
	// Entity.snapTo (Entity.java:1849-1855) + cancel(): interpolation data reset.
	E.Pos = Pos;
	E.Yaw = Yaw;
	E.Pitch = Pitch;
	E.Steps.Reset();
	E.RemainingTicks = 0.0f;
	E.TotalWeight = 0.0f;
	E.CurStepPos = Pos;
	E.CurStepYaw = Yaw;
	E.CurStepPitch = Pitch;
}

void FMCEntityStore::StartInterpolating(FMCEntityRecord& E, const TArray<FMCEntityStep>& PathSteps,
	const FVector& EndPos, float Yaw, float Pitch, bool bHasRotation,
	bool bStepped, bool bStartImmediately, int32 UpdateInterval, int32 InterpolationSteps)
{
	// AbstractInterpolationHandler.interpolateTo (:35-46): no rotation -> keep current rot.
	if (!bHasRotation)
	{
		Yaw = E.IsInterpolating() ? E.TargetYaw : E.Yaw;
		Pitch = E.IsInterpolating() ? E.TargetPitch : E.Pitch;
	}

	// createInterpolationHandler per class: living mobs queue steps (length = the type's update interval, Player 3), boats, minecarts, orbs and the
	// fishing bobber glide straight over 3 ticks, displays take their length from the metadata, everything else (and the shulker) jumps to the packet position.
	FString T = E.TypeName; T.RemoveFromStart(TEXT("minecraft:"));
	const bool bDisplay = T.EndsWith(TEXT("_display"));
	const bool bLinear = bDisplay || T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")) || (T.EndsWith(TEXT("minecart")) && !GMCMinecartImprovements) /* else InterpolationHandler.NO_OP: it jumps, the steps along the track move it */ || T == TEXT("experience_orb") || T == TEXT("fishing_bobber");
	if (UpdateInterval <= 0) UpdateInterval = (T == TEXT("player") || T == TEXT("mannequin") || T == TEXT("allay")) ? 2 : 3; // EntityTypes.java
	if (InterpolationSteps < 0)
	{
		if (bDisplay) { const FMCMetaValue* V = E.Metadata.Find(MCKey::Display::DATA_POS_ROT_INTERPOLATION_DURATION_ID); InterpolationSteps = V ? V->IntVal : 0; }
		else if (bLinear || T == TEXT("player")) InterpolationSteps = 3;
		else InterpolationSteps = E.IsLiving() && T != TEXT("shulker") ? UpdateInterval : 0;
	}

	if (InterpolationSteps == 0)
	{
		SnapTo(E, EndPos, Yaw, Pitch);
		return;
	}

	// interpolateTo :42: skip if an active interpolation already targets this end+rot.
	if (E.IsInterpolating() && EndPos.Equals(E.TargetEnd) && Yaw == E.TargetYaw && Pitch == E.TargetPitch)
	{
		return;
	}

	if (bLinear) // LinearInterpolationHandler.startInterpolating: a new target replaces the old one
	{
		E.CurStepPos = E.GetRenderPos(); E.CurStepYaw = E.GetRenderYaw(); E.CurStepPitch = E.GetRenderPitch();
		E.Steps.Reset(); E.TotalWeight = 0.0f; E.RemainingTicks = 0.0f; bStepped = false; UpdateInterval = InterpolationSteps;
	}

	// SteppedInterpolationHandler.startInterpolating (:38-56):
	if (bStepped && bStartImmediately)
	{
		// stepped.startImmediately -> cancel() (:40-42)
		E.Steps.Reset();
		E.RemainingTicks = 0.0f;
		E.TotalWeight = 0.0f;
	}

	if (!E.IsInterpolating())
	{
		// setStartingPoint(entity.position(), yRot, xRot) (:44-46) — current rendered pose.
		E.CurStepPos = E.GetRenderPos();
		E.CurStepYaw = E.GetRenderYaw();
		E.CurStepPitch = E.GetRenderPitch();
	}

	auto AddStep = [&E](const FVector& Pos, float Yaw2, float Pitch2, float Weight)
	{
		FMCEntityStep S;
		S.Pos = Pos; S.Yaw = Yaw2; S.Pitch = Pitch2; S.Weight = Weight;
		E.Steps.Add(S);
		E.TotalWeight += Weight;
	};

	// :48-53: endPosition equals previous target -> single addStep(weight=updateInterval);
	// else addSteps(path) — Linear: single step; Stepped: per-step weight=tickOffset with
	// rotation distributed by cumulative offset / total ticks (:150-186).
	const bool bSameAsTarget = EndPos.Equals(E.TargetEnd);
	if (bSameAsTarget)
	{
		AddStep(EndPos, Yaw, Pitch, (float)UpdateInterval);
	}
	else if (!bStepped)
	{
		// PositionPath.Linear -> addStep(end, yRot, xRot, updateInterval) (:155-157)
		AddStep(EndPos, Yaw, Pitch, (float)UpdateInterval);
	}
	else
	{
		// PositionPath.Stepped (:158-186)
		int32 TotalTicks = 0;
		for (const FMCEntityStep& S : PathSteps) TotalTicks += (int32)S.Weight;
		if (TotalTicks <= 0) TotalTicks = 1;
		if (Yaw == E.TargetYaw && Pitch == E.TargetPitch)
		{
			for (const FMCEntityStep& S : PathSteps) AddStep(S.Pos, Yaw, Pitch, S.Weight);
		}
		else
		{
			int32 Offset = 0;
			for (const FMCEntityStep& S : PathSteps)
			{
				Offset += (int32)S.Weight;
				float A = (float)Offset / (float)TotalTicks;
				AddStep(S.Pos, MCRotLerp(A, E.TargetYaw, Yaw), FMath::Lerp(E.TargetPitch, Pitch, A), S.Weight);
			}
		}
	}

	// :53-55
	E.TargetEnd = EndPos;
	E.TargetYaw = Yaw;
	E.TargetPitch = Pitch;
	E.RemainingTicks = (float)InterpolationSteps;
}

void FMCEntityStore::TickMinecartLerp(FMCEntityRecord& E, FMCMinecartLerp& L)
{
	// lerpClientPositionAndRotation (NewMinecartBehavior.java:65-88).
	if (--L.LerpDelay <= 0) // :66
	{
		// setOldLerpValues (:90-92): oldLerp = (position(), getDeltaMovement(), getYRot(), getXRot(), 0.0F).
		L.OldLerp.Pos = E.Pos;
		L.OldLerp.Movement = E.Delta;
		L.OldLerp.YRot = E.Yaw;
		L.OldLerp.XRot = E.Pitch;
		L.OldLerp.Weight = 0.0f;
		L.CurrentSteps.Reset(); // :68
		if (L.LerpSteps.Num() > 0) // :69
		{
			L.CurrentSteps = L.LerpSteps; // :70 currentLerpSteps.addAll(lerpSteps)
			L.LerpSteps.Reset();          // :71
			L.TotalWeight = 0.0;          // :72
			for (const FMCMinecartStep& S : L.CurrentSteps) L.TotalWeight += S.Weight; // :74-76
			L.LerpDelay = L.TotalWeight == 0.0 ? 0 : 3; // :78, POS_ROT_LERP_TICKS = 3 (:30)
		}
	}

	// cartHasPosRotLerp (:94-96) = !
	FMCMinecartStep Now; if (CartStepAt(L, 1.0f, Now)) { E.Pos = Now.Pos; E.Delta = Now.Movement; E.Pitch = Now.XRot; E.Yaw = Now.YRot; }
}

bool FMCEntityStore::CartAt(const FMCEntityRecord& E, float Partial, FMCMinecartStep& Out) const
{
	const FMCMinecartLerp* L = GMCMinecartImprovements && E.TypeName.EndsWith(TEXT("minecart")) ? MinecartLerps.Find(E.Eid) : nullptr; return L && CartStepAt(*L, Partial, Out);
}
FVector FMCEntityStore::CartOffset(int32 VehicleEid, float Partial) const
{
	const FMCEntityRecord* V = VehicleEid ? Entities.Find(VehicleEid) : nullptr; FMCMinecartStep At; if (!V || !CartAt(*V, Partial, At)) return FVector::ZeroVector;
	return At.Pos - (V->bHasOld ? FMath::Lerp(V->PosO, V->Pos, (double)Partial) : V->Pos);
}

bool FMCEntityStore::CartStepAt(const FMCMinecartLerp& L, float PartialTick, FMCMinecartStep& Out)
{
	if (!L.CurrentSteps.Num()) return false;
	{
		// getCurrentLerpStep (:118-152).
		const float Alpha = (3.0f - (float)L.LerpDelay + PartialTick) / 3.0f; // :123
		float CountUp = 0.0f;            // :124
		float IndexedPartialTick = 1.0f; // :125
		bool bFoundIndex = false;
		int32 Index = 0;
		for (Index = 0; Index < L.CurrentSteps.Num(); Index++) // :129-140
		{
			const float Weight = L.CurrentSteps[Index].Weight;
			if (!(Weight <= 0.0f)) // :131
			{
				CountUp += Weight; // :132
				if (CountUp >= (float)L.TotalWeight * Alpha) // :133
				{
					const float Current = CountUp - Weight; // :134
					IndexedPartialTick = (Alpha * (float)L.TotalWeight - Current) / Weight; // :135
					bFoundIndex = true;
					break;
				}
			}
		}
		if (!bFoundIndex) Index = L.CurrentSteps.Num() - 1; // :142-144
		const FMCMinecartStep& Cur = L.CurrentSteps[Index];              // :146
		const FMCMinecartStep& Prev = Index > 0 ? L.CurrentSteps[Index - 1] : L.OldLerp; // :147
		// getCartLerp* (:98-116) with partialTicksInStep = IndexedPartialTick:
		// position (:108-111) Mth.lerp of Vec3s.
		Out.Pos = FMath::Lerp(Prev.Pos, Cur.Pos, IndexedPartialTick);
		// movements (:113-116) -> setDeltaMovement (:84).
		Out.Movement = FMath::Lerp(Prev.Movement, Cur.Movement, IndexedPartialTick);
		// xRot (:98-101) Mth.rotLerp; yRot (:103-106) Mth.rotLerp.
		Out.XRot = MCRotLerp(IndexedPartialTick, Prev.XRot, Cur.XRot);
		Out.YRot = MCRotLerp(IndexedPartialTick, Prev.YRot, Cur.YRot);
	}
	return true;
}

void FMCEntityStore::TickInterpolation()
{
	for (auto& Pair : Entities)
	{
		FMCEntityRecord& E = Pair.Value;

		// ClientLevel.tickEntities (:467-473): frozen entities skip their whole tick — stand still.
		if (IsEntityFrozen(E)) continue;
		E.PosO = E.GetRenderPos(); E.YawO = E.GetRenderYaw(); E.PitchO = E.GetRenderPitch(); E.HeadYawO = E.HeadYaw; E.bHasOld = true;

		if (E.IsInterpolating())
		{
			// SteppedInterpolationHandler.InterpolationData.advance(1) (:82-89)
			const float Ticks = 1.0f; // level.getRelativeTickSpeed() — 1 for normal ticking
			float AdvanceByWeight = Ticks * E.TotalWeight / E.RemainingTicks;
			E.TotalWeight -= AdvanceByWeight;
			E.RemainingTicks -= Ticks;

			// advanceToNextStep (:91-116)
			bool Progressed = false;
			while (E.Steps.Num() > 0)
			{
				FMCEntityStep& Step = E.Steps[0];
				const float Weight = Step.Weight;
				if (AdvanceByWeight < Weight)
				{
					float A = AdvanceByWeight / Weight;
					if (A > 0.0f)
					{
						E.CurStepPos = FMath::Lerp(E.CurStepPos, Step.Pos, A);
						E.CurStepYaw = MCRotLerp(A, E.CurStepYaw, Step.Yaw);
						E.CurStepPitch = FMath::Lerp(E.CurStepPitch, Step.Pitch, A);
					}
					Step.Weight -= AdvanceByWeight;
					Progressed = true;
					break;
				}
				AdvanceByWeight -= Weight;
				E.CurStepPos = Step.Pos;
				E.CurStepYaw = Step.Yaw;
				E.CurStepPitch = Step.Pitch;
				E.Steps.RemoveAt(0);
			}
			if (!Progressed)
			{
				// reset() (:118-122): steps cleared, ticks/weight zeroed. currentStepPosRot
				// survives and is what the entity keeps (doInterpolate :59-63 setPos before reset).
				E.Steps.Reset();
				E.RemainingTicks = 0.0f;
				E.TotalWeight = 0.0f;
			}

			// doInterpolate (:59-63): entity pos/rot = currentStepPosRot.
			E.Pos = E.CurStepPos;
			E.Yaw = E.CurStepYaw;
			E.Pitch = E.CurStepPitch;
			if (bDebugLog)
				UE_LOG(LogMCUnreal, Log, TEXT("ENT LERP eid=%d rem=%.0f pos=(%.3f, %.3f, %.3f) yaw=%.1f"),
					Pair.Key, E.RemainingTicks, E.Pos.X, E.Pos.Y, E.Pos.Z, E.Yaw);
		}

		// Head yaw lerp (LivingEntity.java:3037-3039 + :4021-4022):
		// yHeadRot = rotLerp(1/lerpHeadSteps, yHeadRot, lerpYHeadRot); lerpHeadSteps--.
		if (E.LerpHeadSteps > 0)
		{
			float A = 1.0f / (float)E.LerpHeadSteps;
			E.HeadYaw = MCRotLerp(A, E.HeadYaw, (float)E.LerpYHeadRot);
			E.LerpHeadSteps--;
		}

		if (E.IsLiving() && !E.TypeName.EndsWith(TEXT("strider"))) // LivingEntity.aiStep :3029-3062 for a mob the client does not move itself (a strider has its own tick in MCEntityMotion.cpp)
		{
			if (!E.IsInterpolating()) E.Delta *= 0.98; if (FMath::Abs(E.Delta.Y) < 0.003) E.Delta.Y = 0.0;
			if (E.TypeName.EndsWith(TEXT("player"))) { if (E.Delta.X * E.Delta.X + E.Delta.Z * E.Delta.Z < 9.0E-6) E.Delta.X = E.Delta.Z = 0.0; }
			else { if (FMath::Abs(E.Delta.X) < 0.003) E.Delta.X = 0.0; if (FMath::Abs(E.Delta.Z) < 0.003) E.Delta.Z = 0.0; }
		}
		else if ((E.TypeName.EndsWith(TEXT("boat")) || E.TypeName.EndsWith(TEXT("raft"))) && !PlayerRideChain.Contains(E.Eid)) E.Delta = FVector::ZeroVector; // AbstractBoat.tick :241-244

		// Minecart behaviour tick, split by the MINECART_IMPROVEMENTS flag (GMCMinecartImprovements above).
		if (E.TypeName.EndsWith(TEXT("minecart")))
		{
			if (GMCMinecartImprovements)
			{
				// NewMinecartBehavior.tick client branch (:58-62): minecarts advance their lerp every tick.
				// (The setOnRails part at :60-61 is render-side, handled by MCVehiclePose.)
				TickMinecartLerp(E, MinecartLerps.FindOrAdd(E.Eid));
			}
			else if (!E.IsInterpolating())
			{
				// OldMinecartBehavior.tick client branch (:86-91): reapplyPosition (Entity.java:494-497)
				// re-sets the current position (lastKnownPosition is not modelled), so only the wraps remain.
				E.Pitch = FMath::Fmod(E.Pitch, 360.0f); // :89 setXRot(getXRot() % 360.0F)
				E.Yaw = FMath::Fmod(E.Yaw, 360.0f);     // :90 setYRot(getYRot() % 360.0F)
			}
		}
	}
}

void FMCEntityStore::LerpHeadTo(FMCEntityRecord& E, float YHeadRot)
{
	// LivingEntity.lerpHeadTo (:3282-3284)
	E.LerpYHeadRot = YHeadRot;
	E.LerpHeadSteps = 3;
}

// --- Wire parsers ----------------------------------------------------------------------

FVector FMCEntityStore::ReadLpVec3(FMCReader& R)
{
	// LpVec3.read (LpVec3.java:24-39)
	const uint8 B0 = R.ReadUByte();
	if (B0 == 0) return FVector::ZeroVector;
	const uint8 B1 = R.ReadUByte();
	const uint32 Highest = (uint32)R.ReadUInt();
	const uint64 Buffer = ((uint64)Highest << 16) | ((uint64)B1 << 8) | (uint64)B0;
	int32 Scale = B0 & 3;
	if (B0 & 4) Scale |= R.ReadVarInt() << 2;
	auto Unpack = [](uint32 V) -> float
	{
		const uint32 M = FMath::Min(V & 32767u, 32766u);
		return (float)M * 2.0f / 32766.0f - 1.0f;
	};
	const float X = (float)Unpack((uint32)(Buffer >> 3)) * Scale;
	const float Y = (float)Unpack((uint32)(Buffer >> 18)) * Scale;
	const float Z = (float)Unpack((uint32)(Buffer >> 33)) * Scale;
	return FVector(X, Y, Z);
}

void FMCEntityStore::ReadVecDelta(FMCReader& R, FMCEntityRecord& E, int32 StepCount,
	bool& bOutStartImmediately, TArray<FMCEntityStep>& OutSteps, FVector& OutEnd)
{
	// VecDelta.read (VecDelta.java:22-49)
	bOutStartImmediately = false;
	OutSteps.Reset();

	if (StepCount <= 0)
	{
		// Linear: 3 shorts
		const int32 Xa = R.ReadShort(), Ya = R.ReadShort(), Za = R.ReadShort();
		OutEnd = MCDecodeDelta(E.DeltaBase, Xa, Ya, Za);
		// handleMoveEntity (ClientPacketListener.java:684): positionCodec.setBase(endPosition)
		E.DeltaBase = OutEnd;
		return;
	}

	bOutStartImmediately = R.ReadBool();
	FVector Base = E.DeltaBase;
	for (int32 i = 0; i < StepCount; ++i)
	{
		const int32 Ticks = R.ReadVarInt();
		const int32 Xa = R.ReadShort(), Ya = R.ReadShort(), Za = R.ReadShort();
		// VecDelta.Stepped.decode (:100-115): decode against running base, setBase per step
		const FVector P = MCDecodeDelta(Base, Xa, Ya, Za);
		FMCEntityStep S;
		S.Pos = P;
		S.Weight = (float)Ticks;
		OutSteps.Add(S);
		Base = P;
	}
	// decode restores the original base; handleMoveEntity then setBase(endPosition).
	OutEnd = OutSteps.Num() > 0 ? OutSteps.Last().Pos : Base;
	E.DeltaBase = OutEnd;
}

void FMCEntityStore::ReadPositionPath(FMCReader& R, TArray<FMCEntityStep>& OutSteps,
	FVector& OutEnd, bool& bOutStartImmediately, bool& bOutStepped)
{
	// PositionPath.STREAM_CODEC (PositionPath.java:11-56): VarInt type id (enumCodec).
	OutSteps.Reset();
	bOutStartImmediately = false;
	const int32 Type = R.ReadVarInt();
	bOutStepped = (Type == 1);
	if (Type == 0)
	{
		// LINEAR: Vec3.STREAM_CODEC = 3 doubles
		// Sequential locals (MSVC right-to-left ctor arg eval would swap x/z).
		const double Ex = R.ReadDouble();
		const double Ey = R.ReadDouble();
		const double Ez = R.ReadDouble();
		OutEnd = FVector(Ex, Ey, Ez);
		return;
	}
	// STEPPED: list of PositionStep (3 doubles + VarInt tickOffset) + bool startImmediately
	const int32 Count = R.ReadVarInt();
	for (int32 i = 0; i < Count; ++i)
	{
		FMCEntityStep S;
		// Sequential locals (MSVC right-to-left ctor arg eval would swap x/z).
		const double Sx = R.ReadDouble();
		const double Sy = R.ReadDouble();
		const double Sz = R.ReadDouble();
		S.Pos = FVector(Sx, Sy, Sz);
		S.Weight = (float)R.ReadVarInt();
		OutSteps.Add(S);
	}
	bOutStartImmediately = R.ReadBool();
	OutEnd = OutSteps.Num() > 0 ? OutSteps.Last().Pos : FVector::ZeroVector;
}

// ResolvableProfile.STREAM_CODEC (ResolvableProfile.java:35-42): either(GAME_PROFILE, Partial)
// + PlayerSkin.Patch (PlayerSkin.java:49-56). ByteBufCodecs.either: bool true -> left.
static bool MCReadResolvableProfile(FMCReader& R, FMCMetaValue& V)
{
	const TSharedPtr<FMCProfile> P = MakeShared<FMCProfile>(); P->Read(R); V.UuidUnused = P->ProfileId(); V.Str = P->Name; V.Profile = P;
	return true;
}

bool FMCEntityStore::SkipItemStack(FMCReader& R,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs,
	int32& OutCount, int32& OutItemId)
{
	// ItemStack.OPTIONAL_STREAM_CODEC (ItemStack.java:125,:172-197): varint count; <=0 empty;
	// else varint item id + DataComponentPatch.STREAM_CODEC.
	// P4F: capture count + item wire id (ItemEntity DATA_ITEM key 0, serializer 7) instead
	// of discarding — the item-entity billboard (MCEntityActor) renders GItemIcons[ItemId].
	OutCount = R.ReadVarInt();
	OutItemId = 0;
	if (OutCount <= 0) return true;
	OutItemId = R.ReadVarInt(); // item id (Items.java declaration-order wire id)
	return SkipDataComponentPatch(R, Regs);
}

bool FMCEntityStore::SkipDataComponentPatch(FMCReader& R, const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs) { return MC_ReadItemPatch(R, Regs, nullptr); }

bool FMCEntityStore::ReadMetadataFrame(FMCReader& R, FMCEntityRecord& E,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs)
{
	// ClientboundSetEntityDataPacket.java:17-43: loop UByte id (255 = end); each entry =
	// SynchedEntityData.DataValue.read (SynchedEntityData.java:222-244): VarInt serializerId
	// + payload. Serializer ids = EntityDataSerializers.java:164-206 registration order.
	while (!R.Eof())
	{
		const uint8 Key = R.ReadUByte();
		if (Key == 255) return true;
		const int32 SerId = R.ReadVarInt();
		FMCMetaValue V;
		V.SerializerId = SerId;

		switch (SerId)
		{
		case 0: V.IntVal = R.ReadByte(); break; // BYTE
		case 1: V.IntVal = R.ReadVarInt(); break; // INT
		case 2: V.LongVal = R.ReadVarLong(); break; // LONG
		case 3: V.Floats.Add(R.ReadFloat()); break; // FLOAT
		case 4: V.Str = R.ReadUtf(); break; // STRING
		case 5: case 6: if (SerId == 5 || R.ReadBool()) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; V.Rich = MakeShared<FMCRichText>(MCHud_Text(T)); } break; // COMPONENT, OPTIONAL_COMPONENT
		case 7: // ITEM_STACK — P4F captures count + item id for the item-entity billboard
			{
				FMCEquipItem It; V.IntVal = V.ItemCount = R.ReadVarInt(); if (V.ItemCount <= 0) break;
				V.ItemId = R.ReadVarInt(); if (!MC_ReadItemPatch(R, Regs, &It)) return false;
				V.Dye = It.Dye; V.bFoil = It.bFoil; V.Fireworks = It.Fireworks; V.MapId = It.MapId; V.bHasPotion = It.bHasPotion; V.PotionColor = It.PotionColor; V.FireworkExplosion = It.FireworkExplosion; // MapId: ItemFrameRenderer.java:128-132 getFramedMapId -> map picture; potion/firework colors for the item tints
				V.BannerPatterns = MoveTemp(It.BannerPatterns); V.BaseColor = It.BaseColor; // Q337: the stack's own BANNER_PATTERNS / BASE_COLOR (BannerPatternLayers.java:88-89, DataComponents.java:326-328), filled by MC_ReadItemPatch
				V.Trim = It.TrimMaterial; V.Pack = It.Pack; V.Str = MoveTemp(It.CustomName); // Q156: the stack's custom_name (Str is unused by serializer 7); ItemFrameRenderer.java:106-107 getCustomName()
			}
			break;
		case 8: V.IntVal = R.ReadBool() ? 1 : 0; break; // BOOLEAN
		case 9: for (int i = 0; i < 3; ++i) V.Floats.Add(R.ReadFloat()); break; // ROTATIONS
		case 10: V.LongVal = R.ReadLong(); break; // BLOCK_POS (packed long)
		case 11: V.IntVal = R.ReadBool() ? 1 : 0; if (V.IntVal) V.LongVal = R.ReadLong(); break; // IntVal: present // OPTIONAL_BLOCK_POS
		case 12: V.IntVal = R.ReadVarInt(); break; // DIRECTION
		case 13: if (R.ReadBool()) { V.IntVal = 1; V.Str = R.ReadUUID().ToString(); } break; // OPTIONAL_LIVING_ENTITY_REFERENCE: the owner of a tame animal
		case 14: V.IntVal = R.ReadVarInt(); break; // BLOCK_STATE
		case 15: V.IntVal = R.ReadVarInt(); break; // OPTIONAL_BLOCK_STATE (0 = empty)
		case 16: case 17: // PARTICLE, PARTICLES
		{
			UMCConnection* C = MCSound_Connection(); if (!C) return false; V.Particles = MakeShared<TArray<mcp::ParticleOptions>>();
			for (int32 N = SerId == 16 ? 1 : R.ReadVarInt(); N > 0; --N) if (!MCParticles::Read(R, V.Particles->AddDefaulted_GetRef(), *C)) return false;
			break;
		}
		case 18: for (int i = 0; i < 3; ++i) V.IntArr.Add(R.ReadVarInt()); break; // VILLAGER_DATA
		case 19: V.IntVal = R.ReadVarInt(); break; // OPTIONAL_UNSIGNED_INT
		case 20: V.IntVal = R.ReadVarInt(); break; // POSE
		case 21: case 22: case 23: case 24: case 25: case 26: case 27: case 28: case 29:
		case 30: case 31: case 32:
			V.IntVal = R.ReadVarInt(); break; // *_VARIANT / *_SOUND_VARIANT / NAUTILUS (holderRegistry varint)
		case 33: if (R.ReadBool()) { R.ReadUtf(); V.LongVal = R.ReadLong(); } break; // OPTIONAL_GLOBAL_POS
		case 34: // PAINTING_VARIANT: ByteBufCodecs.holder, id + 1, 0 = the variant itself follows (PaintingVariant.java:28-44)
			V.IntVal = MCReg_ReadHolder(TEXT("painting_variant"), R); break;
		case 35: V.IntVal = R.ReadVarInt(); break; // SNIFFER_STATE
		case 36: V.IntVal = R.ReadVarInt(); break; // ARMADILLO_STATE
		case 37: V.IntVal = R.ReadVarInt(); break; // COPPER_GOLEM_STATE
		case 38: V.IntVal = R.ReadVarInt(); break; // WEATHERING_COPPER_STATE
		case 39: for (int i = 0; i < 3; ++i) V.Floats.Add(R.ReadFloat()); break; // VECTOR3
		case 40: for (int i = 0; i < 4; ++i) V.Floats.Add(R.ReadFloat()); break; // QUATERNION
		case 41: if (!MCReadResolvableProfile(R, V)) return false; break; // RESOLVABLE_PROFILE
		case 42: V.IntVal = R.ReadVarInt(); break; // HUMANOID_ARM
		case 43: V.IntVal = R.ReadVarInt(); break; // DYE_COLOR
		default:
			MCEntLog(FString::Printf(TEXT("MCEntityStore: unknown entity data serializer %d (key %d), metadata frame truncated"), SerId, Key));
			return false;
		}
		E.Metadata.Add(Key, V); ++E.MetaSerial;
	}
	MCEntLog(FString::Printf(TEXT("MCEntityStore: metadata frame for eid %d truncated (out of bytes)"), E.Eid));
	return false;
}

// --- Q290: Entity.viewScale + Entity.shouldRenderAtSqrDistance and every override ---

// Entity.viewScale static, default 1.0 (Entity.java:215); set every frame by LevelExtractor.java:262.
static double GMCEntityViewScale = 1.0;

// Entity.getViewScale (Entity.java:3397-3399).
double MCEntity_GetViewScale() { return GMCEntityViewScale; }

// LevelExtractor.java:262: Entity.setViewScale(Math.clamp(getEffectiveRenderDistance() / 8.0, 1.0, 2.5) * options.entityDistanceScaling().get()).
// Env.RenderDistance = min(mc.renderdistance, JoinGameChunkRadius) (MCUnrealPlayerController.cpp:3211) = Options.getEffectiveRenderDistance (Options.java:2026-2028).
void MCEntity_UpdateViewScale()
{
	GMCEntityViewScale = FMath::Clamp(FMCEnvironment::Get().RenderDistance / 8.0, 1.0, 2.5) * GMCOptions.Get(TEXT("entityDistanceScaling"));
}

// AABB.getSize() = (xSize + ySize + zSize) / 3.0 (AABB.java:267-272); the footprint is square: x = z = width, y = height (MCEntity_Box, MCBabyDims.h:33).
// Entities with a box of their own shape (frames, paintings, shulkers) come through MCEntity_WorldBox.
static double MCEntity_BoxSize(const FMCEntityRecord& R, const FString& T)
{
	if (T == TEXT("painting") || T == TEXT("shulker")) { FVector Lo, Hi; if (MCEntity_WorldBox(R, Lo, Hi)) return (Hi.X - Lo.X + Hi.Y - Lo.Y + Hi.Z - Lo.Z) / 3.0; }
	const FVector2f B = MCEntity_Box(R, T);
	return ((double)B.X * 2.0 + (double)B.Y) / 3.0;
}

// Entity.shouldRenderAtSqrDistance (Entity.java:2093-2101) + every override (grep shouldRenderAtSqrDistance in m264/c264).
// TickCount = Entity.tickCount: FMCThingVisual::Age for the projectile types that read it, 0 for living types (none read it).
// T = the type name without "minecraft:".
bool MCEntity_ShouldRenderAtSqrDistance(const FMCEntityRecord& R, const FString& T, double DistanceSqr, int32 TickCount)
{
	if (T == TEXT("trident")) return true; // ThrownTrident.shouldRender (:221-224) replaces the whole distance test
	const double VS = GMCEntityViewScale; // Entity.viewScale
	const double Box = MCEntity_BoxSize(R, T); // getBoundingBox().getSize()
	// RemotePlayer.java:20-27: box * 10.0, NaN -> 1.0, * 64.0 * viewScale.
	if (T == TEXT("player"))
	{
		double Size = Box * 10.0; if (FMath::IsNaN(Size)) Size = 1.0;
		Size *= 64.0 * VS;
		return DistanceSqr < Size * Size;
	}
	// ItemFrame.java:186-190: fixed 16.0, * 64.0 * viewScale.
	if (T == TEXT("item_frame") || T == TEXT("glow_item_frame")) return DistanceSqr < FMath::Square(16.0 * 64.0 * VS);
	// LightningBolt.java:222-225: no box, 64.0 * viewScale.
	if (T == TEXT("lightning_bolt")) return DistanceSqr < FMath::Square(64.0 * VS);
	// EndCrystal.java:141-142: super.shouldRenderAtSqrDistance OR getBeamTarget() != null (EndCrystalRenderer.java:69 repeats it at renderer level).
	if (T == TEXT("end_crystal"))
	{
		const FMCMetaValue* Beam = R.Metadata.Find(MCKey::EndCrystal::DATA_BEAM_TARGET);
		if (Beam && Beam->IntVal != 0) return true; // OPTIONAL_UNSIGNED_INT presence (MCObjectVisual.cpp:171)
		double Size = Box; if (FMath::IsNaN(Size)) Size = 1.0;
		Size *= 64.0 * VS;
		return DistanceSqr < Size * Size;
	}
	// ArmorStand.java:360-368: box * 4.0, NaN or 0.0 -> 4.0, * 64.0 (NO viewScale).
	if (T == TEXT("armor_stand"))
	{
		double Size = Box * 4.0; if (FMath::IsNaN(Size) || Size == 0.0) Size = 4.0;
		Size *= 64.0;
		return DistanceSqr < Size * Size;
	}
	// LeashFenceKnotEntity.java:57-59: fixed 1024.0 (registry name leash_knot).
	if (T == TEXT("leash_knot")) return DistanceSqr < 1024.0;
	// Phantom.java:167-169: always renders.
	if (T == TEXT("phantom")) return true;
	// EyeOfEnder.java:60-72: first 2 ticks within 12.25 (3.5 squared) hidden, then box * 4.0 (NaN -> 4.0) * 64.0.
	if (T == TEXT("eye_of_ender"))
	{
		if (TickCount < 2 && DistanceSqr < 12.25) return false;
		double Size = Box * 4.0; if (FMath::IsNaN(Size)) Size = 4.0;
		Size *= 64.0;
		return DistanceSqr < Size * Size;
	}
	// FireworkRocketEntity.java:103-105 + :108-110: within 4096.0 and not attached (:257-259 isAttachedToEntity = OPTIONAL_UNSIGNED_INT present, key DATA_ATTACHED_TO_TARGET).
	if (T == TEXT("firework_rocket"))
	{
		const FMCMetaValue* Attached = R.Metadata.Find(MCKey::FireworkRocketEntity::DATA_ATTACHED_TO_TARGET);
		return DistanceSqr < 4096.0 && !(Attached && Attached->IntVal != 0);
	}
	// FishingHook.java:150-153: fixed 4096.0 (the local size = 64.0 there is unused in Java).
	if (T == TEXT("fishing_bobber")) return DistanceSqr < 4096.0;
	// ShulkerBullet.java:266-268: fixed 16384.0.
	if (T == TEXT("shulker_bullet")) return DistanceSqr < 16384.0;
	// ThrowableProjectile.java:23-35 (snowball, egg, ender_pearl, ice_ball, experience_bottle, splash_potion, lingering_potion):
	// first 2 ticks within 12.25 hidden, then box * 4.0 (NaN -> 4.0) * 64.0.
	if (T == TEXT("snowball") || T == TEXT("egg") || T == TEXT("ender_pearl") || T == TEXT("ice_ball") || T == TEXT("experience_bottle") || T == TEXT("splash_potion") || T == TEXT("lingering_potion"))
	{
		if (TickCount < 2 && DistanceSqr < 12.25) return false;
		double Size = Box * 4.0; if (FMath::IsNaN(Size)) Size = 4.0;
		Size *= 64.0;
		return DistanceSqr < Size * Size;
	}
	// AbstractArrow.java:131-139 (arrow, spectral_arrow): box * 10.0 (NaN -> 1.0) * 64.0 * viewScale.
	if (T == TEXT("arrow") || T == TEXT("spectral_arrow"))
	{
		double Size = Box * 10.0; if (FMath::IsNaN(Size)) Size = 1.0;
		Size *= 64.0 * VS;
		return DistanceSqr < Size * Size;
	}
	// WindCharge.java:83-85: first 2 ticks within 12.25 (MIN_CAMERA_DISTANCE_SQUARED = Mth.square(3.5F), :28) hidden, then the AbstractHurtingProjectile rule below.
	if (T == TEXT("wind_charge") && TickCount < 2 && DistanceSqr < 12.25) return false;
	// Fireball.java:78-80 (fireball, small_fireball): first 2 ticks within 12.25 hidden, then the AbstractHurtingProjectile rule below.
	if ((T == TEXT("fireball") || T == TEXT("small_fireball")) && TickCount < 2 && DistanceSqr < 12.25) return false;
	// AbstractHurtingProjectile.java:57-65 (wither_skull, dragon_fireball :57-59 direct kids, breeze_wind_charge, plus the wind_charge/fireball supers):
	// box * 4.0 (NaN -> 4.0) * 64.0, NO viewScale.
	if (T == TEXT("wither_skull") || T == TEXT("dragon_fireball") || T == TEXT("breeze_wind_charge") || T == TEXT("wind_charge") || T == TEXT("fireball") || T == TEXT("small_fireball"))
	{
		double Size = Box * 4.0; if (FMath::IsNaN(Size)) Size = 4.0;
		Size *= 64.0;
		return DistanceSqr < Size * Size;
	}
	// Display.java:476-478 (text/item/block display): distanceSqr < Mth.square(getViewRange() * 64.0 * getViewScale()); viewRange FLOAT key 17, default 1.0F (:203).
	if (T == TEXT("text_display") || T == TEXT("item_display") || T == TEXT("block_display"))
	{
		const FMCMetaValue* VR = R.Metadata.Find(MCKey::Display::DATA_VIEW_RANGE_ID);
		const double Range = VR && VR->Floats.Num() > 0 ? (double)VR->Floats[0] : 1.0;
		const double Size = Range * 64.0 * VS;
		return DistanceSqr < Size * Size;
	}
	// Entity.java:2093-2101 base: box size (NaN -> 1.0) * 64.0 * viewScale.
	double Size = Box; if (FMath::IsNaN(Size)) Size = 1.0;
	Size *= 64.0 * VS;
	return DistanceSqr < Size * Size;
}