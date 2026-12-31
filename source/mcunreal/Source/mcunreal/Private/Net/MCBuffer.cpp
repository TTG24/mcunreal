#include "MCBuffer.h"

FString MCBytes_Text(const uint8* From, int32 Count)
{
	FString Out; if (Count <= 0) return Out;
	TArray<TCHAR>& To = Out.GetCharArray(); To.Reserve(Count + 1); To.SetNumUninitialized(Count + 1); // never more characters than bytes
	TCHAR* W = To.GetData(); const uint8 *P = From, *const End = From + Count;
	while (P < End)
	{
		uint32 C = *P++; if (C < 0x80) { *W++ = (TCHAR)C; continue; }
		const int32 More = C >= 0xF0 ? 3 : C >= 0xE0 ? 2 : 1; C &= 0x3F >> More;
		for (int32 I = 0; I < More; ++I) C = C << 6 | (P < End ? *P++ & 0x3Fu : 0u);
		if (C >= 0x10000) { C -= 0x10000; *W++ = (TCHAR)(0xD800 | C >> 10); C = 0xDC00 | (C & 0x3FF); }
		*W++ = (TCHAR)C;
	}
	*W++ = 0; To.SetNum((int32)(W - To.GetData()), EAllowShrinking::No); return Out;
}

FNbtTag::FNbtTag(const FNbtTag& O) : D(O.D), L(O.L), I(O.I), F(O.F), S(O.S), B(O.B), Type(O.Type), Str(O.Str), ByteArray(O.ByteArray), IntArray(O.IntArray), LongArray(O.LongArray)
{
	const auto Twin = [](const TUniquePtr<FNbtTag>& P) { return P ? MakeUnique<FNbtTag>(*P) : nullptr; };
	List.Reserve(O.List.Num()); for (const TUniquePtr<FNbtTag>& P : O.List) List.Add(Twin(P));
	Compound.Reserve(O.Compound.Num()); for (const auto& Named : O.Compound) Compound.Add(Named.Key, Twin(Named.Value));
}

namespace
{
	constexpr int32 DeepestTag = 512;

	FString ShortText(FMCReader& R) { const FMCReader P = R.Part(R.ReadUShort()); return MCBytes_Text(P.RawPtr(), P.RawSize()); }

	// Lists of different kinds are sent as compounds with one nameless value: { "": value }.
	void Unwrap(TUniquePtr<FNbtTag>& T)
	{
		if (T->Type != ENbtType::Compound || T->Compound.Num() != 1) return;
		TUniquePtr<FNbtTag>* In = T->Compound.Find(FString()); if (!In || !*In) return;
		TUniquePtr<FNbtTag> Out = MoveTemp(*In); T = MoveTemp(Out);
	}

	bool Value(FMCReader& R, FNbtTag& T, ENbtType Kind, int32 Deep)
	{
		if (Deep > DeepestTag || Kind > ENbtType::LongArray) return false;
		T.Type = Kind;
		const auto Room = [&R](int32 Each) { const int32 N = R.ReadInt(); return N >= 0 && N <= R.Remaining() / Each ? N : -1; };
		switch (Kind)
		{
		case ENbtType::End: break;
		case ENbtType::Byte: T.B = R.ReadByte(); break;
		case ENbtType::Short: T.S = R.ReadShort(); break;
		case ENbtType::Int: T.I = R.ReadInt(); break;
		case ENbtType::Long: T.L = R.ReadLong(); break;
		case ENbtType::Float: T.F = R.ReadFloat(); break;
		case ENbtType::Double: T.D = R.ReadDouble(); break;
		case ENbtType::String: T.Str = ShortText(R); break;
		case ENbtType::ByteArray: T.ByteArray = R.ReadBytes(R.ReadInt()); break;
		case ENbtType::IntArray: { const int32 N = Room(4); if (N < 0) return false; T.IntArray.SetNumUninitialized(N); for (int32& V : T.IntArray) V = R.ReadInt(); break; }
		case ENbtType::LongArray: { const int32 N = Room(8); if (N < 0) return false; T.LongArray.SetNumUninitialized(N); R.ReadLongs((uint64*)T.LongArray.GetData(), N); break; }
		case ENbtType::List:
		{
			const ENbtType Of = (ENbtType)R.ReadUByte(); const int32 N = R.ReadInt(); if (N <= 0) break;
			if (Of == ENbtType::End || N > R.Remaining()) return false;
			T.List.Reserve(N);
			for (int32 K = 0; K < N; ++K) { TUniquePtr<FNbtTag>& E = T.List.Add_GetRef(MakeUnique<FNbtTag>()); if (!Value(R, *E, Of, Deep + 1)) return false; Unwrap(E); }
			break;
		}
		case ENbtType::Compound:
			while (true)
			{
				if (R.Eof()) return false; const ENbtType Of = (ENbtType)R.ReadUByte(); if (Of == ENbtType::End) break;
				FString Name = ShortText(R); TUniquePtr<FNbtTag> E = MakeUnique<FNbtTag>(); if (!Value(R, *E, Of, Deep + 1)) return false;
				T.Compound.Add(MoveTemp(Name), MoveTemp(E));
			}
			break;
		}
		return true;
	}
}

bool FMCNbt_ReadTag(FMCReader& R, FNbtTag& Out, bool) { return Value(R, Out, (ENbtType)R.ReadUByte(), 0); }
