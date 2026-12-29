// MCAdvancements.cpp — Q41: ClientboundUpdateAdvancementsPacket reading and advancement progress logic.
#include "Gui/MCAdvancements.h"

// ClientboundUpdateAdvancementsPacket.java:25-37 wire order: BOOL shouldReset, List<PositionedAdvancement> added,
// Set<Identifier> removed, Map<Identifier, AdvancementProgress> progress, BOOL showAdvancements.
bool FMCAdvancements::Read(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text, TFunctionRef<bool(FMCReader&, int32& ItemId)> ReadIcon)
{
	const bool bReset = R.ReadBool(); // :26
	if (bReset) Reset(); // ClientAdvancements.java:39-45: shouldReset clears the tree and the progress map

	// added (:28): list codec = VarInt count + elements; negative count reads no elements (ByteBufCodecs.java:456-462).
	const int32 AddedCount = R.ReadVarInt();
	TArray<FEntry> Added; // Java removes (:47) before adding (:48), so buffer until the removed set is applied
	Added.Reserve(FMath::Min(FMath::Max(AddedCount, 0), 65536)); // Java initial capacity Math.min(count, 65536) (ByteBufCodecs.java:458)
	for (int32 i = 0; i < AddedCount; ++i)
	{
		FEntry E;
		E.Id = R.ReadUtf(); // AdvancementHolder.java:12-13: Identifier then Advancement; Identifier = one Utf (Identifier.java:20)
		// Advancement.java:53-61 STREAM_CODEC: optional parent, optional display, requirements, BOOL sendsTelemetryEvent.
		E.Parent = R.ReadBool() ? R.ReadUtf() : FString(); // :54 ByteBufCodecs.optional: false = absent, nothing follows
		if (R.ReadBool()) // :56 optional DisplayInfo
		{
			E.bDisplay = true;
			FNbtTag T;
			FMCNbt_ReadTag(R, T, true); E.Title = Text(T);        // DisplayInfo.java:63 title, TRUSTED_STREAM_CODEC = named NBT tag
			FMCNbt_ReadTag(R, T, true); E.Description = Text(T);  // :64 description
			if (!ReadIcon(R, E.IconItem)) E.IconItem = -1;        // :65 ItemStackTemplate icon (Item.STREAM_CODEC + VarInt count + DataComponentPatch); false = item id unresolvable
			const int32 TypeId = R.ReadVarInt();                  // :66 AdvancementType.STREAM_CODEC = enumCodec VarInt id (AdvancementType.java:19)
			E.Type = (TypeId >= 0 && TypeId <= 2) ? TypeId : 0;   // ids 0-2 (AdvancementType.java:14-16); out of range -> values()[0] = TASK (ByteBufCodecs.java:653-655)
			const int32 Flags = R.ReadInt();                      // :67 flags int
			if ((Flags & 1) != 0) { E.Background = R.ReadUtf(); E.Background.RemoveFromStart(TEXT("minecraft:")); E.Background = TEXT("textures/") + E.Background + TEXT(".png"); } // :68 background when flags&1; ClientAsset.ResourceTexture: id -> textures/<path>.png
			E.bToast = (Flags & 2) != 0;                          // :69 showToast
			E.bHidden = (Flags & 4) != 0;                         // :70 hidden; announceToChat is hardcoded false on the wire (:71)
		}
		// AdvancementRequirements.java:20-23: STRING_UTF8 list of lists = VarInt outer count + VarInt inner counts + Utf entries.
		const int32 Outer = R.ReadVarInt();
		E.Requirements.SetNum(FMath::Max(Outer, 0));
		for (int32 o = 0; o < Outer; ++o)
		{
			const int32 Inner = R.ReadVarInt();
			E.Requirements[o].SetNum(FMath::Max(Inner, 0));
			for (int32 s = 0; s < Inner; ++s) E.Requirements[o][s] = R.ReadUtf();
		}
		R.ReadBool(); // Advancement.java:60 sendsTelemetryEvent: consumed, no client-side use in this port
		E.X = R.ReadFloat(); // PositionedAdvancement x (ClientboundUpdateAdvancementsPacket.java:52)
		E.Y = R.ReadFloat(); // PositionedAdvancement y (:54)
		Added.Add(MoveTemp(E));
	}

	// removed (:30): collection(LinkedHashSet) = VarInt count + Identifiers; ClientAdvancements.java:47 tree.remove.
	const int32 RemovedCount = R.ReadVarInt();
	for (int32 i = 0; i < RemovedCount; ++i) All.Remove(R.ReadUtf());

	for (FEntry& E : Added) { const FString Key = E.Id; All.Add(Key, MoveTemp(E)); } // ClientAdvancements.java:48 tree.addAll (x/y stored on the entry, :50-55)

	// progress (:32): map = VarInt count + (Identifier key, AdvancementProgress value).
	// AdvancementProgress.java:45-47: map(STRING_UTF8, CriterionProgress); CriterionProgress.java:11-13 = optional INSTANT,
	// INSTANT = big-endian long epoch millis (ByteBufCodecs.java:270).
	const int32 ProgCount = R.ReadVarInt();
	TArray<TPair<FString, TMap<FString, int64>>> Progress;
	Progress.Reserve(FMath::Min(FMath::Max(ProgCount, 0), 65536)); // capacity cap per ByteBufCodecs.java:567
	for (int32 i = 0; i < ProgCount; ++i)
	{
		FString Id = R.ReadUtf();
		const int32 CritCount = R.ReadVarInt(); // AdvancementProgress criteria map count
		TMap<FString, int64> Done;
		Done.Reserve(FMath::Min(FMath::Max(CritCount, 0), 65536)); // capacity cap per ByteBufCodecs.java:567
		for (int32 c = 0; c < CritCount; ++c)
		{
			const FString Name = R.ReadUtf(); // criterion name (STRING_UTF8 key)
			const int64 Obtained = R.ReadBool() ? R.ReadLong() : 0; // optional instant; 0 = null obtained = not done
			Done.Add(Name, Obtained);
		}
		Progress.Add(MakeTuple(MoveTemp(Id), MoveTemp(Done)));
	}

	const bool bShowAdvancements = R.ReadBool(); // :34

	// ClientAdvancements.java:57-76 progress loop.
	for (const TPair<FString, TMap<FString, int64>>& P : Progress)
	{
		FEntry* E = All.Find(P.Key);
		if (!E) continue; // :58,73-75: progress for an unknown advancement = warn, ignored
		E->Done = P.Value; // :60 the received progress replaces the stored one
		// AdvancementProgress.update (AdvancementProgress.java:59-68): drop criteria outside the requirements, add missing ones as not done.
		TSet<FString> Names; // :60 requirements.names() (AdvancementRequirements.java:105-113): every name of every set
		for (const TArray<FString>& Set : E->Requirements)
			for (const FString& N : Set) Names.Add(N);
		for (auto It = E->Done.CreateIterator(); It; ++It)
			if (!Names.Contains(It.Key())) It.RemoveCurrent(); // :61 removeIf not in names
		for (const FString& N : Names)
			if (!E->Done.Contains(N)) E->Done.Add(N, 0); // :63-65 putIfAbsent
		if (!bReset && IsDone(*E)) // :63: toast logic only when the packet is not a reset
			if (bShowAdvancements && E->bDisplay && E->bToast) NewToasts.Add(P.Key); // :68-71 showAdvancements && display present && showToast
	}
	return true;
}

// AdvancementRequirements.test (AdvancementRequirements.java:38-50): empty requirements = false; every set needs one done criterion.
// isCriterionDone (AdvancementProgress.java:113-116): criterion present in the map and obtained non-null (Done value != 0).
bool FMCAdvancements::IsDone(const FEntry& E) const
{
	if (E.Requirements.IsEmpty()) return false; // :39-41
	for (const TArray<FString>& Set : E.Requirements) // :43-47
	{
		bool bAny = false;
		for (const FString& Name : Set) // anyMatch (:64-72)
		{
			const int64* Obtained = E.Done.Find(Name);
			if (Obtained && *Obtained != 0) { bAny = true; break; }
		}
		if (!bAny) return false;
	}
	return true;
}

// AdvancementProgress.getPercent (AdvancementProgress.java:118-126): empty criteria = 0; else completed requirement sets / total sets.
float FMCAdvancements::Percent(const FEntry& E) const
{
	if (E.Done.IsEmpty()) return 0.0F; // :119-121 criteria.isEmpty()
	int32 Complete = 0; // :124 countCompletedRequirements -> AdvancementRequirements.count (:52-62): one per satisfied set
	for (const TArray<FString>& Set : E.Requirements)
	{
		for (const FString& Name : Set) // anyMatch (:64-72)
		{
			const int64* Obtained = E.Done.Find(Name);
			if (Obtained && *Obtained != 0) { Complete++; break; }
		}
	}
	return Complete / (float)E.Requirements.Num();
}