// MCWinScreen.cpp — WinScreen.java port; see MCWinScreen.h for the layout citations.
#include "Gui/MCWinScreen.h"
#include "Gui/MCOwnLogo.h"
#include "MCUnreal.h"
#include "Dom/JsonObject.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRichText.h"
#include "Misc/FileHelper.h"
#include "World/MCBlockFx.h" // Q309: MCBlockFx::MCGui_EndPortal, the END_PORTAL pipeline background of the poem
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// SingleThreadedRandomSource (m264/net/minecraft/world/level/levelgen/SingleThreadedRandomSource.java:29-41): the
// RandomSource WinScreen.java:164 creates with seed 8124371 (createThreadLocalInstance, RandomSource.java:31-33).
struct FMCRandom
{
	uint64 Seed = 0;
	int32 Next(int32 Bits) { Seed = (Seed * 25214903917ULL + 11ULL) & 281474976710655ULL; return (int32)(Seed >> (48 - Bits)); } // setSeed/next (:29-41)
	int32 NextInt(int32 Bound) { return (int32)((int64)Bound * (int64)Next(31) >> 31); } // BitRandomSource.nextInt (:17-24); bound 4 is a power of two
};

// One styled run: Component.literal(s).withStyle(colour) as used by the credits lines (WinScreen.java:191,200,209,213).
static FMCRichText MCRun(const FString& S, int32 RGB)
{
	FMCTextRun T; T.Text = S; T.bHasColor = true; T.Color = RGB; // ChatFormatting RGB: WHITE 0xFFFFFF, YELLOW 0xFFFF55, GRAY 0xAAAAAA (ChatFormatting.java:23,22,15; values as in MCKeyBindsScreen.cpp:8, MCEnchantScreen.cpp:200)
	FMCRichText R; R.Add(T); return R;
}

// LogoRenderer.extractRenderState (LogoRenderer.java:34-42): logo at (width/2-128, heightOffset), dst 256x44 from the
// texture's artwork rows (u 0..256/256, v 0..44/64), edition at (width/2-64, heightOffset+44-7), dst 128x14 of 128x16.
static void MCDrawWinLogo(FMCGuiList& L, int32 LogoX, double LogoY, int32 Color, bool bEgg)
{
	// :38 blit(TEXTURED, showEasterEgg ? EASTER_EGG_LOGO : MINECRAFT_LOGO, logoX, heightOffset, 0, 0, 256, 44, 256, 64, colour);
	// minceraft.png is skipped by the gui atlas (build_gui_atlas.py:18), the egg (1e-4) then draws nothing.
	MCOwnLogo_Draw(L, LogoX + 128, LogoY, 4.0, Color); // our own name instead
}

bool FMCWinScreen::Open(bool bInPoem, const FString& EndPoemPath, const FString& CreditsPath, const FString& PostCreditsPath, const FString& PlayerName)
{
	bPoem = bInPoem;
	bFinished = false;                          // init() (:131-147) only runs on a fresh screen; Open is that fresh start
	UnmodifiedScrollSpeed = bPoem ? 0.5F : 0.75F; // :65-69
	ScrollSpeed = UnmodifiedScrollSpeed;          // :72
	Direction = 1;                                // :71
	bLogoEgg = FMath::FRand() < 1.0E-4F;          // LogoRenderer.java:23: a fresh LogoRenderer(false) per screen, nextFloat() < 1.0E-4
	Lines.Reset(); Centered.Reset();
	if (bPoem) AddPoemFile(EndPoemPath, PlayerName); // :136-138 END_POEM_LOCATION texts/end.txt (:44)
	AddCreditsFile(CreditsPath);                       // :140 CREDITS_LOCATION texts/credits.json (:45)
	if (bPoem) AddPoemFile(PostCreditsPath, PlayerName); // :141-143 POSTCREDITS_LOCATION texts/postcredits.txt (:46)
	TotalScrollLength = Lines.Num() * 12;               // :145
	return true;
}

void FMCWinScreen::AddPoemFile(const FString& Path, const FString& UserName)
{
	TArray<FString> FileLines;
	if (!FFileHelper::LoadFileToStringArray(FileLines, *Path)) { UE_LOG(LogMCUnreal, Error, TEXT("WIN: cannot read %s"), *Path); return; } // wrapCreditsIO (:154-160) logs and carries on
	FMCRandom Rand;
	Rand.Seed = (8124371LL ^ 25214903917LL) & 281474976710655LL; // :164 RandomSource.createThreadLocalInstance(8124371L); setSeed (SingleThreadedRandomSource.java:30)
	const FString Token = TEXT("\u00A7f\u00A7k\u00A7a\u00A7b");   // :41 OBFUSCATE_TOKEN = WHITE+OBFUSCATED+GREEN+AQUA (ChatFormatting.java:23,24,18,19)
	for (const FString& Raw : FileLines)
	{
		FString Line = Raw.Replace(TEXT("PLAYERNAME"), *UserName, ESearchCase::CaseSensitive); // :168
		int32 Pos;
		while ((Pos = Line.Find(*Token, ESearchCase::CaseSensitive)) != -1)
		{
			const FString Before = Line.Left(Pos);                        // :172 substring(0, pos)
			const FString After = Line.Mid(Pos + Token.Len());             // :173 substring(pos + token.length())
			Line = Before + TEXT("\u00A7f\u00A7k") + FString(TEXT("XXXXXXXX")).Left(Rand.NextInt(4) + 3) + After; // :174 WHITE+OBFUSCATED + "XXXXXXXX".substring(0, nextInt(4)+3)
		}
		AddPoemLines(Line); // :177
		AddEmptyLine();     // :178
	}
	for (int32 i = 0; i < 8; ++i) AddEmptyLine(); // :181-183
}

void FMCWinScreen::AddCreditsFile(const FString& Path)
{
	FString Text; TSharedPtr<FJsonValue> Root;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{ UE_LOG(LogMCUnreal, Error, TEXT("WIN: cannot read %s"), *Path); return; } // wrapCreditsIO (:154-160)
	for (const TSharedPtr<FJsonValue>& SectionValue : Root->AsArray()) // :187 GsonHelper.parseArray
	{
		const TSharedPtr<FJsonObject> Section = SectionValue->AsObject(); // :188
		FString SectionName; Section->TryGetStringField(TEXT("section"), SectionName); // :189 getAsString, missing field stays empty
		const FMCRichText Heading = MCRun(TEXT("============"), 0xFFFFFF);             // :190,192 SECTION_HEADING (:39) white
		AddLine(Heading, true);                                                          // :190 centered, not narrated
		AddLine(MCRun(SectionName, 0xFFFF55), true);                                    // :191 YELLOW centered
		AddLine(Heading, true);                                                          // :192
		AddEmptyLine(); AddEmptyLine();                                                 // :193-194
		const TArray<TSharedPtr<FJsonValue>>* Disciplines = nullptr;
		if (!Section->TryGetArrayField(TEXT("disciplines"), Disciplines)) continue;      // :196
		for (const TSharedPtr<FJsonValue>& DisciplineValue : *Disciplines)
		{
			const TSharedPtr<FJsonObject> Discipline = DisciplineValue->AsObject(); // :196-198
			FString DisciplineName; Discipline->TryGetStringField(TEXT("discipline"), DisciplineName); // :198
			if (!DisciplineName.IsEmpty()) // :199 StringUtils.isNotEmpty
			{
				AddLine(MCRun(DisciplineName, 0xFFFF55), true); // :200 YELLOW centered
				AddEmptyLine(); AddEmptyLine();                 // :201-202
			}
			const TArray<TSharedPtr<FJsonValue>>* Titles = nullptr;
			if (!Discipline->TryGetArrayField(TEXT("titles"), Titles)) continue; // :205
			for (const TSharedPtr<FJsonValue>& TitleValue : *Titles)
			{
				const TSharedPtr<FJsonObject> Title = TitleValue->AsObject(); // :205-208
				FString TitleName; Title->TryGetStringField(TEXT("title"), TitleName); // :207
				AddLine(MCRun(TitleName, 0xAAAAAA), false);                     // :209 GRAY, left
				const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
				if (Title->TryGetArrayField(TEXT("names"), Names))              // :208
					for (const TSharedPtr<FJsonValue>& NameValue : *Names)
						AddLine(MCRun(TEXT("           ") + NameValue->AsString(), 0xFFFFFF), false); // :211-214 NAME_PREFIX (:40, 11 spaces) + name, WHITE, left
				AddEmptyLine(); AddEmptyLine();                                 // :216-217
			}
		}
	}
}

void FMCWinScreen::AddLine(const FMCRichText& Line, bool bCentered)
{
	Centered.Add(bCentered); // :235-237 centeredLines gets the line index when centered
	Lines.Add(Line);         // :239, :240-242
}

void FMCWinScreen::AddEmptyLine()
{
	Lines.Add(FMCRichText()); // :224 FormattedCharSequence.EMPTY
	Centered.Add(false);
}

void FMCWinScreen::AddPoemLines(const FString& Line)
{
	FMCTextRun Base; // :229 Component.literal(line) with the default style
	TArray<FMCRichText> Split;
	MCGui_Split(MCRichText_FromLegacy(Line, Base), 256, Split); // :230 font.split(component, 256), StringSplitter via MCGuiDraw.h:16
	for (const FMCRichText& Part : Split) { Lines.Add(Part); Centered.Add(false); }
}

float FMCWinScreen::CalculateScrollSpeed()
{
	// :75-79 speedupActive ? unmodified * (5.0 + speedupModifiers.size() * 15.0) * direction : unmodified * direction
	return bSpeedupActive ? UnmodifiedScrollSpeed * (5.0F + (float)SpeedupModifiers.Num() * 15.0F) * (float)Direction : UnmodifiedScrollSpeed * (float)Direction;
}

void FMCWinScreen::Tick(double PartialTicks, double Height)
{
	Scroll = FMath::Max(0.0F, Scroll + (float)(PartialTicks * (double)ScrollSpeed)); // :249 Math.max(0, scroll + partialTicks * scrollSpeed)
	const float MaxScroll = (float)(TotalScrollLength + (int32)Height + (int32)Height + 24); // :85 totalScrollLength + height + height + 24
	if (Scroll > MaxScroll) bFinished = true; // :86-88 respawn() -> onFinished (:126-128)
}

void FMCWinScreen::Key(int32 KeyCode, bool bPressed)
{
	if (bPressed)
	{
		if (KeyCode == 82) Direction = -1;                                              // :93-94 isUp (InputWithModifiers.java:38-40) -> direction = -1
		else if (KeyCode == 1073742048 || KeyCode == 1073742052) SpeedupModifiers.AddUnique(KeyCode); // :95-96 LCONTROL/RCONTROL join the set
		else if (KeyCode == 32) bSpeedupActive = true;                                  // :97-98 space -> speedupActive
	}
	else
	{
		if (KeyCode == 82) Direction = 1;                                               // :107-108 isUp released -> direction = 1
		if (KeyCode == 32) bSpeedupActive = false;                                      // :111-112
		else if (KeyCode == 1073742048 || KeyCode == 1073742052) SpeedupModifiers.RemoveSingle(KeyCode); // :113-114
	}
	ScrollSpeed = CalculateScrollSpeed(); // :101, :117
}

void FMCWinScreen::Draw(double Width, double Height, FMCGuiList& L)
{
	if (bPoem)
	{
		// :288-293 extractBackground: fill(END_PORTAL, end sky + end portal double texture, 0, 0, width, height)
		// (GuiPipeline.java:26; AbstractEndPortalRenderer.java:38-39 = textures/environment/end_sky.png +
		// textures/entity/end_portal/end_portal.png, both 256x256). Q309: the pipeline itself, computed on the CPU
		// and drawn over the whole gui (MCBlockFx::MCGui_EndPortal, World/MCBlockFx.cpp).
		MCBlockFx::MCGui_EndPortal(L, Width, Height);
	}
	else
	{
		// Screen.extractBackground (:446-456): not in-game UI (isInGameUi false, :525-527) -> blur (:469-474, option >= 1)
		// + extractMenuBackground, overridden here (:300-303): menu_background.png stretched with v = scroll * 0.5.
		L.Blur(Width, Height);
		L.Texture(TEXT("textures/gui/menu_background.png"), 0, 0, 0, (double)(Scroll * 0.5F), Width, Height, 32, 32); // :301-302
	}
	// extractVignette (:282-284): blit(VIGNETTE, credits_vignette.png, 0, 0, 0, 0, width, height, width, height) (:37).
	L.Texture(TEXT("textures/misc/credits_vignette.png"), 0, 0, 0, 0, Width, Height, Width, Height, -1);
	// :250-254: logoX = width / 2 - 128 (int), logoY = height + 50, yOffs = -scroll, pose().translate(0, yOffs).
	const int32 LogoX = (int32)(Width / 2) - 128;
	const double LogoY = Height + 50;
	const double YOffs = -(double)Scroll;
	L.OY = YOffs;
	MCDrawWinLogo(L, LogoX, LogoY, -1, bLogoEgg); // :256, LogoRenderer.java:36-37
	double YPos = LogoY + 100;                    // :257
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		if (i == Lines.Num() - 1)
		{
			const double Diff = YPos + YOffs - ((double)((int32)Height / 2) - 6); // :261-262, height / 2 is int division
			if (Diff < 0) L.OY -= Diff;                          // :263-264 pose().translate(0, -diff)
		}
		if (YPos + YOffs + 12.0 + 8.0 > 0 && YPos + YOffs < Height) // :267 yPos + yOffs + 12 + 8 > 0 && yPos + yOffs < height
		{
			const FMCRichText& Line = Lines[i];
			if (Centered[i]) L.Centered(Line, LogoX + 128, YPos, -1); // :269-270 centeredText(font, line, logoX + 128, yPos, -1)
			else L.String(Line, LogoX, YPos, -1);                     // :271-273 text(font, line, logoX, yPos, -1)
		}
		YPos += 12;                                                 // :276 yPos += 12
	}
	L.Restore(); // :279 popMatrix
}