// MCRealmsUpload.cpp: RealmsSelectFileToUploadScreen.java, RealmsUploadScreen.java and RealmsDownloadLatestWorldScreen.java with what they run: client/FileUpload.java,
// client/FileDownload.java, client/UploadStatus.java and client/worldupload/*.java. The worlds are the folders of Saved/BundledServer; an archive is a .tar.gz with
// the folder "world" in it. Everything named FRlmU_ below the screens runs on worker threads and tells the screen through MCRealms_Post.
#include "Gui/MCRealmsScreens.h"
#include "Net/MCProtocol.h"
#include "Gui/MCRealms.h"
#include "Gui/MCWorldRepair.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltip.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "MCUnreal.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "zlib.h"

static constexpr int64 GRlmUMax = 5368709120LL; // SIZE_LIMIT
static FString RlmU_Root() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BundledServer")); }
static FString RlmU_Temp(const TCHAR* Prefix) { return FPaths::Combine(FPlatformProcess::UserTempDir(), FString(Prefix) + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tar.gz")); }

// ---- Unit.java ----
static FString RlmU_Human(int64 B) { if (B < 1024) return FString::Printf(TEXT("%lld B"), B); const int32 E = (int32)(FMath::Loge((double)B) / FMath::Loge(1024.0)); return FString::Printf(TEXT("%.1f %cB"), (double)B / FMath::Pow(1024.0, (double)E), TEXT("KMGTPE")[E - 1]); }
static FString RlmU_Percent(double P) { return FString::Printf(TEXT("%.1f"), P * 100.0); }
static const TCHAR* const GRlmUDots[] = { TEXT(""), TEXT("."), TEXT(". ."), TEXT(". . .") };
static void RlmU_Bar(FRlmG& G, int32 W, double Part, const FMCRichText& Text) { const int32 L = (W - 200) / 2, R = L + (int32)FMath::FloorToDouble(200.0 * Part + 0.5); G.L.Fill(L - 1, 79, R + 1, 96, -1); G.L.Fill(L, 80, R, 95, -8355712); G.L.Centered(Text, W / 2, 84, -1); } // extractProgressBar

// ---- UploadStatus.java ----
struct FRlmU_Status
{
	std::atomic<int64> Written{ 0 }, Transferred{ 0 }, Total{ 0 }; FCriticalSection Lock; double SnapMs = MCRealms_NowMs(); int64 SnapBytes = 0, PerSecond = 0;
	void Restart() { FScopeLock S(&Lock); Written = 0; Transferred = 0; SnapMs = MCRealms_NowMs(); SnapBytes = 0; PerSecond = 0; } void OnWrite(int64 N) { Written = N; OnProgress(N); } void OnProgress(int64 N) { FScopeLock S(&Lock); if (N > Transferred) Transferred = N; }
	bool Started() const { return Transferred > 0; } bool Completed() const { return Written >= Total; } double Part() const { const int64 T = Total; return T > 0 ? FMath::Min((double)Transferred.load() / T, 1.0) : 1.0; }
	void Refresh() { FScopeLock S(&Lock); const double Now = MCRealms_NowMs(), D = Now - SnapMs; if (D < 1000) return; const int64 N = Transferred; PerSecond = 1000 * (N - SnapBytes) / (int64)D; SnapBytes = N; SnapMs = Now; } int64 Speed() { FScopeLock S(&Lock); return PerSecond; }
};

// ---- UploadCancellation.java, and the sleep of UploadRetry.java ----
struct FRlmU_Stop
{
	std::atomic<bool> bStop{ false }; const FRlmU_Stop* Parent = nullptr; FCriticalSection Lock; TArray<TSharedPtr<FMCRealmsCancel, ESPMode::ThreadSafe>> Active;
	bool Is() const { return bStop || (Parent && Parent->Is()) || IsEngineExitRequested(); } void Cancel() { bStop = true; FScopeLock S(&Lock); for (const auto& A : Active) A->Cancel(); }
	TSharedRef<FMCRealmsCancel, ESPMode::ThreadSafe> Begin() { const TSharedRef<FMCRealmsCancel, ESPMode::ThreadSafe> C = MakeShared<FMCRealmsCancel, ESPMode::ThreadSafe>(); { FScopeLock S(&Lock); Active.Add(C); } if (Is()) C->Cancel(); return C; } void End(const TSharedRef<FMCRealmsCancel, ESPMode::ThreadSafe>& C) { FScopeLock S(&Lock); Active.Remove(C); }
	FMCRealmsHttpAnswer Send(FMCRealmsHttp& Q) { const auto C = Begin(); Q.Cancel = C; const FMCRealmsHttpAnswer A = Q.Send(); End(C); return A; }
	bool Sleep(double Ms) const { const double End = MCRealms_NowMs() + Ms; for (;;) { if (Is()) return false; const double Left = End - MCRealms_NowMs(); if (Left <= 0) return true; FPlatformProcess::Sleep((float)(FMath::Min(Left, 100.0) / 1000)); } }
};
struct FRlmU_Fail // the RealmsUploadException classes; the texts are made on the game thread
{
	enum class EKind : uint8 { None, Cancelled, Message, Service, TooBig, NotClosed, Key }; EKind Kind = EKind::None; int64 Limit = 0; static FRlmU_Fail Big(int64 L) { FRlmU_Fail E; E.Kind = EKind::TooBig; E.Limit = L; return E; } // RealmsUploadTooLargeException.java
	 FString Text; FMCRealmsFail F; explicit operator bool() const { return Kind != EKind::None; }
	static FRlmU_Fail Of(EKind K, const FString& T = FString()) { FRlmU_Fail E; E.Kind = K; E.Text = T; return E; } static FRlmU_Fail V2(const TCHAR* Error) { return Of(EKind::Key, FString(TEXT("mco.upload.error.")) + Error); } static FRlmU_Fail Of(const FMCRealmsFail& InF) { FRlmU_Fail E = Of(EKind::Service); E.F = InF; return E; }
	FMCRichText Status() const { switch (Kind) { case EKind::Cancelled: return Rlm_T(TEXT("mco.upload.cancelled")); case EKind::NotClosed: return Rlm_T(TEXT("mco.upload.close.failure")); case EKind::Message: return Rlm_T(TEXT("mco.upload.failed"), { Text }); case EKind::Service: return Rlm_T(TEXT("mco.upload.failed"), { F.Error.ErrorMessage() }); case EKind::Key: return Rlm_T(TEXT("mco.upload.failed"), { MCRealms_Text(*Text) }); default: return {}; } }
	TArray<FMCRichText> Lines() const { if (Kind != EKind::TooBig) return {}; return { Rlm_T(TEXT("mco.upload.failed.too_big.title")), Rlm_T(TEXT("mco.upload.failed.too_big.description"), { RlmU_Human(Limit) }) }; }
};
using ERlmU = FRlmU_Fail::EKind;

// ---- RealmsUploadWorldPacker.java: TarArchiveOutputStream in a GZIPOutputStream ----
struct FRlmU_Packer
{
	const FRlmU_Stop& Stop; TUniquePtr<IFileHandle> Out; z_stream Z; bool bInit = false; int64 TarBytes = 0, Limit = MAX_int64; FRlmU_Fail Error; TArray<uint8> Buf; explicit FRlmU_Packer(const FRlmU_Stop& S) : Stop(S) { FMemory::Memzero(&Z, sizeof(Z)); Buf.SetNumUninitialized(65536); } ~FRlmU_Packer() { if (bInit) deflateEnd(&Z); }
	bool Fail(const FRlmU_Fail& E) { if (!Error) Error = E; return false; } bool Io(const FString& T) { return Fail(FRlmU_Fail::Of(ERlmU::Message, T)); }
	bool Put(const uint8* D, uint32 N, int Flush = Z_NO_FLUSH) { Z.next_in = const_cast<Bytef*>(D); Z.avail_in = N; int R = Z_OK; do { Z.next_out = Buf.GetData(); Z.avail_out = Buf.Num(); R = deflate(&Z, Flush); if (R == Z_STREAM_ERROR) return Io(TEXT("deflate")); const int32 Got = Buf.Num() - (int32)Z.avail_out; if (Got > 0 && !Out->Write(Buf.GetData(), Got)) return Io(TEXT("There is not enough space on the disk")); } while (Z.avail_out == 0 || (Flush == Z_FINISH && R != Z_STREAM_END)); TarBytes += N; return true; }
	bool Pad(int64 Size) { static const uint8 Zero[512] = {}; const uint32 N = (uint32)((512 - Size % 512) % 512); return !N || Put(Zero, N); }
	bool Header(const TArray<uint8>& Name, int64 Size, int64 Time, ANSICHAR Type) // a ustar header; a name over 100 bytes goes ahead in a PAX one (LONGFILE_POSIX)
	{
		if (Name.Num() > 100) { TArray<uint8> Rec; int32 Len = Name.Num() + 7; for (;;) { const int32 T = Name.Num() + 7 + FString::FromInt(Len).Len(); if (T == Len) break; Len = T; } const FTCHARToUTF8 Head(*FString::Printf(TEXT("%d path="), Len)); Rec.Append((const uint8*)Head.Get(), Head.Length()); Rec.Append(Name); Rec.Add('\n'); TArray<uint8> Short; const FTCHARToUTF8 P(TEXT("./PaxHeaders.X/long")); Short.Append((const uint8*)P.Get(), P.Length()); if (!Header(Short, Rec.Num(), Time, 'x') || !Put(Rec.GetData(), Rec.Num()) || !Pad(Rec.Num())) return false; }
		uint8 H[512] = {}; const auto Oct = [&H](int32 At, int32 Digits, uint64 V) { for (int32 i = Digits - 1; i >= 0; --i) { H[At + i] = (uint8)('0' + (V & 7)); V >>= 3; } }; FMemory::Memcpy(H, Name.GetData(), FMath::Min(Name.Num(), 100)); Oct(100, 7, Type == '5' ? 040755 : 0100644); Oct(108, 7, 0); Oct(116, 7, 0); Oct(124, 11, (uint64)Size); Oct(136, 11, (uint64)FMath::Max<int64>(Time, 0)); H[156] = (uint8)Type;
		FMemory::Memcpy(H + 257, "ustar", 6); H[263] = '0'; H[264] = '0'; FMemory::Memset(H + 148, ' ', 8); uint32 Sum = 0; for (const uint8 B : H) Sum += B; Oct(148, 6, Sum); H[154] = 0; H[155] = ' '; return Put(H, 512);
	}
	bool AddPath(const FString& Path, const FString& Name, bool bRoot) // addFileToTarGz :60
	{
		if (Stop.Is()) return Fail(FRlmU_Fail::Of(ERlmU::Cancelled)); if (TarBytes > Limit) return Fail(FRlmU_Fail::Big(Limit)); IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); const FFileStatData St = PF.GetStatData(*Path); if (!St.bIsValid) return Io(Path); const int64 Time = (St.ModificationTime - FDateTime::FromUnixTimestamp(0)).GetTicks() / ETimespan::TicksPerSecond;
		const FTCHARToUTF8 U(*(St.bIsDirectory ? Name + TEXT("/") : Name)); TArray<uint8> N; N.Append((const uint8*)U.Get(), U.Length()); if (!Header(N, St.bIsDirectory ? 0 : St.FileSize, Time, St.bIsDirectory ? '5' : '0')) return false;
		if (!St.bIsDirectory)
		{
			const TUniquePtr<IFileHandle> In(PF.OpenRead(*Path, true)); if (!In) return Io(Path + TEXT(" (The process cannot access the file because it is being used by another process)")); TArray<uint8> Piece; Piece.SetNumUninitialized(65536);
			for (int64 Left = St.FileSize; Left > 0;) { if (Stop.Is()) return Fail(FRlmU_Fail::Of(ERlmU::Cancelled)); const int32 K = (int32)FMath::Min<int64>(Left, Piece.Num()); if (!In->Read(Piece.GetData(), K)) return Io(Path); if (!Put(Piece.GetData(), K)) return false; Left -= K; } return Pad(St.FileSize);
		}
		TArray<FString> Kids; PF.IterateDirectory(*Path, [&Kids](const TCHAR* K, bool) { Kids.Add(K); return true; }); for (const FString& K : Kids) { const FString File = FPaths::GetCleanFilename(K); if (bRoot && File.StartsWith(TEXT("mcunreal_"))) continue; if (!AddPath(K, Name + TEXT("/") + File, false)) return false; } return true; // mcunreal_*: notes of this game beside the world, not a part of it
	}
	static FRlmU_Fail Pack(const FString& Folder, const FString& File, const FRlmU_Stop& Stop, int64 Limit) // tarGzipArchive :31; the limit is a parameter since 26.4.1
	{
		FRlmU_Packer P(Stop); P.Limit = Limit; P.Out.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*File)); if (!P.Out) return FRlmU_Fail::Of(ERlmU::Message, File); if (deflateInit2(&P.Z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return FRlmU_Fail::Of(ERlmU::Message, TEXT("deflate")); P.bInit = true;
		static const uint8 End[1024] = {}; if (P.AddPath(Folder, TEXT("world"), true) && Stop.Is()) P.Fail(FRlmU_Fail::Of(ERlmU::Cancelled)); if (!P.Error) P.Put(End, 1024, Z_FINISH); const int64 Size = P.Out->Tell(); P.Out.Reset(); if (!P.Error && Size > Limit) P.Fail(FRlmU_Fail::Big(Limit)); return P.Error;
	}
};

// ---- UploadRetry.java ----
static bool RlmU_Ok(int32 C) { return C >= 200 && C < 300; } static bool RlmU_Transient(int32 C) { return C == 408 || C == 429 || (C >= 500 && C < 600); }
static double RlmU_Delay(const FString& Header, int32 Attempt)
{
	const FString V = Header.TrimStartAndEnd(); bool bDigits = V.Len() > 0 && V.Len() < 19; for (const TCHAR C : V) bDigits &= C >= '0' && C <= '9'; if (bDigits) return (double)FCString::Atoi64(*V) * 1000; FDateTime T; if (!V.IsEmpty() && FDateTime::ParseHttpDate(V, T)) return FMath::Max((T - FDateTime::UtcNow()).GetTotalMilliseconds(), 0.0);
	return FMath::RoundToDouble((double)FMath::Min<int64>(1000LL << FMath::Min(Attempt, 5), 30000) * (0.5 + FMath::FRand()));
}
static bool RlmU_BadAddress(const FMCRealmsHttpAnswer& A) { return A.Code == 0 && (A.Error == TEXT("Malformed URL") || A.Error == TEXT("Insecure address")); } // the IllegalArgumentException of HttpRequest

// ---- UploadSession.java ----
struct FRlmU_Session
{
	FMCRealmsUploadSession S; FDateTime Expires;
	static bool GoodUrl(const FString& U, bool bLocal) { if (U.Contains(TEXT("#"))) return false; if (MCRealmsHttp_IsLocal(U)) return bLocal; if (!U.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)) return false; FString Host = U.Mid(8); int32 At; if (Host.FindChar('/', At)) Host = Host.Left(At); if (Host.FindChar('?', At)) Host = Host.Left(At); return !Host.IsEmpty() && !Host.Contains(TEXT("@")); } // requiredUri :94
	static bool Whole(double V) { return V >= 0 && V == FMath::FloorToDouble(V) && V < 9.0e18; }
	static bool Action(FString& U, const FString& Status, const TCHAR* Name, bool bLocal) { if (!U.IsEmpty()) return GoodUrl(U, bLocal); FString Path = Status, Query; int32 At; if (Status.FindChar('?', At)) { Path = Status.Left(At); Query = Status.Mid(At); } U = Path + (Path.EndsWith(TEXT("/")) ? TEXT("") : TEXT("/")) + Name + Query; return true; } // optionalActionUri :109
	bool Parse(const FString& Json, bool bLocal) // parseCompleteSession :61
	{
		S = FMCRealmsUploadSession::Parse(Json); if (!S.bValid || S.Token.TrimStartAndEnd().IsEmpty() || !GoodUrl(S.UploadUrl, bLocal) || !GoodUrl(S.StatusUrl, bLocal) || !Action(S.CompleteUrl, S.StatusUrl, TEXT("complete"), bLocal) || !Action(S.CancelUrl, S.StatusUrl, TEXT("cancel"), bLocal) || !Action(S.RenewUrl, S.StatusUrl, TEXT("renew"), bLocal) || !FDateTime::ParseIso8601(*S.ExpiresAt, Expires)) return false;
		if (S.BlockUpload < 0 || !Whole(S.MaxSinglePut) || !Whole(S.MaxSize) || !S.bFormats) return false; if (S.BlockUpload == 1 && (!Whole(S.BlockSize) || S.BlockSize < 1 || !Whole(S.MaxBlocks) || S.MaxBlocks < 1)) return false; if (S.MaxParallel == -1) S.MaxParallel = 1; return Whole(S.MaxParallel) && S.MaxParallel >= 1;
	}
	bool Renew(const FString& Json, bool bLocal) { const FMCRealmsUploadSession N = FMCRealmsUploadSession::Parse(Json); FDateTime E; if (!N.bValid || !GoodUrl(N.UploadUrl, bLocal) || !FDateTime::ParseIso8601(*N.ExpiresAt, E)) return false; S.UploadUrl = N.UploadUrl; Expires = E; return true; }
};

// ---- RealmsWorldUpload.java with ContentV2WorldUploader, UploadSessionClient, AzureBlobUploader and FileUpload ----
struct FRlmU_Upload : TSharedFromThis<FRlmU_Upload, ESPMode::ThreadSafe>
{
	FMCRealmsClientRef Client = FMCRealmsClient::Get(); FString Folder; FMCRealmsSlot Slot; int64 Realm = 0; TSharedRef<FRlmU_Status, ESPMode::ThreadSafe> Status = MakeShared<FRlmU_Status, ESPMode::ThreadSafe>(); TFunction<void(int32)> Stage; TFunction<void(const FRlmU_Fail&)> Done; // Stage, on the game thread: 0 uploading, 1 committing, 2 processing
	FRlmU_Stop Stop; std::atomic<int32> State{ 0 }; std::atomic<bool> bV2{ false }, bCancelSent{ false }; FCriticalSection SessionLock; FRlmU_Session Session; bool bSession = false, bAllowV2 = true; // bAllowV2 = allowContentV2Upload (26.4.1): false for a world made for the realm (RealmsCreateWorldFlow). State: 0 running, 1 succeeded, 2 failed, 3 cancelled

	void Start() { Async(EAsyncExecution::Thread, [Me = AsShared()] { const FRlmU_Fail E = Me->Run(); MCRealms_Post([Me, E] { if (Me->Done) Me->Done(E); Me->Done = nullptr; Me->Stage = nullptr; }); }); } // packAndUpload :45
	void Cancel() { if (!bV2) { Stop.Cancel(); return; } int32 Running = 0; if (State.compare_exchange_strong(Running, 3)) { Stop.Cancel(); Async(EAsyncExecution::Thread, [Me = AsShared()] { Me->CancelServer(); }); } } // :87, ContentV2WorldUploader.cancel :77
private:
	void Tell(int32 S) { MCRealms_Post([Me = AsShared(), S] { if (Me->Stage) Me->Stage(S); }); }
	FRlmU_Fail Stopped() const { return FRlmU_Fail::Of(ERlmU::Cancelled); }
	FRlmU_Fail Run()
	{
		if (Stop.Is()) return Stopped(); const bool bUseV2 = bAllowV2 && Client->HasFlag(TEXT("v2upload")); const FString File = RlmU_Temp(TEXT("realms-upload-file")); FRlmU_Fail E = FRlmU_Packer::Pack(Folder, File, Stop, bUseV2 ? MAX_int64 : GRlmUMax); // LEGACY_SIZE_LIMIT: the new way asks its session for the limit
		 if (!E && Stop.Is()) E = Stopped(); if (!E) E = bUseV2 ? RunV2(File) : RunLegacy(File);
		if (!E) { FMCRealmsFail F; Client->UpdateSlot(Realm, Slot.SlotId, Slot.Options, Slot.Settings, F); if (F) E = FRlmU_Fail::Of(F); } if (IFileManager::Get().FileExists(*File) && !IFileManager::Get().Delete(*File, false, true, true)) UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Could not delete upload archive %s"), *File); return E;
	}

	// FileUpload.java
	FRlmU_Fail RunLegacy(const FString& File)
	{
		FMCRealmsUploadInfo U; for (int32 i = 0; i < 20 && !U.bValid; ++i) // requestUploadInfoWithRetries :134
		{
			if (Stop.Is()) return Stopped(); FMCRealmsFail F; U = Client->RequestUploadInfo(Realm, F); if (F.bRetry) { if (!Stop.Sleep(F.DelaySeconds * 1000.0)) return Stopped(); continue; } if (F) return FRlmU_Fail::Of(F); if (Stop.Is()) return Stopped(); if (U.bValid && !U.bWorldClosed) return FRlmU_Fail::Of(ERlmU::NotClosed);
		}
		if (!U.bValid) return FRlmU_Fail::Of(ERlmU::NotClosed); Tell(0); const int64 Size = IFileManager::Get().FileSize(*File); Status->Total = Size; const int32 Path = U.Endpoint.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, U.Endpoint.Find(TEXT("://")) + 3);
		for (int32 Attempt = 0;; ++Attempt)
		{
			const TSharedPtr<IFileHandle> In(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File)); if (!In) return FRlmU_Fail::Of(ERlmU::Message, File); FMCRealmsHttp Q; Q.Verb = TEXT("POST"); Q.Url = (Path == INDEX_NONE ? U.Endpoint : U.Endpoint.Left(Path)) + FString::Printf(TEXT("/upload/%lld/%d"), Realm, Slot.SlotId); Q.ConnectMs = 15000; Q.ReadMs = 600000; Q.bFollow = false;
			Q.Headers.Emplace(TEXT("Cookie"), TEXT("sid=") + Client->Session() + TEXT(";token=") + U.Token + TEXT(";user=") + Client->User() + TEXT(";version=") MC_VERSION_NAME TEXT(";worldVersion=") + Slot.Options.Version); Q.Headers.Emplace(TEXT("Content-Type"), TEXT("application/octet-stream")); Q.Source = [In](uint8* D, int32 N) { return In->Read(D, N) ? N : -1; }; Q.SourceLength = Size; Q.OnSent = [this](int64 N) { Status->OnWrite(N); };
			const FMCRealmsHttpAnswer A = Stop.Send(Q); if (Stop.Is()) return Stopped(); if (!A.Code) return FRlmU_Fail::Of(ERlmU::Message, A.Error); const FString After = A.Header(TEXT("Retry-After")).TrimStartAndEnd(); const int64 Wait = After.IsNumeric() ? FCString::Atoi64(*After) : 0;
			if (Wait > 0 && Attempt + 1 < 5) { Status->Restart(); if (!Stop.Sleep(Wait * 1000.0)) return Stopped(); continue; } if (RlmU_Ok(A.Code)) { FMCRealmsClient::ForgetUploadToken(Realm); return {}; }
			FString Why; TSharedPtr<FJsonObject> O; if (A.Code == 400 && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(A.Text()), O) && O && O->TryGetStringField(TEXT("errorMsg"), Why)) return FRlmU_Fail::Of(ERlmU::Message, Why); return FRlmU_Fail::Of(ERlmU::Message, FString::FromInt(A.Code)); // UploadResult.getSimplifiedErrorMessage
		}
	}

	// ContentV2WorldUploader.java :28-75
	FRlmU_Fail RunV2(const FString& File)
	{
		bV2 = true; FRlmU_Fail E = V2(File); int32 Running = 0; State.compare_exchange_strong(Running, !E ? 1 : E.Kind == ERlmU::Cancelled || Stop.Is() ? 3 : 2); if (State == 3) E = Stopped(); if (State != 1) CancelServer(); bV2 = false; return E;
	}
	FRlmU_Fail V2(const FString& File)
	{
		if (Stop.Is()) return Stopped(); FRlmU_Fail E = Create(); if (E) return E; if (Stop.Is()) return Stopped(); const FMCRealmsUploadSession S = Session.S; const int64 Size = IFileManager::Get().FileSize(*File); // UploadPlan.create :10
		if (Size <= 0) return FRlmU_Fail::V2(TEXT("invalid_archive")); if (!S.Formats.Contains(TEXT(".tar.gz"))) return FRlmU_Fail::V2(TEXT("unsupported_archive_format")); if ((double)Size > S.MaxSize) return FRlmU_Fail::Big((int64)S.MaxSize); int64 Block = 0;
		if ((double)Size > S.MaxSinglePut) { if (S.BlockUpload != 1) return FRlmU_Fail::V2(TEXT("block_upload_unsupported")); Block = (int64)S.BlockSize; if (1 + (Size - 1) / Block > (int64)S.MaxBlocks) return FRlmU_Fail::V2(TEXT("file_too_large")); }
		Tell(0); Status->Total = Size; Status->Restart(); E = Block ? Blocks(File, Size, Block, (int64)S.MaxParallel) : Put(Stop, File, 0, Size, Size, FString(), TEXT("single_upload_failed"), [this](int64 N) { Status->OnProgress(N); }); if (E) return E; if (!Block) { Status->OnWrite(Size); Tell(1); } if (Stop.Is()) return Stopped();
		if (FRlmU_Fail R = Renew()) return R; int32 Now = -1; E = Complete(Now); if (E) return E; if (Now != 2) { if (Stop.Is()) return Stopped(); Tell(2); E = Poll(); if (E) return E; } return Stop.Is() ? Stopped() : FRlmU_Fail();
	}

	// UploadSessionClient.java
	FRlmU_Fail Create() // createSession :46
	{
		for (int32 i = 0; i < 5; ++i)
		{
			if (Stop.Is()) return Stopped(); FMCRealmsFail F; const auto C = Stop.Begin(); const FString J = Client->CreateUploadSession(Realm, Slot.SlotId, TEXT("tar.gz"), C, F); Stop.End(C); if (Stop.Is()) return Stopped();
			if (!F) { FRlmU_Session N; if (!N.Parse(J, Client->IsLocal())) return FRlmU_Fail::V2(TEXT("invalid_session_response")); FScopeLock L(&SessionLock); Session = N; bSession = true; return {}; }
			const bool bAgain = F.bRetry || RlmU_Transient(F.Error.Kind == FMCRealmsError::EKind::Json ? F.Error.HttpCode : F.Error.ErrorCode()); if (!bAgain || i == 4) break; if (!Stop.Sleep(!F.RetryAfter.IsEmpty() ? RlmU_Delay(F.RetryAfter, i) : F.bRetry ? F.DelaySeconds * 1000.0 : RlmU_Delay(FString(), i))) return Stopped();
		}
		return FRlmU_Fail::V2(TEXT("session_create_failed"));
	}
	static FMCRealmsHttp Action(const FString& Url, const FString& Token, const TCHAR* Verb, int32 Ms) { FMCRealmsHttp Q; Q.Verb = Verb; Q.Url = Url; Q.bFollow = false; Q.ConnectMs = 15000; Q.ReadMs = Ms; Q.bBody = FCString::Strcmp(Verb, TEXT("POST")) == 0; Q.Headers.Emplace(TEXT("Authorization"), TEXT("Bearer ") + Token); Q.Headers.Emplace(TEXT("X-Realms-Platform"), TEXT("Java")); Q.Headers.Emplace(TEXT("Content-Type"), TEXT("application/json")); return Q; } // actionRequest :224
	FRlmU_Fail Send(const FString& Url, const FString& Token, const TCHAR* Verb, const TCHAR* Error, FString& Out) // sendWithRetries :166
	{
		const double End = MCRealms_NowMs() + 900000; for (int32 i = 0; i < 5; ++i)
		{
			if (Stop.Is()) return Stopped(); const double Left = End - MCRealms_NowMs(); if (Left <= 0) break; FMCRealmsHttp Q = Action(Url, Token, Verb, (int32)Left); const FMCRealmsHttpAnswer A = Stop.Send(Q); if (Stop.Is()) return Stopped(); if (RlmU_Ok(A.Code)) { Out = A.Text(); return {}; }
			if (RlmU_BadAddress(A) || (A.Code && !RlmU_Transient(A.Code)) || i == 4) break; if (!Stop.Sleep(FMath::Min(RlmU_Delay(A.Header(TEXT("Retry-After")), i), FMath::Max(End - MCRealms_NowMs(), 0.0)))) return Stopped();
		}
		return FRlmU_Fail::V2(Error);
	}
	FRlmU_Fail Renew(FString* Url = nullptr) // renewSessionIfRequired, renewIfRequired :80
	{
		FScopeLock L(&SessionLock); if (Stop.Is()) return Stopped(); if (FDateTime::UtcNow() >= Session.Expires - FTimespan::FromMinutes(15)) { FString J; if (FRlmU_Fail E = Send(Session.S.RenewUrl, Session.S.Token, TEXT("POST"), TEXT("renew_failed"), J)) return E; if (!Session.Renew(J, Client->IsLocal())) return FRlmU_Fail::V2(TEXT("renew_failed")); } if (Url) *Url = Session.S.UploadUrl; return {};
	}
	FRlmU_Fail Ask(int32& Now) // requestStatus :162; 0 queued, 1 processing, 2 completed, 3 failed
	{
		FString J; if (FRlmU_Fail E = Send(Session.S.StatusUrl, Session.S.Token, TEXT("GET"), TEXT("processing_failed"), J)) return E; TSharedPtr<FJsonObject> O; const TSharedPtr<FJsonObject>* R = nullptr; FString S; if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(J), O) && O && O->TryGetObjectField(TEXT("result"), R)) (*R)->TryGetStringField(TEXT("status"), S);
		static const TCHAR* const Names[] = { TEXT("Queued"), TEXT("Processing"), TEXT("Completed"), TEXT("Failed") }; for (int32 i = 0; i < 4; ++i) if (S.Equals(Names[i], ESearchCase::CaseSensitive)) { Now = i; return {}; } return FRlmU_Fail::V2(TEXT("unexpected_processing_status"));
	}
	FRlmU_Fail Complete(int32& Now) // :95
	{
		if (Stop.Is()) return Stopped(); FMCRealmsHttp Q = Action(Session.S.CompleteUrl, Session.S.Token, TEXT("POST"), 900000); const FMCRealmsHttpAnswer A = Stop.Send(Q); if (Stop.Is()) return Stopped(); if (RlmU_Ok(A.Code)) { Now = 0; return {}; } if (RlmU_BadAddress(A) || (A.Code && !RlmU_Transient(A.Code))) return FRlmU_Fail::V2(TEXT("complete_failed")); if (FRlmU_Fail E = Ask(Now)) return E; return Now == 3 ? FRlmU_Fail::V2(TEXT("processing_failed")) : FRlmU_Fail();
	}
	FRlmU_Fail Poll() // pollUntilCompleted :121
	{
		const double End = MCRealms_NowMs() + 900000; while (MCRealms_NowMs() < End) { int32 Now = 0; if (FRlmU_Fail E = Ask(Now)) return E; if (Stop.Is()) return Stopped(); if (Now == 2) return {}; if (Now == 3) break; if (!Stop.Sleep(5000)) return Stopped(); } return FRlmU_Fail::V2(TEXT("processing_failed"));
	}
	void CancelServer() // cancelServerBestEffort :111, cancelBestEffort :142
	{
		FString Url, Token; { FScopeLock L(&SessionLock); if (!bSession || bCancelSent.exchange(true)) return; Url = Session.S.CancelUrl; Token = Session.S.Token; } FMCRealmsHttp Q = Action(Url, Token, TEXT("POST"), 5000); Q.ConnectMs = 5000; const FMCRealmsHttpAnswer A = Q.Send(); if (!RlmU_Ok(A.Code)) UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Failed to cancel Realms upload: HTTP %d"), A.Code);
	}

	// AzureBlobUploader.java
	FRlmU_Fail Put(FRlmU_Stop& On, const FString& File, int64 Offset, int64 Length, int64 Size, const FString& Query, const TCHAR* Error, TFunction<void(int64)> Read, const TArray<uint8>* Xml = nullptr) // sendWithRetry :168
	{
		for (int32 i = 0; i < 5; ++i)
		{
			if (On.Is()) return Stopped(); FMCRealmsHttp Q; Q.Verb = TEXT("PUT"); Q.bFollow = false; Q.ConnectMs = 15000; Q.ReadMs = 900000; if (Xml) { Q.Body = *Xml; Q.bBody = true; Q.Headers.Emplace(TEXT("Content-Type"), TEXT("application/xml")); Q.Headers.Emplace(TEXT("x-ms-blob-content-type"), TEXT("application/octet-stream")); }
			else { const TSharedPtr<IFileHandle> In(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File)); if (!In || In->Size() != Size || !In->Seek(Offset)) return FRlmU_Fail::V2(Error); Q.Source = [In](uint8* D, int32 N) { return In->Read(D, N) ? N : -1; }; Q.SourceLength = Length; Q.OnSent = Read; Q.Headers.Emplace(TEXT("Content-Type"), TEXT("application/octet-stream")); if (Query.IsEmpty()) Q.Headers.Emplace(TEXT("x-ms-blob-type"), TEXT("BlockBlob")); }
			FString Url; if (FRlmU_Fail E = Renew(&Url)) return E; Q.Url = Query.IsEmpty() ? Url : Url + (Url.Contains(TEXT("?")) ? TEXT("&") : TEXT("?")) + Query; const FMCRealmsHttpAnswer A = On.Send(Q); if (On.Is()) return Stopped(); if (RlmU_Ok(A.Code)) return {}; if (RlmU_BadAddress(A) || (A.Code && !RlmU_Transient(A.Code)) || i == 4) break; if (!On.Sleep(RlmU_Delay(A.Header(TEXT("Retry-After")), i))) return Stopped();
		}
		return FRlmU_Fail::V2(Error);
	}
	static FString BlockId(int64 N) { const FTCHARToUTF8 U(*FString::Printf(TEXT("block-%06lld"), N)); return FBase64::Encode((const uint8*)U.Get(), U.Length()).Replace(TEXT("+"), TEXT("-")).Replace(TEXT("/"), TEXT("_")).Replace(TEXT("="), TEXT("")); } // :259
	FRlmU_Fail Blocks(const FString& File, int64 Size, int64 Block, int64 Parallel) // uploadBlocks :88
	{
		const int64 Count = 1 + (Size - 1) / Block; if (Count > MAX_int32) return FRlmU_Fail::V2(TEXT("file_too_large")); struct FShared { std::atomic<int64> Next{ 0 }, Sent{ 0 }; FRlmU_Stop Stop; FCriticalSection Lock; FRlmU_Fail Error; }; const TSharedRef<FShared, ESPMode::ThreadSafe> K = MakeShared<FShared, ESPMode::ThreadSafe>(); K->Stop.Parent = &Stop; TArray<TFuture<void>> Workers;
		for (int32 w = 0; w < (int32)FMath::Min3<int64>(Parallel, Count, 32); ++w) Workers.Add(Async(EAsyncExecution::Thread, [this, K, File, Size, Block, Count] // 32: an answer cannot ask for thousands of threads
		{
			for (int64 n = K->Next++; n < Count; n = K->Next++)
			{
				const TSharedRef<int64> Seen = MakeShared<int64>(0); const int64 At = n * Block; const FRlmU_Fail E = Put(K->Stop, File, At, FMath::Min(Block, Size - At), Size, TEXT("comp=block&blockid=") + BlockId(n + 1), TEXT("block_upload_failed"), [this, K, Seen](int64 N) { if (N > *Seen) { const int64 D = N - *Seen; *Seen = N; Status->OnProgress(K->Sent += D); } });
				if (E) { { FScopeLock L(&K->Lock); if (!K->Error && !K->Stop.Is()) K->Error = E; } K->Stop.Cancel(); return; }
			}
		}));
		for (const TFuture<void>& W : Workers) while (!W.WaitFor(FTimespan::FromMilliseconds(100))) if (Stop.Is()) K->Stop.Cancel(); if (Stop.Is()) return Stopped(); if (K->Error) return K->Error; Status->OnWrite(Size); Tell(1);
		FString X = TEXT("<?xml version=\"1.0\" encoding=\"utf-8\"?><BlockList>"); for (int64 n = 1; n <= Count; ++n) X += TEXT("<Latest>") + BlockId(n) + TEXT("</Latest>"); X += TEXT("</BlockList>"); TArray<uint8> Body; const FTCHARToUTF8 U(*X); Body.Append((const uint8*)U.Get(), U.Length()); return Put(Stop, File, 0, 0, Size, TEXT("comp=blocklist"), TEXT("block_list_failed"), nullptr, &Body);
	}
};

// ================================ RealmsUploadScreen.java ================================
struct FRlmU_Screen : FRlmScreen
{
	FRlmScreenPtr Last; int32 ResetSlot; FRlmTaskRef Creation; int64 Realm; int32 SlotId; FMCWorldListScreen::FEntry Level; TSharedPtr<FRlmU_Upload, ESPMode::ThreadSafe> Now; TSharedRef<FRlmU_Status, ESPMode::ThreadSafe> Up = MakeShared<FRlmU_Status, ESPMode::ThreadSafe>(); TArray<FMCRichText> Errors; FMCRichText Status = Rlm_T(TEXT("mco.upload.preparing")); FString Progress;
	bool bCancelled = false, bFinished = false, bDots = true, bShowProgress = true, bStarted = false, bWait = false; TSharedPtr<FRlmButton> Back, Cancel; int32 Ticks = 0; double NextSayMs = 0; FRlmFrameLayout Layout{ this };
	FRlmU_Screen(FRlmTaskRef C, int64 InRealm, int32 InSlot, FRlmScreenPtr InLast, int32 InReset, const FMCWorldListScreen::FEntry& E) : FRlmScreen(FMCRichText()), Last(InLast), ResetSlot(InReset), Creation(C), Realm(InRealm), SlotId(InSlot), Level(E) {}
	virtual void Init() override // :83-112
	{
		Back = Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnBack(); })); Back->bVisible = false; Cancel = Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.cancel")), [this] { OnCancel(); }));
		if (!bStarted)
		{
			if (ResetSlot == -1) { bStarted = true; Upload(); }
			else { TArray<FRlmTaskRef> T; if (Creation) T.Add(Creation); T.Add(RlmTask_SwitchSlot(Realm, ResetSlot, [Me = Self(), this] { if (bStarted) return; bStarted = true; Rlm_SetScreen(Me); Upload(); })); Rlm_SetScreen(RlmScr_LongTask(Last, T)); }
		}
		AddAll(Layout); Reposition();
	}
	virtual void Reposition() override { Layout.Arrange(); }
	void OnBack() { Rlm_SetScreen(RlmScr_Configure(RlmScr_Main(), Realm)); } void OnCancel() { bCancelled = true; if (Now) Now->Cancel(); else { bWait = false; Rlm_SetScreen(Last); } }
	virtual bool KeyPressed(const FRlmKey& K) override { if (!K.Escape()) return FRlmScreen::KeyPressed(K); const FRlmPtr Me = AsShared(); if (bDots) OnCancel(); else OnBack(); return true; }
	virtual void Render(FRlmG& G) override // :149-195
	{
		FRlmScreen::Render(G); if (bShowProgress && !bFinished && Up->Started() && Up->Completed() && Cancel) { Status = Rlm_T(TEXT("mco.upload.verifying")); Cancel->bActive = false; } G.L.Centered(Status, W / 2, 50, -1); if (bDots) G.L.String(Rlm_Lit(GRlmUDots[Ticks / 10 % 4]), W / 2 + MCGui_Width(Status) / 2 + 5, 50, -1);
		if (bShowProgress && Up->Started() && !bCancelled) { Progress = RlmU_Percent(Up->Part()); RlmU_Bar(G, W, Up->Part(), Rlm_T(TEXT("mco.upload.percent"), { Progress })); if (const int64 N = Up->Speed(); N > 0) G.L.String(Rlm_Lit(TEXT("(") + RlmU_Human(N) + TEXT("/s)")), W / 2 + MCGui_Width(Rlm_Lit(Progress)) / 2 + 15, 84, -1); }
		for (int32 i = 0; i < Errors.Num(); ++i) G.L.Centered(Errors[i], W / 2, 110 + 12 * i, -65536);
	}
	virtual void Tick() override
	{
		++Ticks; Up->Refresh(); if (bWait && !MCMenu_OwnServerRunning()) { bWait = false; Upload(); } const double Ms = MCRealms_NowMs(); if (Ms < NextSayMs) return; NextSayMs = Ms + 10000; FString S = MCTextString(Status); if (!Progress.IsEmpty()) S += TEXT("\n") + MCRealms_Text(TEXT("mco.upload.percent"), { Progress }); for (const FMCRichText& E : Errors) S += TEXT("\n") + MCTextString(E); GMCNarrator.SaySystemNow(S);
	}
	void Upload() // :223-269
	{
		if (MCMenu_OwnServerRunning()) { bWait = true; return; } // the world that was left a moment ago is still being saved; Java has ended its server by now
		if (Now) return; const TSharedRef<FRlmU_Upload, ESPMode::ThreadSafe> N = MakeShared<FRlmU_Upload, ESPMode::ThreadSafe>(); Now = N; N->Folder = RlmU_Root() / Level.Folder; N->Realm = Realm; N->Status = Up; FMCRealmsSlot& S = N->Slot; S.SlotId = SlotId; S.Settings = FMCRealmsSlot::Hardcore(Level.bHardcore); // RealmsWorldOptions.createFromSettings
		static const TCHAR* const Modes[] = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }; static const TCHAR* const Hard[] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") }; for (int32 i = 0; i < 4; ++i) { if (Level.GameMode.Equals(Modes[i], ESearchCase::IgnoreCase)) S.Options.GameMode = i; if (Level.Difficulty.Equals(Hard[i], ESearchCase::IgnoreCase)) S.Options.Difficulty = i; }
		S.Options.SlotName = Level.Name.IsEmpty() ? Level.Folder : Level.Name; S.Options.Version = Level.VersionName; S.Options.Compatibility = EMCRealmsCompat::Compatible; const TWeakPtr<FRlmNode> Me = AsShared();
		N->Stage = [Me, this](int32 k) { if (!Me.IsValid()) return; if (k == 0) { bShowProgress = true; Status = Rlm_T(TEXT("mco.upload.uploading"), { Level.Name.IsEmpty() ? Level.Folder : Level.Name }); return; } if (bFinished) return; bShowProgress = false; Progress.Empty(); Status = Rlm_T(k == 1 ? TEXT("mco.upload.verifying") : TEXT("mco.upload.processing")); if (Cancel && !bCancelled) Cancel->bActive = true; };
		N->Done = [Me, this](const FRlmU_Fail& E) { const TSharedPtr<FRlmNode> K = Me.Pin(); if (!K) return; if (E) { const FMCRichText T = E.Status(); if (T.Num()) Status = T; Errors = E.Lines(); } else { Status = Rlm_T(TEXT("mco.upload.done")); if (Back) Back->SetMsg(Rlm_T(TEXT("gui.done"))); } bFinished = true; bDots = false; if (Back) Back->bVisible = true; if (Cancel) Cancel->bVisible = false; Now = nullptr; }; N->Start();
	}
};

// ================================ RealmsSelectFileToUploadScreen.java, the rows of WorldSelectionList.java with EntryType.UPLOAD_WORLD ================================
struct FRlmU_Select;
struct FRlmU_Row : FRlmEntry // WorldListEntry
{
	FRlmU_Select* Of; FMCWorldListScreen::FEntry E; TSharedPtr<FRlmString> Name, Id, Info; FRlmU_Row(FRlmU_Select* InOf, const FMCWorldListScreen::FEntry& InE) : Of(InOf), E(InE)
	{
		const auto Line = [](const FMCRichText& T) { const TSharedRef<FRlmString> S = MakeShared<FRlmString>(T); S->MaxW = 231; if (MCGui_Width(T) > 231) S->Tooltip = T; return S; }; Name = Line(Rlm_Lit(Title())); Id = Line(Rlm_Color(Rlm_Lit(E.LastPlayedMs != -1 ? E.Folder + TEXT(" (") + Rlm_LocalDate(E.LastPlayedMs, true) + TEXT(")") : E.Folder), -8355712)); Info = Line(Rlm_Color(About(), -8355712));
	}
	FString Title() const { return E.Name.IsEmpty() ? E.Folder : E.Name; }
	FMCRichText About() const // LevelSummary.createInfo :153-187; what cannot be uploaded is not in this list
	{
		const FString V = E.VersionName.IsEmpty() ? MCLang(TEXT("selectWorld.versionUnknown")) : E.VersionName; if (E.Series != TEXT("main")) return Rlm_Color(Rlm_T(TEXT("selectWorld.incompatible.info"), { V }), 0xFF5555); FMCRichText R = E.bHardcore ? Rlm_Color(Rlm_T(TEXT("gameMode.hardcore")), -65536) : Rlm_T(*(TEXT("gameMode.") + E.GameMode.ToLower()));
		if (E.bCheats) R = Rlm_Add(R, Rlm_Lit(TEXT(", ") + MCLang(TEXT("selectWorld.commands")))); if (E.bExperimental) R = Rlm_Add(Rlm_Add(R, Rlm_Lit(TEXT(", "))), Rlm_Color(Rlm_T(TEXT("selectWorld.experimental")), 0xFFFF55)); R = Rlm_Add(R, Rlm_Lit(TEXT(", ") + MCLang(TEXT("selectWorld.version")) + TEXT(" "))); FMCRichText T = Rlm_Lit(V); const int32 Id0 = E.MinecraftVersionId;
		if ((Id0 < 4772 ? 0 : Id0) < 4899) { for (FMCTextRun& K : T) K.bItalic = true; } else if (Id0 > MC264::DataVersion) T = Rlm_Color(T, 0xFF5555); return Rlm_Add(R, T); // backupStatus :120-131
	}
	virtual void Draw(FRlmG& G, bool) override { int32 At = CY() + 1; for (const TSharedPtr<FRlmString>& S : { Name, Id, Info }) { S->SetPos(CX() + 35, At); S->Render(G); At = At == CY() + 1 ? CY() + 12 : CY() + 21; } G.L.Texture(E.IconKey.IsEmpty() ? FString(TEXT("textures/misc/unknown_server.png")) : E.IconKey, CX(), CY(), 0, 0, 32, 32, 32, 32); }
	void Interact(); virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override { if (M.Button != 0) return false; if (bDouble) Interact(); return true; } virtual bool KeyPressed(const FRlmKey& K) override { if (!K.Selection()) return FRlmEntry::KeyPressed(K); Interact(); return true; }
	virtual FString Narration() override { FString T = MCNarrate_Text(TEXT("narrator.select.world_info"), { Title(), Rlm_LocalDate(E.LastPlayedMs, true), MCTextString(About()) }); if (E.bExperimental) T += TEXT(". ") + MCLang(TEXT("selectWorld.experimental")); return MCNarrate_Text(TEXT("narrator.select"), { T }); }
};
struct FRlmU_NoRow : FRlmEntry { virtual FString Narration() override { return MCLang(TEXT("mco.upload.select.world.none")); } virtual void Draw(FRlmG& G, bool) override { const FMCRichText T = Rlm_T(TEXT("mco.upload.select.world.none")); G.L.String(T, CXMid() - MCGui_Width(T) / 2, CYMid() - 4, -1); } }; // NoWorldsEntry
struct FRlmU_List : FRlmList { FRlmU_Select* Of; FRlmU_List(FRlmU_Select* InOf, int32 InW, int32 InH) : FRlmList(true, InW, InH, 0, 36), Of(InOf) {} virtual int32 RowW() const override { return 270; } virtual void SetSelected(FRlmEntryPtr E) override; };
struct FRlmU_Select : FRlmScreen
{
	FRlmTaskRef Creation; int64 Realm; int32 SlotId; FRlmScreenPtr Last; int32 ResetSlot; FRlmFrameLayout Layout{ this, 49, 33 }; TSharedPtr<FRlmBox> Search; TSharedPtr<FRlmU_List> List; TSharedPtr<FRlmButton> Go; TArray<FMCWorldListScreen::FEntry> Levels; FString Filter;
	FRlmU_Select(FRlmTaskRef C, int64 InRealm, int32 InSlot, FRlmScreenPtr InLast, int32 InReset) : FRlmScreen(Rlm_T(TEXT("mco.upload.select.world.title"))), Creation(C), Realm(InRealm), SlotId(InSlot), Last(InLast), ResetSlot(InReset) {}
	virtual void Init() override // :42-82
	{
		const TSharedRef<FRlmLinear> Head = Layout.Header->Add(Rlm_Column(4)); Head->Default.Center(); Head->Add(MakeShared<FRlmString>(Title)); Search = Head->Add(MakeShared<FRlmBox>(200, 20, Rlm_T(TEXT("selectWorld.search")))); Search->Responder = [this](const FString& V) { if (V.Equals(Filter, ESearchCase::CaseSensitive)) return; Filter = V; if (Levels.Num()) Fill(); };
		MCMenu_FillWorldList(); for (const FMCWorldListScreen::FEntry& E : GMCMenuWorldScreen.AllWorlds) if (E.Kind == FMCWorldListScreen::EKind::Normal && E.DataVersion == 19133 && !E.bLocked) Levels.Add(E); List = Layout.Contents->Add(MakeShared<FRlmU_List>(this, W, Layout.ContentH())); // LevelSummary.canUpload
		if (GMCMenuErrorOpen) { GMCMenuErrorOpen = false; Rlm_SetScreen(RlmScr_Error(Rlm_T(TEXT("selectWorld.unable_to_load")), Rlm_T(TEXT("selectWorld.load_folder_access")), Last)); return; }
		const TSharedRef<FRlmLinear> Foot = Layout.Footer->Add(Rlm_Row(8)); Foot->Default.Center(); Go = Foot->Add(Rlm_Button(Rlm_T(TEXT("mco.upload.button.name")), [this] { if (Levels.Num() && List->Selected) Upload(static_cast<FRlmU_Row*>(List->Selected.Get())->E); })); Foot->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); })); Go->bActive = false; AddAll(Layout); Reposition(); if (Levels.Num()) Fill(); else List->AddEntry(MakeShared<FRlmU_NoRow>());
	}
	virtual void Reposition() override { if (List) List->UpdateSize(W, Layout); Layout.Arrange(); }
	virtual void SetInitialFocus() override { if (Search) InitialFocus(Search); }
	virtual void OnClose() override { Rlm_SetScreen(Last); }
	void Upload(const FMCWorldListScreen::FEntry& In) { const FMCWorldListScreen::FEntry E = In; Rlm_SetScreen(MakeShared<FRlmU_Screen>(Creation, Realm, SlotId, Last, ResetSlot, E)); }
	void Fill() // fillLevels
	{
		const FString Was = List->Selected ? static_cast<FRlmU_Row*>(List->Selected.Get())->E.Folder : FString(), F = Filter.ToLower(); List->ClearEntries(); FRlmEntryPtr Sel; for (const FMCWorldListScreen::FEntry& E : Levels) { if (!F.IsEmpty() && !(E.Name.IsEmpty() ? E.Folder : E.Name).ToLower().Contains(F, ESearchCase::CaseSensitive) && !E.Folder.ToLower().Contains(F, ESearchCase::CaseSensitive)) continue; const TSharedRef<FRlmU_Row> R = MakeShared<FRlmU_Row>(this, E); List->AddEntry(R); if (!Was.IsEmpty() && E.Folder == Was) Sel = R; } List->SetSelected(Sel); List->SetScroll(List->Scroll); MCNarrate_Input(EMCNarrationTrigger::System);
	}
};
void FRlmU_Row::Interact() { FRlmU_Select* S = Of; const FRlmScreenPtr Keep = S->Self(); Rlm_Click(); S->Upload(E); }
void FRlmU_List::SetSelected(FRlmEntryPtr E) { FRlmList::SetSelected(E); if (Of->Go) Of->Go->bActive = Selected.IsValid(); }
FRlmScreenPtr RlmScr_SelectUpload(FRlmTaskRef Creation, int64 Realm, int32 Slot, FRlmScreenPtr ResetScreen, int32 ResetSlot) { return MakeShared<FRlmU_Select>(Creation, Realm, Slot, ResetScreen, ResetSlot); }

// ================================ FileDownload.java ================================
struct FRlmU_Untar // TarArchiveInputStream over a GzipCompressorInputStream
{
	TUniquePtr<IFileHandle> In; z_stream Z; TArray<uint8> Buf; bool bInit = false, bEnd = false; int64 Left = 0; explicit FRlmU_Untar(const FString& File) { FMemory::Memzero(&Z, sizeof(Z)); Buf.SetNumUninitialized(65536); In.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File)); if (In) { Left = In->Size(); bInit = inflateInit2(&Z, 16 + MAX_WBITS) == Z_OK; } } ~FRlmU_Untar() { if (bInit) inflateEnd(&Z); }
	bool Get(uint8* D, int32 N) // exactly N bytes
	{
		Z.next_out = D; Z.avail_out = N; while (Z.avail_out) { if (bEnd) return false; if (!Z.avail_in && Left > 0) { const int32 K = (int32)FMath::Min<int64>(Left, Buf.Num()); if (!In->Read(Buf.GetData(), K)) return false; Left -= K; Z.next_in = Buf.GetData(); Z.avail_in = K; } const int R = inflate(&Z, Z_NO_FLUSH); if (R == Z_STREAM_END) bEnd = true; else if (R != Z_OK) return false; } return true;
	}
	static int64 Number(const uint8* P, int32 N) { if (P[0] & 0x80) { int64 V = P[0] & 0x7F; for (int32 i = 1; i < N; ++i) V = (V << 8) | P[i]; return V; } int64 V = 0; for (int32 i = 0; i < N; ++i) { if (P[i] >= '0' && P[i] <= '7') V = V * 8 + (P[i] - '0'); else if (P[i] == 0 && V) break; } return V; }
	static FString Name(const uint8* P, int32 N) { int32 L = 0; while (L < N && P[L]) ++L; return FString::ConstructFromPtrSize((const UTF8CHAR*)P, L); }
};
static bool RlmU_Unpack(const FString& File, const FString& World, const FRlmU_Stop& Stop) // the loop of untarGzipArchive :305-331
{
	FRlmU_Untar T(File); if (!T.bInit) return false; IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); if (!PF.CreateDirectoryTree(*World)) return false; FString Long; int64 LongSize = -1; TArray<uint8> Piece; Piece.SetNumUninitialized(65536); uint8 H[512];
	for (;;)
	{
		if (Stop.Is()) return false; if (!T.Get(H, 512)) return T.bEnd && T.Z.avail_out == 512; bool bZero = true; for (const uint8 B : H) bZero &= B == 0; if (bZero) return true; const ANSICHAR Type = (ANSICHAR)H[156]; int64 Size = LongSize >= 0 && Type != 'x' && Type != 'L' ? LongSize : FRlmU_Untar::Number(H + 124, 12); if (Size < 0) return false; const auto Skip = [&](int64 N) { while (N > 0) { const int32 K = (int32)FMath::Min<int64>(N, Piece.Num()); if (!T.Get(Piece.GetData(), K)) return false; N -= K; } return true; };
		const int64 Pad = (512 - Size % 512) % 512; if (Type == 'L' || Type == 'x' || Type == 'g' || Type == 'K') // GNU long name, PAX records
		{
			if (Size > 1024 * 1024) return false; TArray<uint8> R; R.SetNumUninitialized((int32)Size); if (Size && !T.Get(R.GetData(), (int32)Size)) return false; if (!Skip(Pad)) return false; if (Type == 'L') Long = FRlmU_Untar::Name(R.GetData(), R.Num());
			if (Type == 'x') for (int32 At = 0; At < R.Num();) { int32 Len = 0, P = At; while (P < R.Num() && R[P] >= '0' && R[P] <= '9' && Len < 10000000) Len = Len * 10 + R[P++] - '0'; if (Len <= 0 || At + Len > R.Num() || P >= At + Len || R[P] != ' ') return false; const FString Rec = FString::ConstructFromPtrSize((const UTF8CHAR*)R.GetData() + P + 1, FMath::Max(At + Len - P - 2, 0)); FString K, V; if (Rec.Split(TEXT("="), &K, &V)) { if (K == TEXT("path")) Long = V; else if (K == TEXT("size")) LongSize = FCString::Atoi64(*V); } At += Len; } continue;
		}
		FString Name = FRlmU_Untar::Name(H, 100); if (FMemory::Memcmp(H + 257, "ustar", 5) == 0 && H[262] == 0 && H[345]) Name = FRlmU_Untar::Name(H + 345, 155) + TEXT("/") + Name; if (!Long.IsEmpty()) Name = Long; Long.Empty(); LongSize = -1; const bool bDir = Type == '5' || Name.EndsWith(TEXT("/")); if (Type == '1' || Type == '2') Size = 0;
		Name.ReplaceInline(TEXT("\\"), TEXT("/")); if (Name.StartsWith(TEXT("/"))) return false; TArray<FString> Parts, Way; Name.ParseIntoArray(Parts, TEXT("/")); bool bOut = false; for (const FString& P : Parts) { if (P == TEXT(".")) continue; if (P == TEXT("..")) { if (Way.Num()) Way.Pop(); else bOut = true; continue; } if (P.EndsWith(TEXT(".")) || P.EndsWith(TEXT(" "))) return false; for (const TCHAR C : P) if (C < 32 || FCString::Strchr(TEXT("<>:\"|?*"), C)) return false; Way.Add(P); } // Path.of throws on these
		if (bOut || !Way.Num() || Way[0] != TEXT("world")) { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Unexpected entry in Realms world download: %s"), *Name); if (!Skip(Size + (512 - Size % 512) % 512)) return false; continue; } Way.RemoveAt(0); const FString To = Way.Num() ? World / FString::Join(Way, TEXT("/")) : World;
		if (bDir) { if (!PF.CreateDirectoryTree(*To) || !Skip(Size + (512 - Size % 512) % 512)) return false; continue; } if (!Way.Num() || !PF.CreateDirectoryTree(*FPaths::GetPath(To))) return false; const TUniquePtr<IFileHandle> Out(PF.OpenWrite(*To)); if (!Out) return false;
		for (int64 N = Size; N > 0;) { if (Stop.Is()) return false; const int32 K = (int32)FMath::Min<int64>(N, Piece.Num()); if (!T.Get(Piece.GetData(), K) || !Out->Write(Piece.GetData(), K)) return false; N -= K; } if (!Skip((512 - Size % 512) % 512)) return false;
	}
}

// LevelStorageAccess.renameAndDropPlayer (LevelStorageSource.java:651): the two changes are made in the bytes of level.dat, everything else stays as it is.
static bool RlmU_NbtSkip(const TArray<uint8>& B, int32& At, uint8 Type, int32 Depth = 0)
{
	const auto Num = [&B, &At](int32 N) -> int64 { if (At + N > B.Num()) return -1; int64 V = 0; for (int32 i = 0; i < N; ++i) V = (V << 8) | B[At++]; return N == 4 ? (int32)V : V; }; const auto Go = [&B, &At](int64 N) { if (N < 0 || At + N > B.Num()) return false; At += (int32)N; return true; }; if (Depth > 512) return false;
	switch (Type)
	{
	case 1: return Go(1); case 2: return Go(2); case 3: case 5: return Go(4); case 4: case 6: return Go(8); case 7: return Go(Num(4)); case 8: return Go(Num(2)); case 11: { const int64 N = Num(4); return N >= 0 && Go(N * 4); } case 12: { const int64 N = Num(4); return N >= 0 && Go(N * 8); }
	case 9: { const int64 E = Num(1), N = Num(4); if (E < 0) return false; for (int64 i = 0; i < N; ++i) if (!RlmU_NbtSkip(B, At, (uint8)E, Depth + 1)) return false; return true; }
	case 10: for (;;) { const int64 E = Num(1); if (E < 0) return false; if (!E) return true; if (!Go(Num(2)) || !RlmU_NbtSkip(B, At, (uint8)E, Depth + 1)) return false; }
	default: return false;
	}
}
static bool RlmU_Rename(const FString& World, const FString& Name)
{
	const FString File = World / TEXT("level.dat"); TArray<uint8> Raw, Piece; { FRlmU_Untar T(File); if (!T.bInit) return false; while (!T.bEnd) { const int32 Had = Raw.Num(); Raw.SetNumUninitialized(Had + 65536); const uLong Before = T.Z.total_out; const bool bFull = T.Get(Raw.GetData() + Had, 65536); Raw.SetNum(Had + (int32)(T.Z.total_out - Before)); if (!bFull && !T.bEnd) return false; if (Raw.Num() > 256 * 1024 * 1024) return false; } }
	int32 At = 0; if (Raw.Num() < 4 || Raw[0] != 10) return false; At = 3 + ((Raw[1] << 8) | Raw[2]); const auto Entry = [&](int32& Start, uint8& Type, FString& Key) { Start = At; if (At >= Raw.Num()) return false; Type = Raw[At++]; if (!Type) return false; if (At + 2 > Raw.Num()) return false; const int32 L = (Raw[At] << 8) | Raw[At + 1]; At += 2; if (At + L > Raw.Num()) return false; Key = FString::ConstructFromPtrSize((const UTF8CHAR*)Raw.GetData() + At, L); At += L; return true; };
	int32 Start = 0; uint8 Type = 0; FString Key; bool bData = false; while (Entry(Start, Type, Key)) { if (Key == TEXT("Data") && Type == 10) { bData = true; break; } if (!RlmU_NbtSkip(Raw, At, Type)) return false; } if (!bData) return false; const int32 Inside = At; TArray<TPair<int32, int32>> Cut; while (Entry(Start, Type, Key)) { if (!RlmU_NbtSkip(Raw, At, Type)) return false; if (Key == TEXT("LevelName") || Key == TEXT("singleplayer_uuid")) Cut.Emplace(Start, At); } if (Start >= Raw.Num() || Raw[Start] != 0) return false;
	for (int32 i = Cut.Num() - 1; i >= 0; --i) Raw.RemoveAt(Cut[i].Key, Cut[i].Value - Cut[i].Key); TArray<uint8> Tag; const auto Str = [&Tag](const FString& S) { const FTCHARToUTF8 U(*S); Tag.Add((uint8)(U.Length() >> 8)); Tag.Add((uint8)U.Length()); Tag.Append((const uint8*)U.Get(), U.Length()); }; Tag.Add(8); Str(TEXT("LevelName")); Str(Name.TrimStartAndEnd()); Raw.Insert(Tag, Inside);
	z_stream Z; FMemory::Memzero(&Z, sizeof(Z)); if (deflateInit2(&Z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false; Piece.SetNumUninitialized((int32)deflateBound(&Z, Raw.Num()) + 64); Z.next_in = Raw.GetData(); Z.avail_in = Raw.Num(); Z.next_out = Piece.GetData(); Z.avail_out = Piece.Num(); const bool bOk = deflate(&Z, Z_FINISH) == Z_STREAM_END; Piece.SetNum((int32)Z.total_out); deflateEnd(&Z); if (!bOk) return false;
	IFileManager& FM = IFileManager::Get(); const FString New = World / TEXT("level.dat_new"); if (!FFileHelper::SaveArrayToFile(Piece, *New) || FM.Copy(*(World / TEXT("level.dat_old")), *File) != COPY_OK) return false; return FM.Move(*File, *New); // saveLevelData: Util.safeReplaceFile
}

struct FRlmU_Download : TSharedFromThis<FRlmU_Download, ESPMode::ThreadSafe>
{
	enum EStage : int32 { Preparing, Downloading, Extracting, Finished, LockFailed, Cancelled }; FMCRealmsDownloadInfo Info; FString WorldName; std::atomic<int32> Stage{ Preparing }; std::atomic<bool> bError{ false }, bOver{ false }; std::atomic<int64> Written{ 0 }, Total{ 0 }; FRlmU_Stop Stop; static inline std::atomic<bool> bBusy{ false }; // DOWNLOAD_LOCK
	void Start() { Async(EAsyncExecution::Thread, [Me = AsShared()] { const double End = MCRealms_NowMs() + 1000; bool bFree = false; while (!bBusy.compare_exchange_strong(bFree, true)) { bFree = false; if (MCRealms_NowMs() > End) { Me->Stage = LockFailed; return; } FPlatformProcess::Sleep(0.02f); } if (Me->Stop.Is()) Me->Stage = Cancelled; else { Me->Stage = Downloading; Me->Run(); if (Me->Stop.Is()) Me->Stage = Cancelled; else if (!Me->bError) Me->Stage = Finished; } bBusy = false; Me->bOver = true; }); } // downloadSave :195
private:
	bool Get(const FString& Url, const FString& File) // download :182
	{
		const TSharedPtr<IFileHandle> Out(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*File)); if (!Out) return false; Written = 0; FMCRealmsHttp Q; Q.Url = Url; Q.ConnectMs = Q.ReadMs = 120000; Q.bFollow = false; Q.OnLength = [this](int64 N) { Total = FMath::Max<int64>(N, 0); }; Q.Sink = [this, Out](const uint8* D, int32 N) { if (!Out->Write(D, N)) return false; Written += N; return true; };
		const FMCRealmsHttpAnswer A = Stop.Send(Q); if (A.Code != 200 && !Stop.Is()) UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Failed to download file: %d %s"), A.Code, *A.Error); return A.Code == 200;
	}
	void Run() // download :126-180
	{
		FString World; { const FString Tmp = RlmU_Temp(TEXT("backup")); if (!Get(Info.Link, Tmp)) bError = true; if (!bError && !Stop.Is() && Written >= Total) { Stage = Extracting; World = Extract(Tmp); if (World.IsEmpty()) bError = true; } IFileManager::Get().Delete(*Tmp, false, true, true); } if (bError || Stop.Is() || Info.PackUrl.IsEmpty() || Info.PackHash.IsEmpty() || World.IsEmpty()) return;
		const FString Tmp = RlmU_Temp(TEXT("resources")); if (!Get(Info.PackUrl, Tmp)) bError = true; else if (Written >= Total && !Stop.Is()) // finishResourcePackDownload :388
		{
			const FString Hash = Sha1(Tmp), Want = Info.PackHash; if (!Hash.Equals(Want, ESearchCase::CaseSensitive)) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Resourcepack had wrong hash (expected %s, found %s). Deleting it."), *Want, *Hash); bError = true; } else if (IFileManager::Get().Copy(*(World / TEXT("resourcepacks/resources.zip")), *Tmp) != COPY_OK) bError = true;
		}
		IFileManager::Get().Delete(*Tmp, false, true, true);
	}
	static FString Sha1(const FString& File) { FSHA1 H; const TUniquePtr<IFileHandle> In(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File)); TArray<uint8> P; P.SetNumUninitialized(65536); for (int64 Left = In ? In->Size() : 0; Left > 0;) { const int32 K = (int32)FMath::Min<int64>(Left, P.Num()); if (!In->Read(P.GetData(), K)) return FString(); H.Update(P.GetData(), K); Left -= K; } return H.Finalize().ToString().ToLower(); }
	static bool Acceptable(const FString& Name) { IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); const FString P = RlmU_Root() / Name; if (PF.DirectoryExists(*P) || PF.FileExists(*P) || !PF.CreateDirectoryTree(*P)) return false; PF.DeleteDirectory(*P); return true; } // isNewLevelIdAcceptable
	FString Extract(const FString& File) // untarGzipArchive :249-372; empty = an error
	{
		FString Name = WorldName.TrimStartAndEnd(); for (TCHAR& C : Name) if (C < 32 || FCString::Strchr(TEXT("/`?*\\<>|\":."), C)) C = '_'; if (Name.IsEmpty()) Name = TEXT("Realm"); static const TCHAR* const Bad[] = { TEXT("CON"), TEXT("COM"), TEXT("PRN"), TEXT("AUX"), TEXT("CLOCK$"), TEXT("NUL"), TEXT("COM1"), TEXT("COM2"), TEXT("COM3"), TEXT("COM4"), TEXT("COM5"), TEXT("COM6"), TEXT("COM7"), TEXT("COM8"), TEXT("COM9"), TEXT("LPT1"), TEXT("LPT2"), TEXT("LPT3"), TEXT("LPT4"), TEXT("LPT5"), TEXT("LPT6"), TEXT("LPT7"), TEXT("LPT8"), TEXT("LPT9") }; for (const TCHAR* B : Bad) if (Name.Equals(B, ESearchCase::IgnoreCase)) { Name = TEXT("_") + Name + TEXT("_"); break; }
		int32 Number = 1; IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); PF.CreateDirectoryTree(*RlmU_Root()); PF.IterateDirectory(*RlmU_Root(), [&](const TCHAR* K, bool bDir)
		{
			if (!bDir || !(PF.FileExists(*(FString(K) / TEXT("level.dat"))) || PF.FileExists(*(FString(K) / TEXT("level.dat_old"))))) return true; const FString Id = FPaths::GetCleanFilename(K); if (!Id.ToLower().StartsWith(Name.ToLower(), ESearchCase::CaseSensitive)) return true; int32 Dash = INDEX_NONE; const bool bDash = Id.FindLastChar('-', Dash); const FString Tail = bDash ? Id.Mid(Dash + 1) : FString(); bool bNum = Tail.Len() > 0 && Tail.Len() < 10; for (const TCHAR C : Tail) bNum &= C >= '0' && C <= '9';
			if (bNum) Number = FMath::Max(Number, FCString::Atoi(*Tail)); else ++Number; return true;
		});
		FString Final = Name; if (Number > 1 || !Acceptable(Name)) { const auto Of = [&] { return Number == 1 ? Name : Name + TEXT("-") + FString::FromInt(Number); }; Final = Of(); while (!Acceptable(Final)) { if (++Number > 100000) return FString(); Final = Of(); } }
		const FString World = RlmU_Root() / Final; const bool bOk = RlmU_Unpack(File, World, Stop); if (!bOk) UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Error extracting world")); if (!RlmU_Rename(World, Final)) UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Failed to modify unpacked realms level %s"), *Final); return bOk ? World : FString();
	}
};

// ================================ RealmsDownloadLatestWorldScreen.java ================================
struct FRlmU_DownScreen : FRlmScreen
{
	FRlmScreenPtr Last; TSharedRef<FRlmU_Download, ESPMode::ThreadSafe> D = MakeShared<FRlmU_Download, ESPMode::ThreadSafe>(); TFunction<void(bool)> Callback; TSharedPtr<FRlmButton> Cancel; bool bChecked = false, bCancelled = false, bWas = false; int32 Anim = 0, Dot = 0; int64 WasBytes = 0, PerSecond = 0; double WasMs = 0, NextSayMs = 0; FString Progress;
	FRlmU_DownScreen(FRlmScreenPtr InLast, const FMCRealmsDownloadInfo& Info, const FString& Name, TFunction<void(bool)> C) : FRlmScreen(FMCRichText()), Last(InLast), Callback(MoveTemp(C)) { D->Info = Info; D->WorldName = Name; }
	virtual void Init() override { Cancel = Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.cancel")), [this] { OnClose(); }, 200, 20, (W - 200) / 2, H - 42)); Check(); }
	virtual void Reposition() override { const FMCRichText T = Cancel ? Cancel->Msg : FMCRichText(); FRlmScreen::Reposition(); if (T.Num()) Cancel->SetMsg(T); }
	void Check() // checkDownloadSize :74; the size is asked for beside the game, which Java lets wait
	{
		if (bChecked) return; bChecked = true; const TWeakPtr<FRlmNode> Me = AsShared(); MCRealms_Async([Url = D->Info.Link, K = D]() -> int64 { FMCRealmsHttp Q; Q.Verb = TEXT("HEAD"); Q.Url = Url; Q.ConnectMs = Q.ReadMs = 120000; Q.bFollow = false; const FMCRealmsHttpAnswer A = K->Stop.Send(Q); if (!A.Code) UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Unable to get content length for download")); return FCString::Atoi64(*A.Header(TEXT("Content-Length"))); }, [Me, this](int64& Size)
		{
			const TSharedPtr<FRlmNode> K = Me.Pin(); if (!K || bCancelled) return; if (Size < GRlmUMax) { D->Start(); return; } Rlm_SetScreen(RlmPopup_WarningOk(Self(), Rlm_T(TEXT("mco.download.confirmation.oversized"), { RlmU_Human(GRlmUMax) }), [K, this](FRlmPopup&) { Rlm_SetScreen(Self()); D->Start(); }));
		});
	}
	bool Failed() const { return D->bError && D->bOver; } bool Over() const { return D->bOver; }
	FMCRichText Status() const { switch (D->Stage.load()) { case FRlmU_Download::Downloading: return Rlm_T(TEXT("mco.download.downloading"), { D->WorldName }); case FRlmU_Download::Extracting: return Rlm_T(TEXT("mco.download.extracting")); case FRlmU_Download::Finished: return Rlm_T(TEXT("mco.download.done")); case FRlmU_Download::LockFailed: return Rlm_T(TEXT("mco.download.failed")); case FRlmU_Download::Cancelled: return Rlm_T(TEXT("mco.download.cancelled")); default: return Rlm_T(TEXT("mco.download.preparing")); } }
	virtual void Tick() override
	{
		++Anim; if (Over() && !bCancelled) Cancel->SetMsg(Rlm_T(TEXT("gui.done"))); const double Ms = MCRealms_NowMs(); if (Ms < NextSayMs) return; NextSayMs = Ms + 10000; FString S = MCLang(TEXT("mco.download.title")) + TEXT("\n") + MCTextString(Status()); if (!Progress.IsEmpty()) S += TEXT("\n") + MCRealms_Text(TEXT("mco.download.percent"), { Progress }) + TEXT("\n") + MCRealms_Text(TEXT("mco.download.speed.narration"), { RlmU_Human(PerSecond) }); if (Failed()) S += TEXT("\n") + MCLang(TEXT("mco.download.failed")); GMCNarrator.SaySystemNow(S);
	}
	virtual void OnClose() override { bCancelled = true; const bool bGood = Over() && !D->bError; if (!Over()) D->Stop.Cancel(); if (bGood && Callback) Callback(true); Rlm_SetScreen(Last); }
	virtual void Render(FRlmG& G) override // :130-193
	{
		FRlmScreen::Render(G); const FMCRichText S = Status(); G.L.Centered(Rlm_T(TEXT("mco.download.title")), W / 2, 20, -1); G.L.Centered(S, W / 2, 50, -1); if (!Over()) { if (Anim != 0 && Anim % 10 == 0) ++Dot; G.L.String(Rlm_Lit(GRlmUDots[Dot % 4]), W / 2 + MCGui_Width(S) / 2 + 5, 50, -1); }
		if (const int64 N = D->Written; N != 0 && !bCancelled)
		{
			const int64 T = D->Total; const double P = T > 0 ? FMath::Min((double)N / T, 1.0) : 1.0; Progress = RlmU_Percent(P); RlmU_Bar(G, W, P, Rlm_T(TEXT("mco.download.percent"), { Progress })); if (Anim % 20 == 0) { if (bWas) PerSecond = 1000 * (N - WasBytes) / FMath::Max<int64>((int64)(G.Now - WasMs), 1); bWas = true; WasBytes = N; WasMs = G.Now; }
			if (PerSecond > 0) G.L.String(Rlm_T(TEXT("mco.download.speed"), { RlmU_Human(PerSecond) }), W / 2 + MCGui_Width(Rlm_Lit(Progress)) / 2 + 15, 84, -1);
		}
		if (Failed()) G.L.Centered(Rlm_T(TEXT("mco.download.failed")), W / 2, 110, -65536);
	}
};
FRlmScreenPtr RlmScr_Download(FRlmScreenPtr Last, const FMCRealmsDownloadInfo& Info, const FString& WorldName, TFunction<void(bool)> Callback) { return MakeShared<FRlmU_DownScreen>(Last, Info, WorldName, MoveTemp(Callback)); }

// ================================ RealmsCreateWorldFlow.java ================================
static bool GRlmUCreating = false; bool Rlm_CreatingWorld() { return GRlmUCreating; } FMCRealmsOpenCreate& MCRealms_CreatePage() { static FMCRealmsOpenCreate F; return F; }
static bool RlmU_FinishWorld(const FString& World, const FMCRealmsNewWorld& N) // createTemporaryWorldFolder :111-134: the generator settings and the rules are in data/ of the world itself, not of the overworld
{
	IFileManager& FM = IFileManager::Get(); const FString Data = World / TEXT("data/minecraft"), Made = World / TEXT("dimensions/minecraft/overworld/data/minecraft/world_gen_settings.dat"); if (!FM.FileExists(*(World / TEXT("level.dat"))) || !FM.MakeDirectory(*Data, true) || (!FM.FileExists(*(Data / TEXT("world_gen_settings.dat"))) && !FM.Move(*(Data / TEXT("world_gen_settings.dat")), *Made))) return false; // Made: only a world tool on Paper (-mcpaper) puts it there
	FM.DeleteDirectory(*(World / TEXT("dimensions")), false, true); FM.Delete(*(World / TEXT("session.lock")), false, true, true); if (!N.Rules.Num()) return true;
	TArray<uint8> B; const auto Str = [&B](const FString& S) { const FTCHARToUTF8 U(*S); B.Add((uint8)(U.Length() >> 8)); B.Add((uint8)U.Length()); B.Append((const uint8*)U.Get(), U.Length()); }; const auto Int = [&B](int32 V) { for (int32 i = 24; i >= 0; i -= 8) B.Add((uint8)((uint32)V >> i)); }; B.Add(10); Str(FString()); B.Add(10); Str(TEXT("data")); // writeGameRules: a rule that is not named keeps its default
	for (const TPair<FString, FString>& R : N.Rules) { const FString Key = R.Key.Contains(TEXT(":")) ? R.Key : TEXT("minecraft:") + R.Key; const bool bBool = R.Value == TEXT("true") || R.Value == TEXT("false"); B.Add(bBool ? 1 : 3); Str(Key); if (bBool) B.Add(R.Value == TEXT("true") ? 1 : 0); else Int(FCString::Atoi(*R.Value)); } B.Add(0); B.Add(3); Str(TEXT("DataVersion")); Int(5136); B.Add(0);
	TArray<uint8> Gz; z_stream Z; FMemory::Memzero(&Z, sizeof(Z)); if (deflateInit2(&Z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false; Gz.SetNumUninitialized((int32)deflateBound(&Z, B.Num()) + 64); Z.next_in = B.GetData(); Z.avail_in = B.Num(); Z.next_out = Gz.GetData(); Z.avail_out = Gz.Num(); const bool bOk = deflate(&Z, Z_FINISH) == Z_STREAM_END; Gz.SetNum((int32)Z.total_out); deflateEnd(&Z); return bOk && FFileHelper::SaveArrayToFile(Gz, *(Data / TEXT("game_rules.dat")));
}
static void RlmU_DropWorld(const FString& World) { if (FPaths::GetCleanFilename(World).StartsWith(TEXT("realms-new-"))) IFileManager::Get().DeleteDirectory(*World, false, true); } // the temporary folder that this flow made
void Rlm_CreateWorld(FRlmScreenPtr Return, FRlmScreenPtr Last, int32 Slot, FMCRealmsServerRef Server, FRlmTaskRef Creation) // createWorld :38-109
{
	const auto Bad = [Last](const TCHAR* Why) { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Failed to create realms world: %s"), Why); Rlm_SetScreen(RlmScr_Error(Rlm_T(TEXT("mco.create.world.failed")), Last)); }; if (!MCRealms_CreatePage()) { Bad(TEXT("the create world page is not connected")); return; } GRlmUCreating = true;
	MCRealms_CreatePage()([=](const FMCRealmsNewWorld& N)
	{
		GRlmUCreating = false; if (N.Values.Num() < 12) { Bad(TEXT("no level settings")); return; } const FString Folder = TEXT("realms-new-") + FGuid::NewGuid().ToString(EGuidFormats::Digits), World = RlmU_Root() / Folder; IFileManager::Get().MakeDirectory(*World, true); if (N.CopyPacks) N.CopyPacks(World / TEXT("datapacks")); // before the level data: they are read with these packs
		MCWorldRepair_Create(Folder, N.Values, [=](bool bMade)
		{
			if (!bMade || !RlmU_FinishWorld(World, N)) { RlmU_DropWorld(World); Bad(TEXT("Failed to create temporary world folder")); return; }
			const TSharedRef<FRlmU_Upload, ESPMode::ThreadSafe> U = MakeShared<FRlmU_Upload, ESPMode::ThreadSafe>(); U->bAllowV2 = false; U->Folder = World; U->Realm = Server->Id; FMCRealmsSlot& S = U->Slot; S.SlotId = Slot; S.Settings = FMCRealmsSlot::Hardcore(N.Values[3] == TEXT("1")); S.Options.SlotName = N.Values[0]; S.Options.Difficulty = FCString::Atoi(*N.Values[2]); S.Options.Version = MC_VERSION_NAME;
			static const TCHAR* const Modes[] = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }; for (int32 i = 0; i < 4; ++i) if (N.Values[1] == Modes[i]) S.Options.GameMode = i;
			U->Done = [=](const FRlmU_Fail& E)
			{
				RlmU_DropWorld(World); if (E.Kind == ERlmU::Cancelled) { Rlm_SetScreen(Last); return; } if (E) { Bad(*(MCTextString(E.Status()) + (E.Kind == ERlmU::TooBig ? TEXT("too big") : TEXT("")))); return; }
				if (FRlmConfigure* C = RlmMain_AsConfigure(Return)) C->FetchServerData(Server->Id); if (Creation) RlmMain_Play(Server, Return, true); else Rlm_SetScreen(Return); RlmMain_RefreshServerList();
			};
			Rlm_SetScreen(MakeShared<FRlmAlert>([U] { U->Cancel(); }, Rlm_T(TEXT("mco.create.world.reset.title")), FMCRichText(), Rlm_T(TEXT("gui.cancel")), false));
			if (!Creation) { U->Start(); return; } const FMCRealmsClientRef C = FMCRealmsClient::Get(); Async(EAsyncExecution::Thread, [U, Creation, C] { Creation->Run(C.Get()); U->Start(); }); // realmCreationTask.run(), then packAndUpload
		});
	}, [=] { GRlmUCreating = false; Rlm_SetScreen(Return); });
}
