// MCBuffer.h: reads and writes the bytes of a packet: numbers, texts, places, trees of data.
// The wire is big-endian. "VarInt" = seven bits a byte, the lowest first, the top bit says that another byte follows.
#pragma once

#include "CoreMinimal.h"
#include "Misc/ByteSwap.h"
#include "Templates/UniquePtr.h"

FString MCBytes_Text(const uint8* From, int32 Count); // UTF-8, also with the halves of a pair written one by one as Java does

// Three numbers of a block in one: 26 bits x, 26 bits z, 12 bits y, each with its sign.
struct FMCPacked
{
	static constexpr uint64 Block(int64 X, int64 Y, int64 Z) { return (uint64)X << 38 | ((uint64)Z << 38) >> 26 | ((uint64)Y << 52) >> 52; }
	static constexpr int32 BlockX(uint64 P) { return (int32)((int64)P >> 38); }
	static constexpr int32 BlockY(uint64 P) { return (int32)((int64)(P << 52) >> 52); }
	static constexpr int32 BlockZ(uint64 P) { return (int32)((int64)(P << 26) >> 38); }
	static FIntVector ToBlock(uint64 P) { return FIntVector(BlockX(P), BlockY(P), BlockZ(P)); }
};

class FMCWriter
{
public:
	TArray<uint8> Data;

	void WriteByte(int8 V) { Data.Add((uint8)V); }
	void WriteBool(bool V) { Data.Add(V ? 1 : 0); }
	void WriteUShort(uint16 V) { Raw(ByteSwap(V)); }
	void WriteShort(int16 V) { WriteUShort((uint16)V); }
	void WriteUInt(uint32 V) { Raw(ByteSwap(V)); }
	void WriteInt(int32 V) { WriteUInt((uint32)V); }
	void WriteULong(uint64 V) { Raw(ByteSwap(V)); }
	void WriteLong(int64 V) { WriteULong((uint64)V); }
	void WriteFloat(float V) { WriteUInt(BitCast<uint32>(V)); }
	void WriteDouble(double V) { WriteULong(BitCast<uint64>(V)); }
	void WriteVarInt(int32 V) { Sevens((uint32)V); }
	void WriteVarLong(int64 V) { Sevens((uint64)V); }
	void WriteBlock(const FIntVector& B) { WriteULong(FMCPacked::Block(B.X, B.Y, B.Z)); }
	void WriteUUID(const FGuid& G) { for (int32 I = 0; I < 4; ++I) WriteUInt(G[I]); }
	void WriteBytes(const uint8* From, int32 Count) { Data.Append(From, Count); }
	void WriteBytes(const TArray<uint8>& From) { Data.Append(From); }
	void WriteUtf(const FString& S, int32 MaxChars = MAX_int32)
	{
		const FTCHARToUTF8 Text(*S, FMath::Min(S.Len(), MaxChars));
		WriteVarInt(Text.Length()); Data.Append((const uint8*)Text.Get(), Text.Length());
	}

private:
	template<typename T> void Raw(T V) { FMemory::Memcpy(&Data[Data.AddUninitialized(sizeof(T))], &V, sizeof(T)); }
	template<typename T> void Sevens(T V) { for (; V > 127; V >>= 7) Data.Add((uint8)V | 128); Data.Add((uint8)V); }
};

// Never reads past its end: what is missing there is 0.
class FMCReader
{
public:
	FMCReader(const uint8* In, int32 InSize) : Ptr(In), Size(FMath::Max(InSize, 0)), Pos(0) {}
	FMCReader(const TArray<uint8>& In) : FMCReader(In.GetData(), In.Num()) {}

	bool Eof() const { return Pos >= Size; }
	int32 Remaining() const { return Size - Pos; }
	int32 Tell() const { return Pos; }
	const uint8* RawPtr() const { return Ptr; }
	int32 RawSize() const { return Size; }
	const uint8* Here() const { return Ptr + Pos; }
	void Skip(int32 Count) { Pos += FMath::Clamp(Count, 0, Remaining()); }

	FMCReader Part(int32 Count) { const int32 N = FMath::Clamp(Count, 0, Remaining()); const FMCReader R(Here(), N); Pos += N; return R; } // the next bytes as a reader of their own, not copied
	TArray<uint8> ReadBytes(int32 Count) { const FMCReader P = Part(Count); return TArray<uint8>(P.Ptr, P.Size); }

	uint8 ReadUByte() { return Pos < Size ? Ptr[Pos++] : 0; }
	int8 ReadByte() { return (int8)ReadUByte(); }
	bool ReadBool() { return ReadUByte() != 0; }
	uint16 ReadUShort() { return Whole<uint16>(); }
	int16 ReadShort() { return (int16)Whole<uint16>(); }
	uint32 ReadUInt() { return Whole<uint32>(); }
	int32 ReadInt() { return (int32)Whole<uint32>(); }
	uint64 ReadULong() { return Whole<uint64>(); }
	int64 ReadLong() { return (int64)Whole<uint64>(); }
	float ReadFloat() { return BitCast<float>(Whole<uint32>()); }
	double ReadDouble() { return BitCast<double>(Whole<uint64>()); }
	FVector ReadVec() { const double X = ReadDouble(), Y = ReadDouble(); return FVector(X, Y, ReadDouble()); } // one after the other: the order of arguments is up to the compiler
	FIntVector ReadBlock() { return FMCPacked::ToBlock(Whole<uint64>()); }
	int32 ReadVarInt() { return Pos < Size && Ptr[Pos] < 128 ? Ptr[Pos++] : (int32)Sevens<uint32>(); } // most are one byte
	int64 ReadVarLong() { return (int64)Sevens<uint64>(); }
	int32 ReadCount(int32 BytesEach = 1) { return FMath::Clamp(ReadVarInt(), 0, Remaining() / BytesEach); } // of a list: never more than the packet can hold
	FGuid ReadUUID() { FGuid G; for (int32 I = 0; I < 4; ++I) G[I] = ReadUInt(); return G; }
	FString ReadUtf(int32 MaxBytes = 98301) { const int32 N = ReadVarInt(); FMCReader P = Part(N); return MCBytes_Text(P.Ptr, FMath::Min(P.Size, MaxBytes)); }
	void SkipUtf() { Skip(ReadVarInt()); }
	void SkipSound() { if (ReadVarInt() == 0) { SkipUtf(); if (ReadBool()) Skip(4); } } // a number of the registry, or 0 and the sound itself

	void ReadLongs(uint64* Out, int32 Count) // many at once
	{
		const int32 Have = FMath::Min(Count, Remaining() / 8); FMemory::Memcpy(Out, Here(), (SIZE_T)Have * 8); Pos += Have * 8;
		for (int32 I = 0; I < Have; ++I) Out[I] = ByteSwap(Out[I]);
		for (int32 I = Have; I < Count; ++I) Out[I] = 0;
	}

	static void UnpackBlockPos(int64 Packed, int32& X, int32& Y, int32& Z) { X = FMCPacked::BlockX(Packed); Y = FMCPacked::BlockY(Packed); Z = FMCPacked::BlockZ(Packed); }

private:
	template<typename T> T Whole()
	{
		T V = 0; const int32 N = FMath::Min<int32>(sizeof(T), Remaining());
		if (N == sizeof(T)) { FMemory::Memcpy(&V, Here(), sizeof(T)); Pos += N; return ByteSwap(V); }
		for (int32 I = 0; I < N; ++I) V = (T)(V << 8 | Ptr[Pos + I]);
		Pos = Size; return V;
	}
	template<typename T> T Sevens() { T V = 0; for (uint32 Shift = 0; Pos < Size && Shift < sizeof(T) * 8; Shift += 7) { const uint8 B = Ptr[Pos++]; V |= (T)(B & 127) << Shift; if (B < 128) break; } return V; }

	const uint8* Ptr;
	int32 Size, Pos;
};

// ---- trees of data ----

enum class ENbtType : uint8 { End = 0, Byte, Short, Int, Long, Float, Double, ByteArray, String, List, Compound, IntArray, LongArray };

struct FMCNbtKeys : TDefaultMapKeyFuncs<FString, TUniquePtr<struct FNbtTag>, false> // "version" and "Version" are two names
{
	static bool Matches(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
	static uint32 GetKeyHash(const FString& K) { return FCrc::StrCrc32(*K); }
};

struct FNbtTag
{
	double D = 0;
	int64 L = 0;
	int32 I = 0;
	float F = 0;
	int16 S = 0;
	int8 B = 0;
	ENbtType Type = ENbtType::End;
	FString Str;
	TArray<uint8> ByteArray;
	TArray<int32> IntArray;
	TArray<int64> LongArray;
	TArray<TUniquePtr<FNbtTag>> List;
	TMap<FString, TUniquePtr<FNbtTag>, FDefaultSetAllocator, FMCNbtKeys> Compound;

	FNbtTag() = default;
	FNbtTag(FNbtTag&&) = default;
	FNbtTag& operator=(FNbtTag&&) = default;
	FNbtTag(const FNbtTag& O); // with everything below it
	FNbtTag& operator=(const FNbtTag& O) { if (this != &O) *this = FNbtTag(O); return *this; }

	const FNbtTag* Find(const FString& Key) const { const TUniquePtr<FNbtTag>* P = Compound.Find(Key); return P ? P->Get() : nullptr; }
	int32 GetInt(const FString& Key, int32 Def = 0) const { const FNbtTag* T = Find(Key); return T ? T->I : Def; }
};

bool FMCNbt_ReadTag(FMCReader& R, FNbtTag& Out, bool bRoot = true); // the kind, then the value; packets give the outermost no name. A kind of 0 is "nothing"
