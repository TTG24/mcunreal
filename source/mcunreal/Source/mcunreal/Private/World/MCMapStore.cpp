#include "World/MCMapStore.h"

// Filled maps: ClientboundMapItemDataPacket -> client-side MapItemSavedData replica.

// Store keyed by MapId (client map data is per-map-id; ClientboundMapItemDataPacket.java:20).
static TMap<int32, FMCMap> GMCMaps;

static FMCMap* MCMap_GetOrAdd(int32 Id)
{
	FMCMap* Found = GMCMaps.Find(Id);
	if (!Found) { Found = &GMCMaps.Add(Id); Found->Id = Id; } return Found; // default ctor gives zeroed 16384 colors (MapItemSavedData.java:70)
}

// MapDecorationTypes registration order = holderRegistry wire ids (MapDecorationTypes.java:11-50).
// Sprite = assetName (2nd register arg, used by getSpriteLocation, MapDecoration.java:31-33);
// bRenderOnFrame = showOnItemFrame (3rd arg, MapDecoration.java:35-37).
struct FMCMapDecorationTypeDef { const TCHAR* Sprite; bool bRenderOnFrame; };
static const FMCMapDecorationTypeDef GMCMapDecorationTypes[40] = {
	{ TEXT("player"), false },            // :11
	{ TEXT("frame"), true },              // :12
	{ TEXT("red_marker"), false },        // :13
	{ TEXT("blue_marker"), false },       // :14
	{ TEXT("target_x"), true },           // :15
	{ TEXT("target_point"), true },       // :16
	{ TEXT("player_off_map"), false },    // :17
	{ TEXT("player_off_limits"), false }, // :18
	{ TEXT("woodland_mansion"), true },   // :19 key "mansion"
	{ TEXT("ocean_monument"), true },     // :20 key "monument"
	{ TEXT("white_banner"), true },       // :21
	{ TEXT("orange_banner"), true },      // :22
	{ TEXT("magenta_banner"), true },     // :23
	{ TEXT("light_blue_banner"), true },  // :24
	{ TEXT("yellow_banner"), true },      // :25
	{ TEXT("lime_banner"), true },        // :26
	{ TEXT("pink_banner"), true },        // :27
	{ TEXT("gray_banner"), true },        // :28
	{ TEXT("light_gray_banner"), true },  // :29
	{ TEXT("cyan_banner"), true },        // :30
	{ TEXT("purple_banner"), true },      // :31
	{ TEXT("blue_banner"), true },        // :32
	{ TEXT("brown_banner"), true },       // :33
	{ TEXT("green_banner"), true },       // :34
	{ TEXT("red_banner"), true },         // :35
	{ TEXT("black_banner"), true },       // :36
	{ TEXT("red_x"), true },              // :37
	{ TEXT("desert_village"), true },     // :38
	{ TEXT("plains_village"), true },     // :39
	{ TEXT("savanna_village"), true },    // :40
	{ TEXT("snowy_village"), true },      // :41
	{ TEXT("taiga_village"), true },      // :42
	{ TEXT("jungle_temple"), true },      // :43
	{ TEXT("swamp_hut"), true },          // :44
	{ TEXT("trial_chambers"), true },     // :45
	{ TEXT("abandoned_camp"), true },     // :46
	{ TEXT("ancient_city"), true },       // :47
	{ TEXT("desert_pyramid"), true },     // :48
	{ TEXT("mineshaft"), true },          // :49
	{ TEXT("warm_ocean_ruins"), true },   // :50 key "ocean_ruin_warm"
};

// MapColor col per id (MapColor.java:10-71); ids 62,63 unregistered -> byIdUnsafe NONE (MapColor.java:130-133).
static const int32 GMCMapColorRgb[64] = {
	0, 8368696, 16247203, 13092807, 16711680, 10526975, 10987431, 31744,
	16777215, 10791096, 9923917, 7368816, 4210943, 9402184, 16776437, 14188339,
	11685080, 6724056, 15066419, 8375321, 15892389, 5000268, 10066329, 5013401,
	8339378, 3361970, 6704179, 6717235, 10040115, 1644825, 16445005, 6085589,
	4882687, 55610, 8476209, 7340544, 13742497, 10441252, 9787244, 7367818,
	12223780, 6780213, 10505550, 3746083, 8874850, 5725276, 8014168, 4996700,
	4993571, 5001770, 9321518, 2430480, 12398641, 9715553, 6035741, 1474182,
	3837580, 5647422, 1356933, 6579300, 14200723, 8365974, 0, 0
};

// Brightness LOW/NORMAL/HIGH/LOWEST = ids 0..3 with modifiers (MapColor.java:144-148).
static const int32 GMCMapBrightnessModifier[4] = { 180, 220, 255, 135 };

void MCMap_Read(FMCReader& R)
{
	const int32 Id = R.ReadVarInt(); // MapId.STREAM_CODEC = VAR_INT (MapId.java:19)
	FMCMap& Map = *MCMap_GetOrAdd(Id);
	Map.Scale = (uint8)R.ReadByte(); // ByteBufCodecs.BYTE (ClientboundMapItemDataPacket.java:23)
	Map.bLocked = R.ReadBool();      // ByteBufCodecs.BOOL (:24)

	if (R.ReadBool()) // Optional<List<MapDecoration>> (:26): bool + VarInt count + elements
	{
		int32 Count = R.ReadVarInt(); // ByteBufCodecs.list()
		Count = FMath::Max(0, Count);
		Count = FMath::Min(Count, R.Remaining() / 5); // min bytes per decoration: VarInt type + 3 bytes + name bool
		Map.Decorations.Reset();
		Map.Decorations.SetNum(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			FMCMapDecoration& Dec = Map.Decorations[i];
			const int32 TypeId = R.ReadVarInt(); // holderRegistry runtime id (MapDecorationType.java:14)
			if (TypeId >= 0 && TypeId < 40)
			{
				Dec.Sprite = GMCMapDecorationTypes[TypeId].Sprite;
				Dec.bRenderOnFrame = GMCMapDecorationTypes[TypeId].bRenderOnFrame;
			}
			Dec.X = R.ReadByte(); // ByteBufCodecs.BYTE (MapDecoration.java:17)
			Dec.Y = R.ReadByte(); // :19
			Dec.Rot = (int8)(R.ReadByte() & 15); // :21, masked in compact ctor (:28)
			Dec.bHasName = R.ReadBool(); // ComponentSerialization.OPTIONAL_STREAM_CODEC = optional(STREAM_CODEC) (MapDecoration.java:22, ComponentSerialization.java:39)
			if (Dec.bHasName && !FMCNbt_ReadTag(R, Dec.Name, true)) Dec.bHasName = false; // one NBT root tag
		}
	}

	const int32 Width = R.ReadUByte(); // MapPatch.STREAM_CODEC read (MapItemSavedData.java:573-584)
	if (Width > 0)
	{
		const int32 Height = R.ReadUByte();  // :576
		const int32 StartX = R.ReadUByte();  // :577
		const int32 StartY = R.ReadUByte();  // :578
		const int32 Len = R.ReadVarInt();    // FriendlyByteBuf.readByteArray = VarInt length + bytes (:579)
		const TArray<uint8> PatchColors = R.ReadBytes(Len);
		// applyToMap (:586-592) -> setColor writes colors[x + y*128] (:449-451)
		for (int32 Py = 0; Py < Height; ++Py)
		{
			for (int32 Px = 0; Px < Width; ++Px)
			{
				const int32 Src = Px + Py * Width; // mapColors[x + y * width] (:589)
				if (Src >= PatchColors.Num()) break;
				const int32 Dst = StartX + Px + (StartY + Py) * 128;
				if (Dst >= 0 && Dst < Map.Colors.Num()) Map.Colors[Dst] = PatchColors[Src];
			}
		}
	}

	++Map.Revision; // client-side change counter for consumers; Java has no equivalent field
}

const FMCMap* MCMap_Find(int32 Id)
{
	return GMCMaps.Find(Id);
}

uint32 MCMap_Argb(uint8 Packed)
{
	const int32 Val = Packed; // val = packedId & 0xFF (MapColor.getColorFromPackedId, MapColor.java:135-138)
	const int32 Id = Val >> 2; // byIdUnsafe(val >> 2) (:137)
	if (Id <= 0 || Id > 61) return 0; // NONE -> 0, unregistered ids resolve to NONE (:121-123, :130-133)
	const int32 Col = GMCMapColorRgb[Id];
	const int32 Mod = GMCMapBrightnessModifier[Val & 3]; // brightness = val & 3 (:137), ids 0..3 (MapColor.java:144-148)
	// scaleRGB(int color, int scale) overload chosen (modifier is int): ARGB.java:169-175
	const int32 R = FMath::Clamp((Col >> 16 & 0xFF) * Mod / 255, 0, 255); // channel truncated * mod / 255
	const int32 G = FMath::Clamp((Col >> 8 & 0xFF) * Mod / 255, 0, 255);
	const int32 B = FMath::Clamp((Col & 0xFF) * Mod / 255, 0, 255);
	return (uint32)((255 << 24) | (R << 16) | (G << 8) | B); // ARGB.color(a,r,g,b) (ARGB.java:70-72), alpha 0xFF from opaque() (:276-278)
}

void MCMap_Pixels(const FMCMap& M, TArray<FColor>& Out)
{
	Out.SetNumZeroed(128 * 128);
	for (int32 Py = 0; Py < 128; ++Py)
	{
		for (int32 Px = 0; Px < 128; ++Px)
		{
			const int32 Idx = Px + Py * 128; // MapTextureManager.java:95-99: i = x + y * 128
			if (Idx >= M.Colors.Num()) break;
			const uint32 Argb = MCMap_Argb(M.Colors[Idx]); // setPixel(x, y, getColorFromPackedId(colors[i])) (:98)
			Out[Idx] = FColor((uint8)(Argb >> 16), (uint8)(Argb >> 8), (uint8)Argb, (uint8)(Argb >> 24));
		}
	}
}