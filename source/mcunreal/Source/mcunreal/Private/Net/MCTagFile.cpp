#include "Net/MCTagFile.h"
#include "Misc/FileHelper.h"
#include "zlib.h"

static void Word(FMCWriter& W, const FString& S) // every half of a letter on its own, as these files want it
{
	TArray<uint8> Out; for (const TCHAR T : S) { const uint32 C = (uint16)T; if (C && C < 0x80) Out.Add((uint8)C); else if (C < 0x800) Out.Append({ (uint8)(0xC0 | C >> 6), (uint8)(0x80 | (C & 63)) }); else Out.Append({ (uint8)(0xE0 | C >> 12), (uint8)(0x80 | (C >> 6 & 63)), (uint8)(0x80 | (C & 63)) }); } if (Out.Num() > 65535) Out.Reset(); W.WriteUShort((uint16)Out.Num()); W.WriteBytes(Out);
}
void MCTag_Write(FMCWriter& W, const FNbtTag& T)
{
	auto Kind = [&W](ENbtType K) { W.WriteByte((int8)K); }; switch (T.Type)
	{
	case ENbtType::Byte: W.WriteByte(T.B); break; case ENbtType::Short: W.WriteShort(T.S); break; case ENbtType::Int: W.WriteInt(T.I); break; case ENbtType::Long: W.WriteLong(T.L); break; case ENbtType::Float: W.WriteFloat(T.F); break; case ENbtType::Double: W.WriteDouble(T.D); break; case ENbtType::String: Word(W, T.Str); break;
	case ENbtType::ByteArray: W.WriteInt(T.ByteArray.Num()); W.WriteBytes(T.ByteArray); break; case ENbtType::IntArray: W.WriteInt(T.IntArray.Num()); for (const int32 V : T.IntArray) W.WriteInt(V); break; case ENbtType::LongArray: W.WriteInt(T.LongArray.Num()); for (const int64 V : T.LongArray) W.WriteLong(V); break;
	case ENbtType::List: // all of one kind; if they are not, each one that is no compound goes into one, without a name
	{
		ENbtType All = ENbtType::End; for (const TUniquePtr<FNbtTag>& In : T.List) if (In) All = All == ENbtType::End || All == In->Type ? In->Type : ENbtType::Compound; Kind(All); W.WriteInt(T.List.Num()); for (const TUniquePtr<FNbtTag>& In : T.List) if (In) { const bool bWrap = All == ENbtType::Compound && (In->Type != All || (In->Compound.Num() == 1 && In->Compound.Contains(FString()))); if (bWrap) { Kind(In->Type); Word(W, FString()); } MCTag_Write(W, *In); if (bWrap) Kind(ENbtType::End); } break;
	}
	case ENbtType::Compound: for (const auto& In : T.Compound) if (In.Value) { Kind(In.Value->Type); Word(W, In.Key); MCTag_Write(W, *In.Value); } Kind(ENbtType::End); break; default: break;
	}
}

bool MCTag_Unzip(const TArray<uint8>& Zipped, TArray<uint8>& Plain)
{
	constexpr int32 Step = 256 * 1024, Most = 64 * 1024 * 1024; z_stream Z = {}; if (inflateInit2(&Z, 16 + MAX_WBITS) != Z_OK) return false; Z.next_in = const_cast<Bytef*>(Zipped.GetData()); Z.avail_in = Zipped.Num(); int Went = Z_OK; Plain.Reset();
	while (Went == Z_OK && Plain.Num() < Most) { const int32 Had = Plain.Num(); Plain.AddUninitialized(Step); Z.next_out = Plain.GetData() + Had; Z.avail_out = Step; Went = inflate(&Z, Z_NO_FLUSH); Plain.SetNum(Plain.Num() - (int32)Z.avail_out, EAllowShrinking::No); if ((int32)Z.avail_out == Step) break; } inflateEnd(&Z); return Went >= Z_OK && Plain.Num() > 0;
}
bool MCTag_Load(const TArray<uint8>& Zipped, FNbtTag& Root, bool* bSameAgain)
{
	TArray<uint8> Raw; if (!MCTag_Unzip(Zipped, Raw)) return false; if (Raw.Num() > 3 && Raw[0] == (uint8)ENbtType::Compound) { const int32 Name = 2 + (Raw[1] << 8 | Raw[2]); if (1 + Name >= Raw.Num()) return false; Raw.RemoveAt(1, Name); } // the outermost one has a name, always an empty one
	FMCReader R(Raw); if (!FMCNbt_ReadTag(R, Root, true) || Root.Type != ENbtType::Compound) return false; if (bSameAgain) { FMCWriter W; W.WriteByte((int8)ENbtType::Compound); MCTag_Write(W, Root); *bSameAgain = W.Data == Raw; } return true;
}
bool MCTag_Load(const FString& File, FNbtTag& Root) { TArray<uint8> Zipped; return FFileHelper::LoadFileToArray(Zipped, *File, FILEREAD_Silent) && MCTag_Load(Zipped, Root); }
bool MCTag_Save(const FString& File, const FNbtTag& Root)
{
	FMCWriter W; W.WriteByte((int8)ENbtType::Compound); W.WriteUShort(0); MCTag_Write(W, Root); z_stream Z = {}; if (deflateInit2(&Z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
	TArray<uint8> Out; Out.SetNumUninitialized((int32)deflateBound(&Z, W.Data.Num()) + 32); Z.next_in = W.Data.GetData(); Z.avail_in = W.Data.Num(); Z.next_out = Out.GetData(); Z.avail_out = Out.Num(); const bool bAll = deflate(&Z, Z_FINISH) == Z_STREAM_END; Out.SetNum((int32)Z.total_out); deflateEnd(&Z); return bAll && FFileHelper::SaveArrayToFile(Out, *File);
}
