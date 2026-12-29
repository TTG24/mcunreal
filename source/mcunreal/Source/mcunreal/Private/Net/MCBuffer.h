// MCBuffer.h: reads and writes the bytes of a packet: numbers, texts, places, trees of data.
#pragma once

#include "CoreMinimal.h"
#include "Templates/UniquePtr.h"

// Wire primitives matching net.minecraft.network.FriendlyByteBuf / ByteBufCodecs exactly (MC 26.4, protocol 778).
// All integers big-endian except VarInt/VarLong (LEB128, unsigned semantics, 32-bit VarInt max 5 bytes).

class FMCWriter
{
public:
	TArray<uint8> Data;

	void WriteByte(int8 V) { Data.Add(static_cast<uint8>(V)); }
	void WriteBool(bool V) { Data.Add(V ? 1 : 0); }
	void WriteUShort(uint16 V) { Data.Add((V >> 8) & 0xFF); Data.Add(V & 0xFF); }
	void WriteShort(int16 V) { WriteUShort(static_cast<uint16>(V)); }
	void WriteUInt(uint32 V) { for (int i = 3; i >= 0; --i) Data.Add((V >> (i * 8)) & 0xFF); }
	void WriteInt(int32 V) { WriteUInt(static_cast<uint32>(V)); }
	void WriteULong(uint64 V) { for (int i = 7; i >= 0; --i) Data.Add((V >> (i * 8)) & 0xFF); }
	void WriteLong(int64 V) { WriteULong(static_cast<uint64>(V)); }
	void WriteBlock(const FIntVector& B) { WriteULong((uint64)(B.X & 0x3FFFFFF) << 38 | (uint64)(B.Z & 0x3FFFFFF) << 12 | (uint64)(B.Y & 0xFFF)); } // the place of a block in one number
	void WriteFloat(float V) { uint32 B; FMemory::Memcpy(&B, &V, 4); WriteUInt(B); }
	void WriteDouble(double V) { uint64 B; FMemory::Memcpy(&B, &V, 8); WriteULong(B); }

	// Standard MC VarInt (up to 5 bytes; encodes full int32 range as unsigned)
	void WriteVarInt(int32 V)
	{
		uint32 U = static_cast<uint32>(V);
		while (true)
		{
			uint8 Byte = U & 0x7F;
			U >>= 7;
			if (U != 0) { Data.Add(Byte | 0x80); }
			else { Data.Add(Byte); break; }
		}
	}

	void WriteVarLong(int64 V)
	{
		uint64 U = static_cast<uint64>(V);
		while (true)
		{
			uint8 Byte = U & 0x7F;
			U >>= 7;
			if (U != 0) { Data.Add(Byte | 0x80); }
			else { Data.Add(Byte); break; }
		}
	}

	// Utf: VarInt(byte length) + UTF-8 bytes
	void WriteUtf(const FString& S, int32 MaxChars = INDEX_NONE)
	{
		FString Out = MaxChars == INDEX_NONE ? S : S.Left(MaxChars);
		const FTCHARToUTF8 Conv(*Out);
		const int32 Len = Conv.Length();
		WriteVarInt(Len);
		Data.Append(reinterpret_cast<const uint8*>(Conv.Get()), Len);
	}

	// UUID: two big-endian longs (most, least) — FGuid A,B = most; C,D = least
	void WriteUUID(const FGuid& G)
	{
		WriteLong(((int64)G.A << 32) | (int64)G.B);
		WriteLong(((int64)G.C << 32) | (int64)G.D);
	}

	void WriteBytes(const uint8* Src, int32 Count) { Data.Append(Src, Count); }
	void WriteBytes(const TArray<uint8>& Src) { Data.Append(Src); }

	// Optional<T>: bool + payload if true
	void WriteOptionalBool(bool Present) { WriteBool(Present); }
};

class FMCReader
{
public:
	FMCReader(const uint8* In, int32 InSize) : Ptr(In), Size(InSize), Pos(0) {}
	FMCReader(TArray<uint8>& Arr) : Ptr(Arr.GetData()), Size(Arr.Num()), Pos(0) {}

	bool Eof() const { return Pos >= Size; }
	int32 Remaining() const { return Size - Pos; }
	int32 Tell() const { return Pos; } // absolute read position (diagnostics in FMC_ParseChunk)
	const uint8* RawPtr() const { return Ptr; }
	int32 RawSize() const { return Size; }
	const uint8* Peek(int32 Count) const { return Ptr + Pos; }
	void Skip(int32 Count) { Pos = FMath::Min(Size, Pos + Count); }
	TArray<uint8> ReadBytes(int32 Count)
	{
		Count = FMath::Max(0, FMath::Min(Count, Size - Pos));
		TArray<uint8> Out;
		Out.SetNum(Count);
		FMemory::Memcpy(Out.GetData(), Ptr + Pos, Count);
		Pos += Count;
		return Out;
	}

	// Bounds-safe fixed-width big-endian reader: missing trailing bytes read as zero.
	template<typename T, int N> T ReadBE()
	{
		T V = 0;
		for (int i = 0; i < N; ++i) if (Pos + i < Size) V = (T)((V << 8) | Ptr[Pos + i]);
		Pos = FMath::Min(Size, Pos + N);
		return V;
	}

	int8 ReadByte() { return static_cast<int8>(Ptr[Pos < Size ? Pos++ : Size - 1]); }
	uint8 ReadUByte() { return Ptr[Pos < Size ? Pos++ : Size - 1]; }
	bool ReadBool() { return ReadUByte() != 0; }
	uint16 ReadUShort() { return ReadBE<uint16, 2>(); }
	int16 ReadShort() { return (int16)ReadUShort(); }
	uint32 ReadUInt() { return ReadBE<uint32, 4>(); }
	int32 ReadInt() { return (int32)ReadUInt(); }
	uint64 ReadULong() { return ReadBE<uint64, 8>(); }
	int64 ReadLong() { return (int64)ReadULong(); }
	float ReadFloat() { uint32 B = ReadUInt(); float F; FMemory::Memcpy(&F, &B, 4); return F; }
	double ReadDouble() { uint64 B = ReadULong(); double D; FMemory::Memcpy(&D, &B, 8); return D; }

	int32 ReadVarInt()
	{
		uint32 Result = 0;
		uint32 Shift = 0;
		while (true)
		{
			if (Pos >= Size) { Pos = Size; break; }
			uint8 B = Ptr[Pos++];
			Result |= (uint32)(B & 0x7F) << Shift;
			if ((B & 0x80) == 0) break;
			Shift += 7;
		}
		return static_cast<int32>(Result);
	}

	int64 ReadVarLong()
	{
		uint64 Result = 0;
		uint32 Shift = 0;
		while (true)
		{
			if (Pos >= Size) { Pos = Size; break; }
			uint8 B = Ptr[Pos++];
			Result |= (uint64)(B & 0x7F) << Shift;
			if ((B & 0x80) == 0) break;
			Shift += 7;
			check(Shift <= 63);
		}
		return static_cast<int64>(Result);
	}

	void SkipSound() { if (ReadVarInt() == 0) { ReadUtf(); if (ReadBool()) ReadFloat(); } } // SoundEvent.STREAM_CODEC: registry id + 1, or 0 and the sound in place
	FString ReadUtf(int32 MaxBytes = 32767 * 3)
	{
		int32 Len = ReadVarInt();
		if (Len < 0) Len = 0;
		if (Len > MaxBytes) Len = MaxBytes;
		if (Pos + Len > Size) Len = FMath::Max(0, Size - Pos); // desync: clamp to available instead of crashing
		const uint8* Src = Ptr + Pos;
		Pos += Len;

		// Manual UTF-8 -> UTF-16 decode. FUTF8ToTCHAR allocates exactly StringLength TCHARs with NO
		// null terminator (NullOffset=0 for non-null-terminated source) sitting in an inline allocator,
		// so FString(Conv.Get(), Len) overruns into uninitialized stack. Decode explicitly instead.
		TArray<TCHAR> Chars;
		Chars.Reserve(Len);
		int32 i = 0;
		while (i < Len)
		{
			const uint8 B0 = Src[i];
			uint32 Codepoint;
			if ((B0 & 0x80) == 0) { Codepoint = B0; i += 1; }
			else if ((B0 & 0xE0) == 0xC0) { Codepoint = ((uint32)(B0 & 0x1F) << 6) | (Src[i + 1] & 0x3F); i += 2; }
			else if ((B0 & 0xF0) == 0xE0) { Codepoint = ((uint32)(B0 & 0x0F) << 12) | ((uint32)(Src[i + 1] & 0x3F) << 6) | (Src[i + 2] & 0x3F); i += 3; }
			else { Codepoint = ((uint32)(B0 & 0x07) << 18) | ((uint32)(Src[i + 1] & 0x3F) << 12) | ((uint32)(Src[i + 2] & 0x3F) << 6) | (Src[i + 3] & 0x3F); i += 4; }
			if (Codepoint > 0xFFFF)
			{
				const uint32 V = Codepoint - 0x10000;
				Chars.Add((TCHAR)(0xD800 + (V >> 10)));
				Chars.Add((TCHAR)(0xDC00 + (V & 0x3FF)));
			}
			else
			{
				Chars.Add((TCHAR)Codepoint);
			}
		}

		FString Result;
		const int32 Num = Chars.Num();
		if (Num > 0) Result.AppendChars(Chars.GetData(), Num);
		return Result;
	}

	FGuid ReadUUID()
	{
		const int64 Most = ReadLong();
		const int64 Least = ReadLong();
		FGuid G;
		G.A = (uint32)(Most >> 32);
		G.B = (uint32)(Most & 0xFFFFFFFFLL);
		G.C = (uint32)(Least >> 32);
		G.D = (uint32)(Least & 0xFFFFFFFFLL);
		return G;
	}

	// MC packed block position long: X[63:38] Z[37:12] Y[11:0] (26.4: 26-bit horizontal, 12-bit Y)
	static void UnpackBlockPos(int64 Packed, int32& X, int32& Y, int32& Z)
	{
		const int64 MaskHZ = (1LL << 26) - 1;
		const int64 MaskY = (1LL << 12) - 1;
		int64 YRaw = Packed & MaskY;
		int64 ZRaw = (Packed >> 12) & MaskHZ;
		int64 XRaw = (Packed >> 38) & MaskHZ;
		if (YRaw & (1LL << 11)) YRaw -= (1LL << 12);
		if (ZRaw & (1LL << 25)) ZRaw -= (1LL << 26);
		if (XRaw & (1LL << 25)) XRaw -= (1LL << 26);
		X = static_cast<int32>(XRaw);
		Y = static_cast<int32>(YRaw);
		Z = static_cast<int32>(ZRaw);
	}

	// ChunkPos packing: upper 32 bits = x, lower 32 bits = z
	static void UnpackChunkPos(int64 Packed, int32& X, int32& Z)
	{
		X = static_cast<int32>(Packed >> 32);
		Z = static_cast<int32>(Packed & 0xFFFFFFFFLL);
	}

private:
	const uint8* Ptr;
	int32 Size;
	int32 Pos;
};

// ---- Minimal NBT (net.minecraft.nbt) — needed for registry data, chunk data, block entities ----

enum class ENbtType : uint8
{
	End = 0, Byte, Short, Int, Long, Float, Double, ByteArray, String, List, Compound, IntArray, LongArray
};

// NBT names differ by case (level.dat has both "version" and "Version"); FString keys of a TMap do not by default.
struct FMCNbtKeyFuncs : TDefaultMapKeyFuncs<FString, TUniquePtr<struct FNbtTag>, false>
{
	static bool Matches(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
	static uint32 GetKeyHash(const FString& K) { return FCrc::StrCrc32(*K); }
};

struct FNbtTag
{
	ENbtType Type = ENbtType::End;
	int8 B = 0;
	int16 S = 0;
	int32 I = 0;
	int64 L = 0;
	float F = 0.f;
	double D = 0.f;
	FString Str;
	TArray<uint8> ByteArray;
	TArray<int32> IntArray;
	TArray<int64> LongArray;
	TArray<ENbtType> ListElementType; // for List: element type of all elements
	TArray<TUniquePtr<FNbtTag>> List; // for List (pointer-indirected: self-referential struct)
	TMap<FString, TUniquePtr<FNbtTag>, FDefaultSetAllocator, FMCNbtKeyFuncs> Compound;

	// Default: written explicitly so FNbtTag X; / FNbtTag() stays available alongside the
	// user-written copy/move constructors below (registry entries MCConnection.cpp:1244, packet
	// readers, FMCDialogData::Payload/Dialog and every struct holding them).
	FNbtTag() = default;

	// Deep copy: List/Compound own children through TUniquePtr (deleted copy), so the implicit copy is
	// written out here (used when a dialog copies Conn->ServerLinks, MCGameScreens.cpp Open EKind::Dialog).
	FNbtTag(const FNbtTag& O)
		: Type(O.Type), B(O.B), S(O.S), I(O.I), L(O.L), F(O.F), D(O.D),
		  Str(O.Str), ByteArray(O.ByteArray), IntArray(O.IntArray), LongArray(O.LongArray),
		  ListElementType(O.ListElementType)
	{
		List.Reserve(O.List.Num());
		for (const TUniquePtr<FNbtTag>& P : O.List)
		{
			if (P) List.Add(MakeUnique<FNbtTag>(*P));
			else List.Add(TUniquePtr<FNbtTag>());
		}
		Compound.Reserve(O.Compound.Num());
		for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : O.Compound)
		{
			if (KV.Value) Compound.Add(KV.Key, MakeUnique<FNbtTag>(*KV.Value));
			else Compound.Add(KV.Key, TUniquePtr<FNbtTag>());
		}
	}

	// Move: declared explicitly because the user-defined copy constructor above suppresses the implicit one.
	FNbtTag(FNbtTag&& O) noexcept
		: Type(O.Type), B(O.B), S(O.S), I(O.I), L(O.L), F(O.F), D(O.D),
		  Str(MoveTemp(O.Str)), ByteArray(MoveTemp(O.ByteArray)), IntArray(MoveTemp(O.IntArray)),
		  LongArray(MoveTemp(O.LongArray)), ListElementType(MoveTemp(O.ListElementType)),
		  List(MoveTemp(O.List)), Compound(MoveTemp(O.Compound))
	{
	}

	// Assign: written out because the TUniquePtr-owning members delete both implicit ones — the
	// user-declared move ctor above deletes the implicit copy assignment and the user-declared
	// copy ctor deletes the implicit move assignment. Without these FNbtTag is unassignable, which
	// deletes FMCDialogData's implicit operator= (Dialog.Dialog = MoveTemp(Dlg),
	// MCGameScreens.cpp ShowDialog) and TArray<FMCDialogData> copies (Conn->ServerLinks).
	FNbtTag& operator=(const FNbtTag& O)
	{
		if (this != &O)
		{
			Type = O.Type; B = O.B; S = O.S; I = O.I; L = O.L; F = O.F; D = O.D;
			Str = O.Str; ByteArray = O.ByteArray; IntArray = O.IntArray; LongArray = O.LongArray;
			ListElementType = O.ListElementType;
			List.Empty();
			List.Reserve(O.List.Num());
			for (const TUniquePtr<FNbtTag>& P : O.List)
				List.Add(P ? MakeUnique<FNbtTag>(*P) : TUniquePtr<FNbtTag>());
			Compound.Empty();
			Compound.Reserve(O.Compound.Num());
			for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : O.Compound)
				Compound.Add(KV.Key, KV.Value ? MakeUnique<FNbtTag>(*KV.Value) : TUniquePtr<FNbtTag>());
		}
		return *this;
	}

	FNbtTag& operator=(FNbtTag&& O) noexcept
	{
		if (this != &O)
		{
			Type = O.Type; B = O.B; S = O.S; I = O.I; L = O.L; F = O.F; D = O.D;
			Str = MoveTemp(O.Str); ByteArray = MoveTemp(O.ByteArray); IntArray = MoveTemp(O.IntArray);
			LongArray = MoveTemp(O.LongArray); ListElementType = MoveTemp(O.ListElementType);
			List = MoveTemp(O.List); Compound = MoveTemp(O.Compound);
		}
		return *this;
	}

	// Convenience accessors
	const FNbtTag* Find(const FString& Key) const
	{
		const auto* Found = Compound.Find(Key);
		return Found ? Found->Get() : nullptr;
	}
	int32 GetInt(const FString& Key, int32 Def = 0) const
	{
		const FNbtTag* T = Find(Key);
		return T ? T->I : Def;
	}
};

// Reads a named or unnamed tag per MC NBT wire format. For root tags in packets the name is present (string).
bool FMCNbt_ReadTag(FMCReader& R, FNbtTag& Out, bool bRoot);

// Convenience: read optional TAG (bool present + tag), per ByteBufCodecs.TAG.apply(optional)
bool FMCNbt_ReadOptional(FMCReader& R, FNbtTag& Out);