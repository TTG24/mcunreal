#include "MCBuffer.h"

// NBT strings/names use DataOutput.writeUTF: fixed 2-byte big-endian length + modified UTF-8
// (StringTag.java:76 output.writeUTF; NbtIo compound entries write their names the same way).
// The protocol-level FMCReader::ReadUtf expects a VarInt length prefix (Utf8String.java:33-46
// VarInt.write) — using it here desyncs every block-entity tag containing a string.
static FString FMCNbt_ReadUtfShort(FMCReader& R)
{
	const int32 Len = (int32)R.ReadUShort();
	const int32 Take = FMath::Max(0, FMath::Min(Len, R.Remaining()));
	const uint8* Src = R.Peek(Take);
	R.Skip(Take);
	TArray<TCHAR> Chars;
	Chars.Reserve(Take);
	int32 i = 0;
	while (i < Take)
	{
		const uint8 B0 = Src[i];
		uint32 Cp;
		if ((B0 & 0x80) == 0) { Cp = B0; i += 1; }
		else if ((B0 & 0xE0) == 0xC0) { Cp = ((uint32)(B0 & 0x1F) << 6) | (Src[i + 1] & 0x3F); i += 2; }
		else if ((B0 & 0xF0) == 0xE0) { Cp = ((uint32)(B0 & 0x0F) << 12) | ((uint32)(Src[i + 1] & 0x3F) << 6) | (Src[i + 2] & 0x3F); i += 3; }
		else { Cp = ((uint32)(B0 & 0x07) << 18) | ((uint32)(Src[i + 1] & 0x3F) << 12) | ((uint32)(Src[i + 2] & 0x3F) << 6) | (Src[i + 3] & 0x3F); i += 4; }
		if (Cp > 0xFFFF)
		{
			const uint32 V = Cp - 0x10000;
			Chars.Add((TCHAR)(0xD800 + (V >> 10)));
			Chars.Add((TCHAR)(0xDC00 + (V & 0x3FF)));
		}
		else Chars.Add((TCHAR)Cp);
	}
	FString Result;
	const int32 Num = Chars.Num();
	if (Num > 0) Result.AppendChars(Chars.GetData(), Num);
	return Result;
}

static bool FMCNbt_ReadPayload(FMCReader& R, FNbtTag& Out, ENbtType Type)
{
	// Broken data must not end the game: no count larger than what is left, no nesting deeper than NbtAccounter allows (512), no reading on at the end. The packet is then given up, as in Java.
	static thread_local int32 Depth = 0; struct FDeeper { FDeeper() { ++Depth; } ~FDeeper() { --Depth; } } Deeper; if (Depth > 513) return false;
	switch (Type)
	{
	case ENbtType::End: return true;
	case ENbtType::Byte: Out.B = R.ReadByte(); Out.Type = Type; return true;
	case ENbtType::Short: Out.S = R.ReadShort(); Out.Type = Type; return true;
	case ENbtType::Int: Out.I = R.ReadInt(); Out.Type = Type; return true;
	case ENbtType::Long: Out.L = R.ReadLong(); Out.Type = Type; return true;
	case ENbtType::Float: Out.F = R.ReadFloat(); Out.Type = Type; return true;
	case ENbtType::Double: Out.D = R.ReadDouble(); Out.Type = Type; return true;
	case ENbtType::ByteArray:
	{
		const int32 Len = R.ReadInt();
		Out.ByteArray = R.ReadBytes(Len);
		Out.Type = Type;
		return true;
	}
	case ENbtType::String:
		Out.Str = FMCNbt_ReadUtfShort(R);
		Out.Type = Type;
		return true;
	case ENbtType::List:
	{
		const int8 ElemType = R.ReadByte();
		const int32 Len = R.ReadInt(); if (Len > R.Remaining() || (Len > 0 && ElemType == 0)) return false; if (Len <= 0) { Out.Type = Type; return true; }
		Out.Type = Type;
		Out.ListElementType.SetNum(Len);
		for (int32 i = 0; i < Len; ++i) Out.ListElementType[i] = static_cast<ENbtType>(ElemType);
		Out.List.SetNum(Len);
		for (int32 i = 0; i < Len; ++i)
		{
			TUniquePtr<FNbtTag> Elem = MakeUnique<FNbtTag>();
			if (!FMCNbt_ReadPayload(R, *Elem, static_cast<ENbtType>(ElemType))) return false;
			if (Elem->Type == ENbtType::Compound && Elem->Compound.Num() == 1) if (TUniquePtr<FNbtTag>* In = Elem->Compound.Find(FString())) if (In->IsValid()) { TUniquePtr<FNbtTag> V = MoveTemp(*In); Elem = MoveTemp(V); } // ListTag.tryUnwrap: a mixed list wraps its elements
			Out.List[i] = MoveTemp(Elem);
		}
		return true;
	}
	case ENbtType::Compound:
	{
		Out.Type = Type;
		while (true)
		{
			if (R.Remaining() <= 0) return false;
			const int8 TagType = R.ReadByte();
			if (TagType == 0) break; // TAG_End
			// CONT2 JOB 0a fix: NBT entry names are writeUTF and must be read into a LOCAL
			// string BEFORE the payload. FMCNbt_ReadPayload for a String entry assigns
			// Entry.Str, clobbering the name that was stored there (run: chest title
			// {translate:"container.chest"} came out key="container.chest", value Str="").
			FString Key = FMCNbt_ReadUtfShort(R);
			FNbtTag Entry;
			if (!FMCNbt_ReadPayload(R, Entry, static_cast<ENbtType>(TagType))) return false;
			Out.Compound.Add(MoveTemp(Key), MakeUnique<FNbtTag>(MoveTemp(Entry)));
		}
		return true;
	}
	case ENbtType::IntArray:
	{
		const int32 Len = R.ReadInt(); if (Len < 0 || Len > R.Remaining() / 4) return false;
		Out.IntArray.SetNum(Len);
		for (int32 i = 0; i < Len; ++i) Out.IntArray[i] = R.ReadInt();
		Out.Type = Type;
		return true;
	}
	case ENbtType::LongArray:
	{
		const int32 Len = R.ReadInt(); if (Len < 0 || Len > R.Remaining() / 8) return false;
		Out.LongArray.SetNum(Len);
		for (int32 i = 0; i < Len; ++i) Out.LongArray[i] = R.ReadLong();
		Out.Type = Type;
		return true;
	}
	}
	return false;
}

bool FMCNbt_ReadTag(FMCReader& R, FNbtTag& Out, bool bRoot)
{
	// Network NBT via FriendlyByteBuf.readNbt -> NbtIo.readAnyTag:
	//   [type byte][payload]  — NO top-level name field.
	//   (type==0 => End/null. Compound entries carry their own keys, read inside FMCNbt_ReadPayload.)
	const int8 TagType = R.ReadByte();
	if (TagType == 0) { Out.Type = ENbtType::End; return true; }
	Out.Type = static_cast<ENbtType>(TagType);
	return FMCNbt_ReadPayload(R, Out, static_cast<ENbtType>(TagType));
}

bool FMCNbt_ReadOptional(FMCReader& R, FNbtTag& Out)
{
	// writeAnyTag (NbtIo.java:150-155): the presence marker IS the tag type byte —
	// 0 => absent (EndTag), else the payload follows with NO second type field.
	// readAnyTag (NbtIo.java:145-148) reads it exactly once; reading it again here
	// desynced every block-entity tag (observed on chunk (-33,15): compound entry
	// "SpawnData" swallowed as root type, light stream left mid-NBT => LIGHTDESYNC).
	const int8 TagType = R.ReadByte();
	if (TagType == 0) { Out.Type = ENbtType::End; return true; }
	Out.Type = static_cast<ENbtType>(TagType);
	return FMCNbt_ReadPayload(R, Out, static_cast<ENbtType>(TagType));
}