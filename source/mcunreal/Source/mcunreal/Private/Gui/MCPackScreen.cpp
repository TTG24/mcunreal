// Q195: resource pack selection screen. PackSelectionScreen.java (PS), PackSelectionModel.java (PM), TransferableSelectionList.java (TSL).
#include "Gui/MCPackScreen.h"
#include "HAL/FileManager.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Net/MCServerPinger.h"   // Q350: MCStatus_ComponentFromJson — a pack.mcmeta description Component -> FMCRichText (MCServerPinger.h:69)
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/CString.h"          // Q350: FUTF8ToTCHAR for the UTF-8 pack.mcmeta bytes (same pattern as MCServerPinger.cpp:246-248)
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/DragAndDrop.h"     // FExternalDragOperation
#include "Widgets/SLeafWidget.h"
#include "Gui/MCHud.h"             // GMCHud.Toasts
#include "Gui/MCFriendsExtra.h"    // MCLinks
#include "HAL/PlatformProcess.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif
#include "MCUnreal.h"
#include "HAL/PlatformFileManager.h"
#include "zlib.h"                  // Q350: raw inflate of .zip entries (same direct-zlib path as MCMainMenu.cpp:64)

namespace
{
	// PackSelectionModel.java:164-170 toggleSelection: insert into the other list by getDefaultPosition (Pack.java:151-175): BOTTOM appends, TOP inserts at the front.
	void InsertByPosition(TArray<FMCPackScreen::FPack>& Into, const FMCPackScreen::FPack& P, bool bAfter)
	{
		if (P.bBottomPos) Into.Add(P);                     // Position.BOTTOM: appended at the end
		else Into.Insert(P, 0);                            // Position.TOP: inserted at the front
	}
	// ChatFormatting.GRAY (0xAAAAAA) of the source decoration (PackSource.java:33-36 decorateWithSource).
	FMCRichText DecorateWithSource(const FMCRichText& Desc, const TCHAR* SourceKey)
	{
		FMCRichText R = Desc;
		FMCTextRun S; S.Text = FString::Printf(TEXT(" (%s)"), *MCLang(SourceKey)); // pack.nameAndSource "%s (%s)" (PackSource.java:35)
		S.bHasColor = true; S.Color = -5592406; // GRAY 0xFFAAAAAA
		R.Add(S);
		return R;
	}
	FMCPackScreen::FPack MakeBuiltIn(const TCHAR* Id, const TCHAR* NameKey, const FString& DescText)
	{
		FMCPackScreen::FPack P;
		P.Id = Id;
		P.Title = MCPlainText(MCLang(NameKey)); // getPackTitle: SPECIAL_PACK_NAMES or literal id (ClientPackSource.java:36-38,78-81)
		FMCRichText D = MCPlainText(DescText);
		for (FMCTextRun& R : D) { R.bHasColor = true; R.Color = -8355712; } // MultiLineTextWidget color 0xFF808080 (TSL:124)
		P.Description = DecorateWithSource(D, TEXT("pack.source.builtin")); // BUILT_IN source decorate (ClientPackSource.java:40,88; PackSource.java:10)
		P.Compatibility = FMCPackScreen::CompatCompatible;
		return P;
	}
	// Greedy word wrap of a rich text to MaxW px, MultiLineTextWidget.setMaxRows(2) (TSL:125): at most two lines, the rest dropped.
	void WrapTwoLines(const FMCGuiList& L, const FMCRichText& Src, double MaxW, TArray<FMCRichText>& Out)
	{
		Out.Reset();
		FMCRichText Line;
		double W = 0;
		for (const FMCTextRun& R : Src)
		{
			if (Out.Num() == 2) break; // maxRows 2
			FString Cur = R.Text;
			while (!Cur.IsEmpty())
			{
				FMCTextRun T = R; T.Text = Cur;
				const int32 TW = L.WidthOf(T.Text.IsEmpty() ? FMCRichText() : (FMCRichText{ T }));
				if (W + TW <= MaxW || Cur.Contains(TEXT(" ")))
				{
					int32 Split = INDEX_NONE;
					if (W + TW > MaxW) Cur.FindLastChar(TEXT(' '), Split); // break at the last space that fits
					if (Split != INDEX_NONE && Split > 0)
					{
						FMCTextRun Head = R; Head.Text = Cur.Left(Split);
						Line.Add(Head); Out.Add(Line); Line.Reset();
						Cur = Cur.Mid(Split + 1);
						W = 0;
						continue;
					}
				}
				Line.Add(T); W += TW;
				break;
			}
		}
		if (Line.Num() && Out.Num() < 2) Out.Add(Line);
	}

	// Q350: serialize a JSON value back to text; MCStatus_ComponentFromJson takes an FString (MCServerPinger.cpp:300-307).
	FString MCPack_JsonText(const TSharedPtr<FJsonValue>& V)
	{
		if (!V.IsValid()) return TEXT("null");
		switch (V->Type) // FJsonValue.Type is
		{
		case EJson::Null: return TEXT("null");
		case EJson::Boolean: return V->AsBool() ? TEXT("true") : TEXT("false"); // EJson::Boolean (MCServerPinger.cpp:68)
		case EJson::Number: return FString::Printf(TEXT("%g"), V->AsNumber());
		case EJson::String:
		{
			FString R = TEXT("\"");
			for (TCHAR C : V->AsString())
			{
				if (C == TEXT('"') || C == TEXT('\\')) R += FString::Printf(TEXT("\\%c"), C);
				else if (C < 32) R += FString::Printf(TEXT("\\u%04x"), (int32)C);
				else R.AppendChar(C);
			}
			return R + TEXT("\"");
		}
		case EJson::Array:
		{
			FString R = TEXT("[");
			const TArray<TSharedPtr<FJsonValue>> Items = V->AsArray();
			for (int32 I = 0; I < Items.Num(); ++I) { if (I) R += TEXT(","); R += MCPack_JsonText(Items[I]); }
			return R + TEXT("]");
		}
		default: // Object; component keys are fixed ASCII field names (text, color, ...)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			if (!O.IsValid()) return TEXT("null");
			FString R = TEXT("{");
			bool bFirst = true;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : O->Values)
			{
				if (!bFirst) R += TEXT(",");
				bFirst = false;
				R += FString::Printf(TEXT("\"%s\":%s"), *Field.Key, *MCPack_JsonText(Field.Value));
			}
			return R + TEXT("}");
		}
		}
	}

	// Q350: read Name (a root-level zip entry, e.g. pack.mcmeta — FilePackResources reads it from the zip root) out of the
	// zip bytes. Central-directory walk, no zip64; method 0 stored, 8 raw deflate.
	bool MCPack_ZipRead(const TArray<uint8>& Zip, const TCHAR* Name, TArray<uint8>& Out)
	{
		const int32 NameLen = FCString::Strlen(Name);
		auto U16 = [&Zip](int32 O) { return (int32)((int32)Zip[O] | ((int32)Zip[O + 1] << 8)); };
		auto U32 = [&Zip](int32 O) { return (int32)(((uint32)Zip[O]) | ((uint32)Zip[O + 1] << 8) | ((uint32)Zip[O + 2] << 16) | ((uint32)Zip[O + 3] << 24)); };
		int32 Eocd = -1; // end-of-central-directory 0x06054b50; the comment is at most 65535 bytes, so scan back that far
		for (int32 I = Zip.Num() - 22; I >= 0 && I >= Zip.Num() - 22 - 65536; --I)
			if (Zip.Num() >= 22 && U32(I) == 0x06054b50) { Eocd = I; break; }
		if (Eocd < 0) return false;
		const int32 Count = U16(Eocd + 10);
		int32 Ent = U32(Eocd + 16); // central directory offset
		for (int32 K = 0; K < Count; ++K)
		{
			if (Ent < 0 || (int64)Ent + 46 > Zip.Num() || U32(Ent) != 0x02014b50) return false; // central file header
			const int32 NLen = U16(Ent + 28), ExtraLen = U16(Ent + 30), CSize = U32(Ent + 20), USize = U32(Ent + 24);
			if ((int64)Ent + 46 + NLen > Zip.Num()) return false;
			bool bMatch = NLen == NameLen;
			for (int32 J = 0; bMatch && J < NameLen; ++J) bMatch = Zip[Ent + 46 + J] == (uint8)Name[J];
			if (bMatch)
			{
				const int32 Method = U16(Ent + 10), LocalOff = U32(Ent + 42);
				if (LocalOff < 0 || (int64)LocalOff + 30 > Zip.Num() || U32(LocalOff) != 0x04034b50) return false; // local file header
				const int32 DataOff = LocalOff + 30 + U16(LocalOff + 26) + U16(LocalOff + 28); // the local name/extra lengths may differ from the central ones
				if (CSize < 0 || (int64)DataOff + CSize > Zip.Num() || USize < 0 || USize > (1 << 20)) return false; // a pack.mcmeta is small: refuse a broken or absurd size
				const uint8* Src = Zip.GetData() + DataOff;
				if (Method == 0) { Out.Reset(); Out.Append(Src, CSize); return true; } // stored (TArray::Append(const ElementType*, int32))
				if (Method != 8) return false; // only deflated or stored entries are read
				Out.Init(0, USize); // TArray has no SetZero (TArray::Init(Element, Count))
				z_stream S;
				FMemory::Memzero(&S, sizeof(S));
				S.next_in = const_cast<Bytef*>(Src); S.avail_in = CSize;
				S.next_out = Out.GetData(); S.avail_out = USize;
				int R = Z_DATA_ERROR; // -MAX_WBITS: raw deflate, no gzip header
				if (inflateInit2(&S, -MAX_WBITS) == Z_OK) R = inflate(&S, Z_FINISH);
				inflateEnd(&S);
				return R == Z_STREAM_END;
			}
			Ent += 46 + NLen + ExtraLen + U16(Ent + 32); // next entry: header + name + extra + comment
		}
		return false;
	}

	// Q350: build the row of a discovered pack from its pack.mcmeta text (Pack.java:45-72 readPackMetadata): a broken file
	// or a missing "pack" section / description skips the pack; a broken format field falls back to the FALLBACK metadata
	// (description only, range (MAX,MAX] -> UNKNOWN, PackMetadataSection.java:12-15). Returns false when the pack is skipped.
	bool MCPack_MakeDiscovered(const FString& PackName, const FString& MetaText, FMCPackScreen::FPack& Out, const int32 LastPre = 81, const int32 Current = 129) // client packs: 64 and 104
	{
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MetaText), Root) || !Root.IsValid()) return false; // broken JSON: the fallback codec fails too (Pack.java:52-54,68-71)
		const TSharedPtr<FJsonObject>* PackObjPtr = nullptr; // FJsonObject::TryGetObjectField takes const TSharedPtr<FJsonObject>*& (MCSoundLoops.cpp:156 pattern)
		if (!Root->TryGetObjectField(TEXT("pack"), PackObjPtr) || !PackObjPtr->IsValid()) return false; // missing section -> null -> skipped (Pack.java:57-59)
		const TSharedPtr<FJsonObject> Pack = *PackObjPtr;
		const TSharedPtr<FJsonValue> DescV = Pack->TryGetField(TEXT("description")); // description required in both codecs (PackMetadataSection.java:12-15,22-24)
		if (!DescV.IsValid()) return false;
		Out.Id = TEXT("file/") + PackName;                       // createDiscoveredFilePackInfo id (FolderRepositorySource.java:61-64)
		Out.Title = MCPlainText(PackName);                       // Component.literal(name) (FolderRepositorySource.java:63)
		FMCRichText D = MCStatus_ComponentFromJson(MCPack_JsonText(DescV)); // description Component (PackMetadataSection.java:13,23)
		for (FMCTextRun& R : D) { R.bHasColor = true; R.Color = -8355712; } // MultiLineTextWidget 0xFF808080 (TSL:124)
		Out.Description = LastPre == 81 ? DecorateWithSource(D, TEXT("pack.source.world")) : D; // PackSource.DEFAULT for the client folder, PackSource.WORLD (ServerPacksSource.java:71-73; PackSource.java:33-36)
		{ // FeatureFlagsMetadataSection: {"features": {"enabled": [...]}}
			const TSharedPtr<FJsonObject>* F = nullptr; const TArray<TSharedPtr<FJsonValue>>* On = nullptr; TArray<FString> Want;
			if (Root->TryGetObjectField(TEXT("features"), F) && (*F)->TryGetArrayField(TEXT("enabled"), On)) for (const TSharedPtr<FJsonValue>& V : *On) { FString Id; if (V && V->TryGetString(Id)) { Id.RemoveFromStart(TEXT("minecraft:")); if (Id != TEXT("vanilla")) Want.AddUnique(Id); } }
			Out.Features = FString::Join(Want, TEXT(", "));
		}
		Out.bRequired = false; Out.bFixed = false; Out.bBottomPos = false; // DISCOVERED_PACK_SELECTION_CONFIG(false, TOP, false) (FolderRepositorySource.java:28)
		// Supported formats (PackFormat.PACK_CODEC fields :102-110, validated with lastPre = 81 for SERVER_DATA :63-67):
		auto IntList = [&Pack](const TCHAR* Key, TArray<int32>& Res) -> bool // false = malformed -> JsonParseException -> fallback
		{
			const TSharedPtr<FJsonValue> V = Pack->TryGetField(Key);
			if (!V.IsValid()) return true; // optional field absent
			if (V->Type != EJson::Array) return false;
			for (const TSharedPtr<FJsonValue>& Item : V->AsArray())
			{
				if (!Item.IsValid() || Item->Type != EJson::Number) return false; // NON_NEGATIVE_INT (:26)
				Res.Add(FMath::RoundToInt(Item->AsNumber()));
			}
			return true;
		};
		TArray<int32> MinF, MaxF, Sup;
		bool bBad = !IntList(TEXT("min_format"), MinF) || !IntList(TEXT("max_format"), MaxF) || !IntList(TEXT("supported_formats"), Sup);
		const TSharedPtr<FJsonValue> PfV = Pack->TryGetField(TEXT("pack_format"));
		const bool bHasPf = PfV.IsValid(); // hasPackFormatField (:241,279)
		int32 Pf = 0;
		if (bHasPf) { if (PfV->Type != EJson::Number) bBad = true; else Pf = FMath::RoundToInt(PfV->AsNumber()); } // Codec.INT (:106)
		int32 LoMaj = INT_MAX, LoMin = 0, HiMaj = INT_MAX, HiMin = 0; // the validated range; broken -> the fallback range (MAX,0] (PackMetadataSection.java:14)
		if (!bBad)
		{
			if ((MinF.Num() > 0) != (MaxF.Num() > 0)) bBad = true;               // min XOR max -> error (PackFormat.java:141-142)
			else if (MinF.Num() > 0) // validateNewFormat (:147-148,163-265); both lists are present here (the XOR check above)
			{
				LoMin = MinF.Num() > 1 ? MinF[1] : 0;                         // of(first, 0), BOTTOM_CODEC (:22,28)
					HiMin = MaxF.Num() > 1 ? MaxF[1] : INT_MAX;                   // of(first, Integer.MAX_VALUE), TOP_CODEC (:23,28)
					LoMaj = MinF[0]; HiMaj = MaxF[0];
					if (LoMaj > HiMaj || (LoMaj == HiMaj && LoMin > HiMin)) bBad = true; // min > max (:168-170)
					else if (LoMaj > LastPre) // majorMin > lastPre (:172-191)
					{
						if (Sup.Num() > 0) bBad = true;                           // supported_formats deprecated from 82 on (:173-184)
						else if (bHasPf && (Pf < LoMaj || Pf > HiMaj || Pf < 15)) bBad = true; // validatePackFormatForRange (:186-191,304-313)
					}
					else // majorMin <= 81 (:192-262)
					{
						if (Sup.Num() != 2 || Sup[0] != LoMaj) bBad = true;       // supported_formats [a,b] required, min must match (:193-226)
						else if (Sup[1] != HiMaj && Sup[1] != LastPre) bBad = true;    // max must match max_format or lastPre (:228-239)
						else if (bHasPf && (Pf < LoMaj || Pf > HiMaj || Pf < 15)) bBad = true; // pack_format required and in range (:241-261,304-313)
					}
					if (bBad) { LoMaj = HiMaj = INT_MAX; LoMin = HiMin = 0; }
			}
			else if (Sup.Num() > 0) // validateOldFormat (:149-150,267-302)
			{
				if (Sup.Num() != 2 || Sup[1] > LastPre) bBad = true;                   // InclusiveRange [a,b], max > lastPre -> error (:270-277)
				else if (bHasPf && (Pf < Sup[0] || Pf > Sup[1] || Pf < 15)) bBad = true; // (:279-299,304-313)
				else { LoMaj = Sup[0]; HiMaj = Sup[1]; }                          // range [of(min), of(max)] with minor 0 (:301, PackFormat.of :83-85)
				if (bBad) { LoMaj = HiMaj = INT_MAX; LoMin = HiMin = 0; }
			}
			else if (bHasPf) // pack_format only (:151-157)
			{
				if (Pf > LastPre) bBad = true;                                         // newer than lastPre without min/max -> error (:153-156)
				else { LoMaj = HiMaj = Pf; }                                      // range [of(f), of(f)] (:157)
				if (bBad) { LoMaj = HiMaj = INT_MAX; LoMin = HiMin = 0; }
			}
			else bBad = true;                                                     // no format information (:158-159)
		}
		// PackCompatibility.forVersion (PackCompatibility.java:27-35) against the current data pack version 129.0 (DetectedVersion.java:28).
		if (LoMaj == INT_MAX) Out.Compatibility = FMCPackScreen::CompatUnknown;   // min major == Integer.MAX_VALUE -> UNKNOWN (:28-29)
		else if (HiMaj < Current) Out.Compatibility = FMCPackScreen::CompatOlder;     // max < current -> TOO_OLD (:30-31); HiMin >= 0 never flips the compare
		else if (Current < LoMaj || (LoMaj == Current && 0 < LoMin)) Out.Compatibility = FMCPackScreen::CompatNewer; // current < min -> TOO_NEW (:33)
		else Out.Compatibility = FMCPackScreen::CompatCompatible;
		return true;
	}
}

// Q344: one built-in datapack row (ServerPacksSource.java:31-35): required/fixed false, description greyed (TSL:124) and decorated with its source (PackSource.java:10-11,33-36).
FMCPackScreen::FPack MCPack_DataBuiltIn(const FString& Id, const FMCRichText& Title, const FString& DescText, bool bFeature, bool bBottom)
{
	FMCPackScreen::FPack P;
	P.Id = Id;
	P.Title = Title; // getPackTitle: vanilla translatable name (ServerPacksSource.java:32) / FEATURE literal id (:57-59)
	P.Description = MCPlainText(DescText); // dataPack.vanilla.description (:24-26) / dataPack.<id>.description (Main.java:167,175,181)
	for (FMCTextRun& R : P.Description) { R.bHasColor = true; R.Color = -8355712; } // MultiLineTextWidget 0xFF808080 (TSL:124)
	P.Description = DecorateWithSource(P.Description, bFeature ? TEXT("pack.source.feature") : TEXT("pack.source.builtin")); // PackSource.java:10-11
	P.bBottomPos = bBottom; // Position: vanilla BOTTOM (ServerPacksSource.java:34), FEATURE TOP (:35)
	P.Compatibility = FMCPackScreen::CompatCompatible;
	return P;
}

// Q350: list a folder's packs (FolderRepositorySource.discoverPacks FolderRepositorySource.java:66-85, PackDetector.java:36-41):
// sub-folders with a regular pack.mcmeta and regular files ending ".zip"; anything else is ignored (FolderRepositorySource.java:75-77).
void MCPack_ListDataFolder(const FString& Dir, TArray<FMCPackScreen::FPack>& Out, bool bClient)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	if (!PF.DirectoryExists(*Dir)) return; // Java creates the folder first (FolderRepositorySource.java:48)
	PF.IterateDirectory(*Dir, [&PF, &Out, bClient](const TCHAR* Name, bool bIsDirectory) // IterateDirectory hands over the whole path (MCMainMenu.cpp:166)
	{
		const FString PackName = FPaths::GetCleanFilename(Name); // name = the entry name (FolderRepositorySource.java:41-43,62)
		FString MetaText;
		if (bIsDirectory)
		{
			const FString MetaPath = FString(Name) / TEXT("pack.mcmeta"); // a directory pack needs a regular pack.mcmeta (PackDetector.java:36-38)
			if (!PF.FileExists(*MetaPath) || !FFileHelper::LoadFileToString(MetaText, *MetaPath)) return true; // unreadable: ignored like Java's IOException (:78-82)
		}
		else if (PackName.EndsWith(TEXT(".zip"))) // a regular file ending ".zip" is a zip pack (PackDetector.java:40)
		{
			struct FSeen { FDateTime Time; int64 Size = -1; FString Meta; }; static TMap<FString, FSeen> Seen; // read a zip again only when it changed: the list is made every second
			FSeen& Known = Seen.FindOrAdd(Name); const FDateTime Time = PF.GetTimeStamp(Name); const int64 Size = PF.FileSize(Name);
			if (Known.Size != Size || Known.Time != Time)
			{
			Known.Size = Size; Known.Time = Time; Known.Meta.Reset();
			TArray<uint8> Zip;
			if (!PF.FileExists(Name) || !FFileHelper::LoadFileToArray(Zip, Name)) return true; // Name is already a const TCHAR* (IterateDirectory callback)
			TArray<uint8> Meta;
			if (!MCPack_ZipRead(Zip, TEXT("pack.mcmeta"), Meta)) return true; // the metadata sits at the zip root (FilePackResources)
			const FUTF8ToTCHAR Conv(reinterpret_cast<const char*>(Meta.GetData()), Meta.Num());
			Known.Meta = FString::ConstructFromPtrSize(Conv.Get(), Conv.Length()); // FString(ptr, n) does not take a length (MCServerPinger.cpp:246-248)
			}
			if (Known.Meta.IsEmpty()) return true; // no readable pack.mcmeta in it
			MetaText = Known.Meta;
		}
		else return true; // non-pack entry, ignored (FolderRepositorySource.java:75-77)
		FMCPackScreen::FPack P;
		if (bClient ? MCPack_MakeDiscovered(PackName, MetaText, P, 64, 104) : MCPack_MakeDiscovered(PackName, MetaText, P)) { if (bClient) P.IconPath = TEXT("pack:") + FString(Name); Out.Add(P); } // a skipped pack simply does not show (FolderRepositorySource.java:51-54)
		return true;
	});
}

// Open (PackSelectionScreen.java:109-126 init + ClientPackSource.java:30-43): vanilla selected at the bottom, required and fixed; programmer_art and high_contrast available at the top.
void FMCPackScreen::Open()
{
	Selected.Reset(); Available.Reset();
	// vanilla: VANILLA_SELECTION_CONFIG(true, Position.BOTTOM, false) (ClientPackSource.java:42), description resourcePack.vanilla.description (:31-33).
	FPack Vanilla = MakeBuiltIn(TEXT("vanilla"), TEXT("resourcePack.vanilla.name"), MCLang(TEXT("resourcePack.vanilla.description")));
	Vanilla.bRequired = true; Vanilla.bFixed = false; Vanilla.bBottomPos = true; // PackSelectionConfig(true, Position.BOTTOM, false) (:42): required, not fixed, BOTTOM
	Selected.Add(Vanilla);
	// Built-in pack descriptions come from each pack's pack.mcmeta in the vanilla jar (ClientPackSource.java:87-89 createBuiltinPack reads the metadata).
	Available.Add(MakeBuiltIn(TEXT("programmer_art"), TEXT("resourcePack.programmer_art.name"), TEXT("The classic look of Minecraft")));
	Available.Add(MakeBuiltIn(TEXT("high_contrast"), TEXT("resourcePack.high_contrast.name"), TEXT("Enhances the UI contrast of Minecraft")));
	for (FPack& P : Available) P.IconPath = TEXT("pack:") + FPaths::ProjectContentDir() / TEXT("MCUnreal/ResourcePacks") / P.Id + TEXT(".zip");
	PackDir = FPaths::ProjectSavedDir() / TEXT("resourcepacks"); bClientRepo = true; bConfirm = bAlert = bNotice = false; Seen.Reset(); NextPollMs = 0; const FString Dir = PackDir; IFileManager::Get().MakeDirectory(*Dir, true); TArray<FPack> Found; MCPack_ListDataFolder(Dir, Found, true); Found.Sort([](const FPack& A, const FPack& B) { return A.Id < B.Id; }); // PackRepository.discoverAvailable is a TreeMap
	Available.Append(MoveTemp(Found)); Search.Value.Reset(); AvailScroll = SelScroll = 0; FocusList = 1; FocusIdx = -1;
}

// Q344 data pack variant: the repository's lists (CreateWorldScreen.java:425-439 openDataPackSelectionScreen), title Component.translatable("dataPack.title") (:435).
void FMCPackScreen::Open(const TArray<FPack>& InAvailable, const TArray<FPack>& InSelected)
{
	Available = InAvailable; Selected = InSelected; bClientRepo = bConfirm = bAlert = bNotice = false; // the caller sets PackDir
	Title = MCPlainText(MCLang(TEXT("dataPack.title")));
	Search.Value.Reset(); AvailScroll = SelScroll = 0; FocusList = 1; FocusIdx = -1; // setInitialFocus(selected list) (PackSelectionScreen.java:128-135)
}

// move (PackSelectionModel.java:179-185): remove at currentPos, add at currentPos + direction; onListChanged repopulates the lists.
void FMCPackScreen::MoveEntry(int32 ListIdx, int32 Idx, int32 Dir)
{
	TArray<FPack>& Packs = ListMut(ListIdx);
	if (!Packs.IsValidIndex(Idx)) return;
	const FPack P = Packs[Idx];
	Packs.RemoveAt(Idx);
	Packs.Insert(P, FMath::Clamp(Idx + Dir, 0, Packs.Num()));
}

void FMCPackScreen::Layout(int32 NewGuiW, int32 NewGuiH)
{
	GuiW = NewGuiW; GuiH = NewGuiH;
	// search EditBox at (width/2 - 100, 30) 200x15: header rows 4 + 9 + 4 + 9 + 4 (PackSelectionScreen.java:110-115), SEARCH_BOX_HEIGHT 15 (:66)
	Search.X = (GuiW - 200) / 2; Search.Y = 30; Search.W = 200; Search.H = 15;
	Search.Hint = MCLang(TEXT("gui.packSelection.search")); // :63,116
	SetScroll(0, AvailScroll); SetScroll(1, SelScroll);     // refreshScrollAmount (AbstractSelectionList.java:190)
}

bool FMCPackScreen::MatchesFilter(const FPack& P) const
{
	const FString V = Search.Value;
	if (V.IsEmpty()) return true; // value.isBlank() (PackSelectionScreen.java:155)
	const FString LV = V.ToLower();
	if (P.Id.ToLower().Contains(LV)) return true;                        // :156
	if (MCTextString(P.Title).ToLower().Contains(LV)) return true;       // :157
	return MCTextString(P.Description).ToLower().Contains(LV);           // :158
}

// Files dragged from the desktop onto the window (MouseHandler.onDrop -> Screen.onFilesDrop). The leaf lies over the whole viewport but takes part in
// hit tests only while such a drag is going on, so it is never in the way of the mouse.
static FMCPackScreen* GMCPackDropTo = nullptr; static uint64 GMCPackDropFrame = 0; // the pack screen drawn last; all of them are globals
class SMCPackDropLeaf : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMCPackDropLeaf) {} SLATE_END_ARGS()
	void Construct(const FArguments&) { SetVisibility(TAttribute<EVisibility>::CreateLambda([] { return Taking() ? EVisibility::Visible : EVisibility::HitTestInvisible; })); }
	static bool Taking() { if (!GMCPackDropTo || GFrameCounter - GMCPackDropFrame > 5 || !FSlateApplication::IsInitialized()) return false; const TSharedPtr<FDragDropOperation> D = FSlateApplication::Get().GetDragDroppingContent(); return D.IsValid() && D->IsOfType<FExternalDragOperation>() && StaticCastSharedPtr<FExternalDragOperation>(D)->HasFiles(); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 Layer, const FWidgetStyle&, bool) const override { return Layer; }
	virtual FReply OnDragOver(const FGeometry&, const FDragDropEvent&) override { return Taking() ? FReply::Handled() : FReply::Unhandled(); }
	virtual FReply OnDrop(const FGeometry&, const FDragDropEvent& E) override
	{
		const TSharedPtr<FExternalDragOperation> D = E.GetOperationAs<FExternalDragOperation>(); if (!D.IsValid() || !D->HasFiles() || !GMCPackDropTo) return FReply::Unhandled();
		GMCPackDropTo->DropFiles(D->GetFiles()); return FReply::Handled();
	}
};

void FMCPackScreen::Poll(double NowMs)
{
	GMCPackDropTo = this; GMCPackDropFrame = GFrameCounter;
	static TWeakObjectPtr<UGameViewportClient> On; // Draw runs inside a paint, where the widget tree must stay as it is: the leaf is added by the ticker
	if (GEngine && GEngine->GameViewport && On.Get() != GEngine->GameViewport.Get())
	{
		On = GEngine->GameViewport.Get(); FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { if (UGameViewportClient* V = On.Get()) V->AddViewportWidgetContent(SNew(SMCPackDropLeaf), 9000); return false; }));
	}
	if (!bClientRepo || PackDir.IsEmpty() || NowMs < NextPollMs) return;
	NextPollMs = NowMs + 1000.0; // RELOAD_COOLDOWN 20 ticks (PackSelectionScreen.java:69, :176-192)
	FString Now; IFileManager::Get().IterateDirectoryStat(*PackDir, [&Now](const TCHAR* Name, const FFileStatData& St) { Now += FString::Printf(TEXT("%s|%lld|%lld\n"), Name, St.FileSize, St.ModificationTime.GetTicks()); return true; });
	Now += TEXT("."); const bool bChanged = !Seen.IsEmpty() && Now != Seen; Seen = MoveTemp(Now); if (bChanged) Reload();
}

void FMCPackScreen::Reload()
{
	if (!bClientRepo) return;
	FMCPackScreen Fresh; Fresh.Open(); TArray<FPack> All = MoveTemp(Fresh.Selected); All.Append(MoveTemp(Fresh.Available)); // repository.reload
	const FString Focus = List(FocusList).IsValidIndex(FocusIdx) ? List(FocusList)[FocusIdx].Id : FString();
	TArray<FPack> Sel; for (const FPack& P : Selected) if (const FPack* N = All.FindByPredicate([&P](const FPack& Q) { return Q.Id == P.Id; })) Sel.Add(*N); // selected.retainAll(available)
	All.RemoveAll([&Sel](const FPack& P) { return Sel.ContainsByPredicate([&P](const FPack& Q) { return Q.Id == P.Id; }); });
	Selected = MoveTemp(Sel); Available = MoveTemp(All); FocusIdx = Focus.IsEmpty() ? -1 : List(FocusList).IndexOfByPredicate([&Focus](const FPack& P) { return P.Id == Focus; });
}

bool FMCPackScreen::Escape()
{
	if (bConfirm) { bConfirm = false; return true; } // ConfirmScreen: escape = no
	if (bAlert) { bAlert = false; return true; }
	if (bNotice) { bNotice = false; return true; } // onClose (NoticeWithLinkScreen.java:78-80)
	return false;
}

void FMCPackScreen::SelectAt(int32 Idx)
{
	if (!Available.IsValidIndex(Idx)) return;
	const auto Select = [this](const FString& Id) { const int32 At = Available.IndexOfByPredicate([&Id](const FPack& P) { return P.Id == Id; }); if (At == INDEX_NONE) return; const FPack P = Available[At]; Available.RemoveAt(At); InsertByPosition(Selected, P, true); FocusIdx = -1; }; // toggleSelection (PM:164-170)
	const FString Id = Available[Idx].Id; const int32 C = Available[Idx].Compatibility; if (C == CompatCompatible) { Select(Id); return; }
	Confirm = FMCConfirmScreen(); Confirm.Open(GuiW, GuiH); Confirm.Title = MCPlainText(MCLang(TEXT("pack.incompatible.confirm.title")));
	Confirm.Message = MCPlainText(MCLang(C == CompatNewer ? TEXT("pack.incompatible.confirm.new") : C == CompatOlder ? TEXT("pack.incompatible.confirm.old") : TEXT("pack.incompatible.confirm.unknown"))); // PackCompatibility.getConfirmation
	Confirm.Callback = [this, Select, Id](bool bYes) { bConfirm = false; if (bYes) Select(Id); }; bConfirm = true;
}

// DirectoryValidator.validateAndResolveLink (:27-50) and validateKnownDirectory (:80-111): a symbolic link or another reparse point, for a folder pack anywhere in it. The list of allowed targets (allowed_symlinks.txt) does not exist here.
static bool MCPack_HasLink(const FString& Path)
{
#if PLATFORM_WINDOWS
	const auto IsLink = [](const TCHAR* P) { const DWORD A = ::GetFileAttributesW(*FPaths::ConvertRelativePathToFull(P)); return A != INVALID_FILE_ATTRIBUTES && (A & FILE_ATTRIBUTE_REPARSE_POINT) != 0; };
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); if (IsLink(*Path)) return true; if (!PF.FileExists(*(Path / TEXT("pack.mcmeta")))) return false;
	bool bFound = false; TArray<FString> Todo{ Path }; while (Todo.Num() && !bFound) { const FString D = Todo.Pop(); PF.IterateDirectory(*D, [&](const TCHAR* N, bool bDir) { if (IsLink(N)) { bFound = true; return false; } if (bDir) Todo.Add(N); return true; }); } // links are not followed
	return bFound;
#else
	return false;
#endif
}

void FMCPackScreen::DropFiles(const TArray<FString>& Files)
{
	if (bConfirm || bAlert || bNotice || !Files.Num() || PackDir.IsEmpty()) return; // another screen is open: Screen.onFilesDrop does nothing
	const auto Names = [](const TArray<FString>& F) { FString S; for (const FString& P : F) S += (S.IsEmpty() ? TEXT("") : TEXT(", ")) + FPaths::GetCleanFilename(P); return S; };
	Confirm = FMCConfirmScreen(); Confirm.Open(GuiW, GuiH); Confirm.Title = MCPlainText(MCLang(TEXT("pack.dropConfirm"))); Confirm.Message = MCPlainText(Names(Files));
	Confirm.Callback = [this, Names, Files](bool bYes)
	{
		bConfirm = false; if (!bYes) return;
		IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); TArray<FString> Packs, Left; bool bFailed = false;
		for (FString F : Files) { FPaths::NormalizeFilename(F); while (F.Len() > 3 && F.EndsWith(TEXT("/"))) F.LeftChopInline(1); const bool bPack = PF.DirectoryExists(*F) ? PF.FileExists(*(F / TEXT("pack.mcmeta"))) : PF.FileExists(*F) && F.EndsWith(TEXT(".zip"), ESearchCase::CaseSensitive); 
			if (MCPack_HasLink(F)) // ContentValidationException: nothing is copied (PackSelectionScreen.java:276-279)
			{
				Notice = FMCNoticeWithLinkScreen(); FMCRichText T = MCPlainText(MCLang(TEXT("symlink_warning.title.pack"))); for (FMCTextRun& R : T) R.bBold = true; // createPackSymlinkWarningScreen (NoticeWithLinkScreen.java:40-42)
				Notice.Open(GuiW, GuiH, T, MCPlainText(MCLang(TEXT("symlink_warning.message.pack")).Replace(TEXT("%s"), MCLinks::SymlinkHelp, ESearchCase::CaseSensitive)), MCLinks::SymlinkHelp);
				Notice.OnOpen = [] { FPlatformProcess::LaunchURL(MCLinks::SymlinkHelp, nullptr, nullptr); }; Notice.OnBack = [this] { bNotice = false; }; bNotice = true; return;
			}
			(bPack ? Packs : Left).Add(F);
		} // PackDetector.java:19-44
		const auto Copy = [&PF, &bFailed](const FString& From, const FString& To) // Files.copy: a file that is there already stays as it is and counts as a failure
		{
			if (PF.FileExists(*To) || PF.DirectoryExists(*To) || !PF.CopyFile(*To, *From)) { bFailed = true; UE_LOG(LogMCUnreal, Warning, TEXT("Failed to copy pack file from %s to %s"), *From, *To); }
		};
		PF.CreateDirectoryTree(*PackDir);
		for (const FString& P : Packs) // copyPacks (PackSelectionScreen.java:224-244)
		{
			const FString To = PackDir / FPaths::GetCleanFilename(P); if (!PF.DirectoryExists(*P)) { Copy(P, To); continue; }
			if (FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(To), FPaths::ConvertRelativePathToFull(P)) ) { bFailed = true; continue; } // a folder dropped into itself
			if (PF.DirectoryExists(*To) || !PF.CreateDirectory(*To)) bFailed = true;
			TArray<FString> Dirs, Inner; PF.IterateDirectoryRecursively(*P, [&Dirs, &Inner](const TCHAR* Name, bool bDir) { (bDir ? Dirs : Inner).Add(Name); return true; });
			for (const FString& D : Dirs) PF.CreateDirectoryTree(*(To / D.RightChop(P.Len() + 1))); for (const FString& F : Inner) Copy(F, To / F.RightChop(P.Len() + 1));
		}
		if (bFailed) GMCHud.Toasts.AddSystemToast(MCToastId::PackCopyFailure, MCPlainText(MCLang(TEXT("pack.copyFailure"))), MCPlainText(PackDir), -1.0); // SystemToast.onPackCopyFailure
		if (Packs.Num()) Reload();
		if (Left.Num()) { Alert = FMCAlertScreen(); Alert.Open(GuiW, GuiH); Alert.Title = MCPlainText(MCLang(TEXT("pack.dropRejected.title"))); Alert.Message = MCPlainText(MCLang(TEXT("pack.dropRejected.message")).Replace(TEXT("%s"), *Names(Left), ESearchCase::CaseSensitive)); Alert.Callback = Alert.OnClose = [this] { bAlert = false; }; bAlert = true; }
	};
	bConfirm = true;
}

void FMCPackScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	LastMx = Mx; LastMy = My; Poll(NowMs);
	if (bConfirm || bAlert || bNotice)
	{
		const int32 At = L.Ops.Num(); if (bConfirm) { Confirm.GuiW = GuiW; Confirm.GuiH = GuiH; Confirm.Draw(L, Mx, My, NowMs); } else if (bNotice) { Notice.GuiW = GuiW; Notice.GuiH = GuiH; Notice.Draw(L, Mx, My, NowMs); } else { Alert.GuiW = GuiW; Alert.GuiH = GuiH; Alert.Draw(L, Mx, My, NowMs); }
		int32 N = At; while (N < L.Ops.Num() && L.Ops[N].Kind != FMCGuiOp::EKind::Texture) ++N; if (N < L.Ops.Num()) L.Ops.RemoveAt(At, N - At + 1); return; // its menu background: the caller has drawn one
	}
	Layout(GuiW, GuiH); // repositionElements is called every frame in Java (Screen.java revalidate)
	// Header: title StringWidget and DRAG_AND_DROP centred (PackSelectionScreen.java:111-114); the vertical layout (9 + 4 + 9 + 4 + 15 = 41 high) is centred in the 49px header, so it starts at y = (49 - 41)/2 = 4.
	const FMCRichText TitleText = Title.Num() ? Title : MCPlainText(MCLang(TEXT("resourcePack.title")));
	L.Centered(TitleText, GuiW / 2.0, 4, -1);
	FMCRichText Drop; FMCTextRun DR; DR.Text = MCLang(TEXT("pack.dropInfo")); DR.bHasColor = true; DR.Color = -5592406; Drop.Add(DR); // DRAG_AND_DROP withStyle(GRAY) (PackSelectionScreen.java:67,114)
	L.Centered(Drop, GuiW / 2.0, 17, -1);
	Search.bFocused = true; // setInitialFocus(search) (PackSelectionScreen.java:128-135)
	Search.Draw(L, NowMs);
	const int32 Bottom = ListY() + ListH();
	for (int32 LIdx = 0; LIdx < 2; ++LIdx)
	{
		const int32 LX = ListX(LIdx), RW = 196 - (MaxScroll(LIdx) > 0 ? 6 : 0); // getRowWidth = width - 4 (TSL:46-48), minus scrollbarWidth when scrollable (Entry.getWidth TSL:77-80)
		L.Clip(LX, ListY(), LX + 200, Bottom);
		// HeaderEntry (TSL:60-63,85-108): underlined bold title centred at contentYMiddle - 9/2.
		const int32 HY = RowTop(LIdx, 0), HCX = LX + 2, HCW = RW;
		FMCRichText Hdr; FMCTextRun HR;
		HR.Text = MCLang(LIdx == 0 ? TEXT("pack.available.title") : TEXT("pack.selected.title")); // AVAILABLE_TITLE / SELECTED_TITLE (PS:60-61)
		HR.bBold = true; HR.bUnderlined = true; // withStyle(UNDERLINE, BOLD) (TSL:62)
		Hdr.Add(HR);
		L.Centered(Hdr, HCX + HCW / 2.0, (HY + 2) + 13 / 2 - 9 / 2, -1); // getContentYMiddle - 9/2 (TSL:96), contentY = entryY + 2
		const TArray<FPack>& Packs = List(LIdx);
		for (int32 Idx = 0; Idx < Packs.Num(); ++Idx)
		{
			const FPack& P = Packs[Idx];
			if (!MatchesFilter(P)) continue; // filterEntries removes non-matching entries from the list (PS:152-160)
			const int32 EY = RowTop(LIdx, Idx + 1), CX = LX + 2, CY = EY + 2; // getContentX/getContentY (AbstractSelectionList.java:474-475, getRowLeft :119)
			const int32 CR = CX + RW, CB = CY + 36; // getContentRight / getContentBottom
			const bool bCompat = P.Compatibility == CompatCompatible;
			if (!bCompat) L.Fill(CX - 1, CY - 1, CR + 1, CB + 1, -8978432); // incompatible background (TSL:135-142)
			L.Texture(P.IconPath.IsEmpty() ? TEXT("textures/misc/unknown_pack.png") : *P.IconPath, CX, CY, 0, 0, 32, 32, 32, 32); // icon blit 32x32 (TSL:144; DEFAULT_ICON PS:70-72)
			const bool bHovered = Mx >= CX && My >= CY && Mx < CR && My < CB;
			const bool bFocusedEntry = FocusList == LIdx && FocusIdx == Idx;
			const bool bShowOverlay = !(P.bFixed && P.bRequired); // showHoverOverlay (TSL:262-264)
			if (bShowOverlay && (bHovered || bFocusedEntry))
			{
				L.Fill(CX, CY, CX + 32, CY + 32, -1601138544); // hover fill over the icon (TSL:153-154)
				const int32 RelX = Mx - CX, RelY = My - CY;
				const bool bCanSelect = LIdx == 0;                    // canSelect = !isSelected (PM:100-102)
				const bool bCanUnselect = LIdx == 1 && !P.bRequired;  // canUnselect (PM:104-106)
				const bool bCanUp = Idx > 0 && !Packs[Idx - 1].bFixed;    // canMoveUp (PM:187-192)
				const bool bCanDown = Idx < Packs.Num() - 1 && !Packs[Idx + 1].bFixed; // canMoveDown (PM:199-204)
				if (bCanSelect)
				{
					const bool bOver = RelX >= 0 && RelX < 32 && RelY >= 0 && RelY < 32; // mouseOverIcon (SelectableEntry.java:4-6)
					L.Sprite(bOver ? TEXT("transferable_list/select_highlighted") : TEXT("transferable_list/select"), CX, CY, 32, 32); // TSL:162-168
				}
				else
				{
					if (bCanUnselect)
					{
						const bool bOver = RelX >= 0 && RelX < 16 && RelY >= 0 && RelY < 32; // mouseOverLeftHalf (SelectableEntry.java:8-10)
						L.Sprite(bOver ? TEXT("transferable_list/unselect_highlighted") : TEXT("transferable_list/unselect"), CX, CY, 32, 32); // TSL:170-177
					}
					if (bCanUp)
					{
						const bool bOver = RelX >= 16 && RelX < 32 && RelY >= 0 && RelY < 16; // mouseOverTopRightQuarter (SelectableEntry.java:16-18)
						L.Sprite(bOver ? TEXT("transferable_list/move_up_highlighted") : TEXT("transferable_list/move_up"), CX, CY, 32, 32); // TSL:179-186
					}
					if (bCanDown)
					{
						const bool bOver = RelX >= 16 && RelX < 32 && RelY >= 16 && RelY < 32; // mouseOverBottomRightQuarter (SelectableEntry.java:20-22)
						L.Sprite(bOver ? TEXT("transferable_list/move_down_highlighted") : TEXT("transferable_list/move_down"), CX, CY, 32, 32); // TSL:188-195
					}
				}
			}
			// nameWidget at (contentX + 32 + 2, contentY + 1), maxWidth 157 - 6 when scrollable (TSL:199-201)
			FMCRichText NameT = P.Title;
			if (bShowOverlay && (bHovered || bFocusedEntry) && P.Compatibility != CompatCompatible) NameT = MCPlainText(MCLang(TEXT("pack.incompatible"))); // TSL:157-158
			L.String(NameT, CX + 34, CY + 1, -1);
			// descriptionWidget at (contentX + 32 + 2, contentY + 12), max 2 rows (TSL:124-125,202-204)
			FMCRichText DescT = P.Description;
			if (bShowOverlay && (bHovered || bFocusedEntry) && P.Compatibility != CompatCompatible) DescT = MCPlainText(MCLang(P.Compatibility == CompatNewer ? TEXT("pack.incompatible.new") : P.Compatibility == CompatOlder ? TEXT("pack.incompatible.old") : TEXT("pack.incompatible.unknown"))); // Q350: discovered packs can be UNKNOWN too (PackCompatibility.java:11,19)
			TArray<FMCRichText> DescLines;
			WrapTwoLines(L, DescT, 157 - (MaxScroll(LIdx) > 0 ? 6 : 0), DescLines);
			for (int32 Li = 0; Li < DescLines.Num(); ++Li) L.String(DescLines[Li], CX + 34, CY + 12 + 10 * Li, -8355712);
		}
		L.Unclip();
		// extractListSeparators (AbstractSelectionList.java:225-227 -> Screen.java:512-519): header at top - 2, footer at bottom, height 2.
		L.Texture(TEXT("textures/gui/header_separator.png"), LX, ListY() - 2, 0, 0, 200, 2, 32, 2);
		L.Texture(TEXT("textures/gui/footer_separator.png"), LX, Bottom, 0, 0, 200, 2, 32, 2);
		if (MaxScroll(LIdx) > 0) // extractScrollbar (AbstractScrollArea.java:115-140)
		{
			L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(LIdx), ListY(), 6, ListH());
			L.Sprite(TEXT("widget/scroller"), ScrollBarX(LIdx), ScrollBarY(LIdx), 6, ScrollerHeight(LIdx));
		}
	}
	// Footer: LinearLayout horizontal spacing 8 (PS:120-122) centred in the 33px footer (HeaderAndFooterLayout.java:34,114): 150 + 8 + 150 = 308 wide, buttons at y = GuiH - 33 + (33 - 20)/2 = GuiH - 27.
	const int32 FX = (GuiW - 308) / 2, FY = GuiH - 27;
	FMCButton BOpen;
	BOpen.Text = MCPlainText(MCLang(TEXT("pack.openFolder"))); BOpen.X = FX; BOpen.Y = FY; BOpen.W = 150; BOpen.H = 20; BOpen.Id = 1;
	BOpen.TooltipKey = TEXT("pack.folderInfo"); // Tooltip.create(DIRECTORY_BUTTON_TOOLTIP) (PS:68,121)
	BOpen.Draw(L, Mx, My, NowMs);
	FMCButton BDone;
	BDone.Text = MCPlainText(MCLang(TEXT("gui.done"))); BDone.X = FX + 158; BDone.Y = FY; BDone.W = 150; BDone.H = 20; BDone.Id = 2;
	BDone.bActive = DoneActive(); // doneButton.active (PS:207-209)
	BDone.Draw(L, Mx, My, NowMs);
}

// PackEntry.mouseClicked (TSL:208-238) plus the scrollbar grab (AbstractScrollArea.java:70-77), the search box and the footer buttons (PS:121-122).
FMCPackScreen::EAction FMCPackScreen::Click(int32 Mx, int32 My)
{
	if (bConfirm) { FMCConfirmScreen C = Confirm; if (C.Click(Mx, My)) MCUi_Click(); return EAction::None; } // a copy: the answer may open the next one
	if (bNotice) { FMCNoticeWithLinkScreen N = Notice; if (N.Click(Mx, My)) MCUi_Click(); return EAction::None; }
	if (bAlert) { FMCAlertScreen A = Alert; if (A.Click(Mx, My)) MCUi_Click(); return EAction::None; }
	const int32 Bottom = ListY() + ListH();
	for (int32 LIdx = 0; LIdx < 2; ++LIdx)
		if (MaxScroll(LIdx) > 0 && Mx >= ScrollBarX(LIdx) && Mx <= ScrollBarX(LIdx) + 6 && My >= ListY() && My < Bottom)
		{ bScrolling = true; ScrollList = LIdx; return EAction::None; } // isOverScrollbar (AbstractScrollArea.java:75-77)
	if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H) { Search.bFocused = true; Search.Click(Mx, false); return EAction::None; } // the EditBox rect (PackSelectionScreen.java:115)
	for (int32 LIdx = 0; LIdx < 2; ++LIdx)
	{
		const int32 LX = ListX(LIdx);
		if (Mx < LX || My < ListY() || Mx >= LX + 200 || My >= Bottom) continue;
		const TArray<FPack>& Packs = List(LIdx);
		FocusList = LIdx; FocusIdx = -1; // setFocused (TSL:68-71)
		for (int32 Idx = 0; Idx < Packs.Num(); ++Idx)
		{
			if (!MatchesFilter(Packs[Idx])) continue;
			const int32 CY = RowTop(LIdx, Idx + 1) + 2, CX = LX + 2;
			if (My < CY || My >= CY + 36) continue;
			FocusIdx = Idx;
			const FPack& P = Packs[Idx];
			if (!(P.bFixed && P.bRequired)) // showHoverOverlay (TSL:210,262-264)
			{
				const int32 RelX = Mx - CX, RelY = My - CY;
				const bool bCanSelect = LIdx == 0, bCanUnselect = LIdx == 1 && !P.bRequired;
				const bool bCanUp = Idx > 0 && !Packs[Idx - 1].bFixed, bCanDown = Idx < Packs.Num() - 1 && !Packs[Idx + 1].bFixed;
				if (bCanSelect && RelX >= 0 && RelX < 32 && RelY >= 0 && RelY < 32) // mouseOverIcon -> handlePackSelection (TSL:213-216,286-298)
				{
					SelectAt(Idx); return EAction::None;
				}
				if (bCanUnselect && RelX >= 0 && RelX < 16 && RelY >= 0 && RelY < 32) // mouseOverLeftHalf -> unselect (TSL:218-221)
				{
					TArray<FPack>& From = ListMut(1), &To = ListMut(0);
					const FPack Pack = From[Idx];
					From.RemoveAt(Idx);
					InsertByPosition(To, Pack, false);
					return EAction::None;
				}
				if (bCanUp && RelX >= 16 && RelX < 32 && RelY >= 0 && RelY < 16) { MoveEntry(LIdx, Idx, -1); return EAction::None; } // moveUp (TSL:223-226, PM:179-185,194-197)
				if (bCanDown && RelX >= 16 && RelX < 32 && RelY >= 16 && RelY < 32) { MoveEntry(LIdx, Idx, 1); return EAction::None; } // moveDown (TSL:228-231)
			}
			return EAction::None; // consumed either way (TSL:234)
		}
		return EAction::None;
	}
	const int32 FX = (GuiW - 308) / 2, FY = GuiH - 27;
	if (Mx >= FX && My >= FY && Mx < FX + 150 && My < FY + 20) { MCUi_Mark(); if (OnOpenFolder) OnOpenFolder(); return EAction::OpenFolder; } // PS:121
	if (Mx >= FX + 158 && My >= FY && Mx < FX + 308 && My < FY + 20 && DoneActive())
	{
		MCUi_Mark();
		TArray<FString> Ids;
		for (const FPack& P : Selected) Ids.Add(P.Id); // commit -> selected ids (PM:52-59)
		if (OnDone) OnDone(Ids);
		return EAction::Done;
	}
	return EAction::None;
}

void FMCPackScreen::Wheel(double ScrollY)
{
	// mouseScrolled scrolls the list under the cursor by the wheel amount (AbstractScrollArea.java:30-36)
	if (bConfirm || bAlert || bNotice) return;
	for (int32 I = 0; I < 2; ++I) if (LastMx >= ListX(I) && LastMx < ListX(I) + 200 && LastMy >= ListY() && LastMy < ListY() + ListH() && MaxScroll(I) > 0) SetScroll(I, Scroll(I) - ScrollY * 18.0); // getChildAt (ContainerEventHandler.java:79-81)
}

// mouseDragged on the scroll bar (AbstractScrollArea.java:38-55).
void FMCPackScreen::Drag(int32 Mx, int32 My, double dY)
{
	if (!bScrolling) return;
	const int32 Bottom = ListY() + ListH();
	if (My < ListY()) SetScroll(ScrollList, 0.0);                            // (:40-41)
	else if (My > Bottom) SetScroll(ScrollList, (double)MaxScroll(ScrollList)); // (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll(ScrollList));      // Math.max(1, maxScrollAmount) (:45)
		SetScroll(ScrollList, Scroll(ScrollList) + dY * Max / (double)FMath::Max(1, ListH() - ScrollerHeight(ScrollList))); // (:46-48)
	}
}

void FMCPackScreen::Release() { bScrolling = false; } // onRelease (AbstractScrollArea.java:58-60)

// PackEntry.keyPressed (TSL:240-260): confirmation selects/unselects, shift+arrows move, plain arrows walk the list (AbstractSelectionList.java:316-347). Vk = 40 Enter, 82 Up, 81 Down, 1073741906/1073741905 arrow Up/Down.
void FMCPackScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (bConfirm || bAlert || bNotice)
	{
		if (Vk == 41) { Escape(); return; } const int32 Code = Vk == 82 ? 1073741906 : Vk == 81 ? 1073741905 : Vk;
		if (bConfirm) { FMCConfirmScreen C = Confirm; C.Key(Code, bShift); if (bConfirm) Confirm = C; } else if (bNotice) { FMCNoticeWithLinkScreen N = Notice; N.Key(Code, bShift); if (bNotice) Notice = N; } else { FMCAlertScreen A = Alert; A.Key(Code, bShift); if (bAlert) Alert = A; } return;
	}
	if (Vk == 9) { FocusList = FocusList == 0 ? 1 : 0; FocusIdx = -1; return; } // Tab moves between the two lists
	const bool bUp = Vk == 82 || Vk == 1073741906, bDown = Vk == 81 || Vk == 1073741905;
	if (bShift && (bUp || bDown)) // keyboardMoveUp/Down (TSL:247-257,274-284)
	{
		if (List(FocusList).IsValidIndex(FocusIdx)) MoveEntry(FocusList, FocusIdx, bUp ? -1 : 1);
		return;
	}
	if (Vk == 40) // isConfirmation -> keyboardSelection (TSL:241-245,266-272)
	{
		TArray<FPack>& Packs = ListMut(FocusList);
		if (!Packs.IsValidIndex(FocusIdx)) return;
		if (FocusList == 0) { SelectAt(FocusIdx); return; }
		const FPack P = Packs[FocusIdx]; if (P.bRequired) return; // canUnselect (PM:204-206)
		Packs.RemoveAt(FocusIdx);
		InsertByPosition(Available, P, true);
		FocusIdx = -1;
		return;
	}
	if (bUp || bDown) // arrow navigation between entries (AbstractSelectionList.java:316-347)
	{
		const int32 Count = List(FocusList).Num();
		if (!Count) return;
		FocusIdx = FMath::Clamp(FocusIdx + (bDown ? 1 : -1), 0, Count - 1);
		return;
	}
	Search.Key(Vk, bShift, bCtrl, Clipboard); // the search box keeps the initial focus otherwise (PS:128-135)
}

void FMCPackScreen::Char(TCHAR C) { if (!bConfirm && !bAlert && !bNotice) Search.Char(C); } // charTyped into the search box (EditBox.java:369-383)

bool MCPack_Icon(const FString& Path, TArray<uint8>& Png)
{
	if (IFileManager::Get().DirectoryExists(*Path)) return FFileHelper::LoadFileToArray(Png, *(Path / TEXT("pack.png")), FILEREAD_Silent); TArray<uint8> Zip; return FFileHelper::LoadFileToArray(Zip, *Path) && MCPack_ZipRead(Zip, TEXT("pack.png"), Png);
}

void MCPacks_Want(const FString& Id, bool bOn)
{
	TArray<FString> Ids = MCPacks_Selected(); if (Ids.Contains(Id) == bOn) return; if (bOn) { if (!Ids.Contains(TEXT("vanilla"))) Ids.Insert(TEXT("vanilla"), 0); Ids.Add(Id); } else Ids.Remove(Id);
	FString J; for (const FString& S : Ids) J += (J.IsEmpty() ? TEXT("\"") : TEXT(",\"")) + S.ReplaceCharWithEscapedChar() + TEXT("\""); GMCOptions.Strings.Add(TEXT("resourcePacks"), TEXT("[") + J + TEXT("]")); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
}
