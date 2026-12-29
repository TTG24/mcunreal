#include "Net/MCZipFile.h"
#include "zlib.h"

FMCZipIn::FMCZipIn(const TArray<uint8>& File) : In(File)
{
	enum : uint32 { Ending = 0x06054B50, Listed = 0x02014B50, Local = 0x04034B50 }; int64 End = In.Num() - 22; const int64 Lowest = FMath::Max<int64>(0, End - 65535); while (End >= Lowest && Num(End, 4) != Ending) --End; bZip = End >= Lowest; if (!bZip) return; // the list of the parts stands at the end, only a comment may follow
	int64 At = Num(End + 16, 4); for (int32 Left = Num(End + 10, 2); Left-- && Num(At, 4) == Listed;)
	{
		const int32 Name = Num(At + 28, 2); FPart P; P.Way = Num(At + 10, 2); P.Packed = (int32)Num(At + 20, 4); P.Size = (int32)Num(At + 24, 4); const int64 Head = Num(At + 42, 4); if (At + 46 + Name > In.Num()) return; P.Name = FString(FUTF8ToTCHAR((const ANSICHAR*)In.GetData() + At + 46, Name)); At += 46 + Name + Num(At + 30, 2) + Num(At + 32, 2); P.At = Head + 30 + Num(Head + 26, 2) + Num(Head + 28, 2);
		if (P.Packed >= 0 && P.Size >= 0 && Num(Head, 4) == Local && P.At + P.Packed <= In.Num() && !P.Name.EndsWith(TEXT("/"))) Parts.Add(MoveTemp(P));
	}
}
bool FMCZipIn::Take(const FPart& P, TArray<uint8>& Out) const
{
	if (P.Size > 64 << 20 || P.Packed > 64 << 20) return false; const uint8* From = In.GetData() + P.At; if (P.Way == 0) { Out = TArray<uint8>(From, P.Packed); return true; } if (P.Way != 8) return false;
	Out.SetNumUninitialized(P.Size + 1); z_stream Z{}; Z.next_in = const_cast<Bytef*>(From); Z.avail_in = P.Packed; Z.next_out = Out.GetData(); Z.avail_out = Out.Num(); if (inflateInit2(&Z, -MAX_WBITS) != Z_OK) return false; const bool bAll = inflate(&Z, Z_FINISH) == Z_STREAM_END; Out.SetNum((int32)Z.total_out); inflateEnd(&Z); return bAll;
}
