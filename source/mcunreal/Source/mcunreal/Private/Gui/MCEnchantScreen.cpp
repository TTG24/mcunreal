#include "Gui/MCEnchantScreen.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCPortrait.h"
#include "Gui/MCTooltip.h"
#include "Math/RandomStream.h"
#include "Net/MCTagStore.h"

int32 FMCEnchantScreen::ButtonAt(int32 Left, int32 Top, double Mx, double My) const { const int32 I = FMath::FloorToInt32((My - Top - 14) / 19); return Mx >= Left + 60 && Mx < Left + 168 && I >= 0 && I < 3 ? I : -1; }
void FMCEnchantScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const
{
	static const TCHAR* const Words[] = { TEXT("ash"), TEXT("bark"), TEXT("bell"), TEXT("bone"), TEXT("candle"), TEXT("cinder"), TEXT("cloud"), TEXT("copper"), TEXT("crow"), TEXT("dawn"), TEXT("deep"), TEXT("dew"), TEXT("dream"), TEXT("dusk"), TEXT("ember"), TEXT("feather"), TEXT("fern"), TEXT("flint"), TEXT("fog"), TEXT("frost"), TEXT("glass"), TEXT("gold"), TEXT("hollow"), TEXT("honey"), TEXT("ink"), TEXT("iron"), TEXT("ivy"), TEXT("lantern"), TEXT("leaf"), TEXT("mist"), TEXT("moon"), TEXT("moss"), TEXT("night"), TEXT("oak"), TEXT("old"), TEXT("owl"), TEXT("pearl"), TEXT("quill"), TEXT("rain"), TEXT("raven"), TEXT("river"), TEXT("root"), TEXT("salt"), TEXT("shadow"), TEXT("silver"), TEXT("smoke"), TEXT("snow"), TEXT("song"), TEXT("spark"), TEXT("star"), TEXT("stone"), TEXT("storm"), TEXT("sun"), TEXT("thorn"), TEXT("tide"), TEXT("wax"), TEXT("whisper"), TEXT("wind"), TEXT("winter"), TEXT("wolf") }; // written in runes; they mean nothing
	FRandomStream Dice(Seed); const int32 Over = ButtonAt(Left, Top, MouseX, MouseY); for (int32 I = 0; I < 3; ++I)
	{
		const int32 X = Left + 60, Y = Top + 14 + 19 * I; const bool bCan = CanPress(I), bOn = Over == I; const FString Parts = TEXT("container/enchanting_table/"); L.Sprite(Parts + (!bCan ? TEXT("enchantment_slot_disabled") : bOn ? TEXT("enchantment_slot_highlighted") : TEXT("enchantment_slot")), X, Y, 108, 19); FString Said; for (int32 N = Dice.RandRange(3, 4); N--;) Said += FString(Words[Dice.RandHelper(UE_ARRAY_COUNT(Words))]) + (N ? TEXT(" ") : TEXT("")); if (!Costs[I]) continue;
		L.Sprite(Parts + FString::Printf(TEXT("level_%d%s"), I + 1, bCan ? TEXT("") : TEXT("_disabled")), X + 1, Y, 16, 16); const FMCRichText Cost = MCPlainText(LexToString(Costs[I])); const int32 Room = 86 - L.WidthOf(Cost); FMCTextRun R; R.Font = 1; R.Text = Said; while (R.Text.Len() && L.WidthOf({ R }) > Room) R.Text.LeftChopInline(1); L.String({ R }, X + 20, Y + 2, !bCan ? 0xFF342F25 : bOn ? 0xFFFFFF80 : 0xFF685E4A, false); L.String(Cost, X + 20 + Room, Y + 9, bCan ? 0xFF80FF20 : 0xFF407F10);
	}
}
void FMCEnchantScreen::Tooltip(int32 I, TFunctionRef<FString(int32 EnchantId, int32 Level)> Name, TArray<FMCRichText>& Out) const
{
	constexpr int32 White = 0xFFFFFF, Red = 0xFF5555, Grey = 0xAAAAAA; Out.Reset(); if (Clue[I] < 0 || ClueLevel[I] < 0 || Costs[I] <= 0) return; auto Ink = [](FMCRichText T, int32 C) { for (FMCTextRun& R : T) if (!R.bHasColor) { R.bHasColor = true; R.Color = C; } return T; }; auto Many = [&](const TCHAR* Key) { return I ? MCLang(*(FString(Key) + TEXT(".many")), { LexToString(I + 1) }) : MCLang(*(FString(Key) + TEXT(".one"))); };
	Out.Add(Ink(MCNarrate_Rich(TEXT("container.enchant.clue"), { Ink(MCPlainText(Name(Clue[I], ClueLevel[I])), GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), Clue[I]) ? Red : Grey) }), White)); if (bCreative) return; Out.AddDefaulted(); if (PlayerLevel < Costs[I]) { Out.Add(Ink(MCPlainText(MCLang(TEXT("container.enchant.level.requirement"), { LexToString(Costs[I]) })), Red)); return; }
	Out.Add(Ink(MCPlainText(Many(TEXT("container.enchant.lapis"))), Lapis > I ? Grey : Red)); Out.Add(Ink(MCPlainText(Many(TEXT("container.enchant.level"))), Grey));
}

void FMCEnchantScreen::Tick(bool bHasItem, int32 ItemHash) // another item: it leafs to another page
{
	if (const int32 Now = bHasItem ? ItemHash : 0; Now != Had) { Had = Now; do ToPage += FMath::RandRange(-3, 3); while (FMath::Abs(ToPage - Page) <= 1); } WasPage = Page; WasOpen = Open; Open = FMath::Clamp(Open + (Costs[0] || Costs[1] || Costs[2] ? 0.2f : -0.2f), 0.0f, 1.0f); Speed = FMath::Lerp(Speed, FMath::Clamp((ToPage - Page) * 0.4f, -0.2f, 0.2f), 0.9f); Page += Speed;
}
void FMCEnchantScreen::DrawBook(FMCGuiList& L, int32 Left, int32 Top, int32 GuiScale, float Partial) const
{
	static FMCPortrait Shot(TEXT("mcenchbookport")); static std::unique_ptr<mcm::Model> Book; if (!Book && MCModels_Load()) Book = mcm::MakeModel("BookModel", "book#main"); if (!Book) return; const float IsOpen = FMath::Lerp(WasOpen, Open, Partial), At = FMath::Lerp(WasPage, Page, Partial);
	Shot.Stand(L, FIntRect(Left + 14, Top + 14, Left + 52, Top + 45), GuiScale, 40, 0.0375f, 0, 0, HashCombine(GetTypeHash(IsOpen), GetTypeHash(At)), FVector3f::ZeroVector, [IsOpen, At](const FMCPose& Outer, const float*, FMCItemMeshes& Out)
	{
		const double Shut = 1.0 - IsOpen; const float Lid = 1.25f * IsOpen, Out1 = FMath::Sin(Lid); FMCPose P = Outer; P.Deg(YP, 180.0); P.Deg(XP, 25.0); P.Translate(Shut * 0.2, Shut * 0.1, Shut * 0.25); P.Deg(YP, -90.0 * Shut - 90.0); P.Deg(XP, 180.0); Book->root->RestAll(); auto Turn = [&](const char* Name, float Angle, float X) { mcm::ModelPart* M = Book->root->Child(Name); M->yRot = Angle; if (X) M->x = X; }; auto Leaf = [&](float Off) { return Lid * (1 - 2 * FMath::Clamp(FMath::Frac(At + Off) * 1.6f - 0.3f, 0.0f, 1.0f)); }; // a page lies on one side, goes over, lies on the other
		Turn("left_lid", UE_PI + Lid, 0); Turn("right_lid", -Lid, 0); Turn("left_pages", Lid, Out1); Turn("right_pages", -Lid, Out1); Turn("flip_page1", Leaf(0.25f), Out1); Turn("flip_page2", Leaf(0.75f), Out1); MCModel_Emit(*Book->root, P, FColor::White, 255, 0.0, Out.FindOrAdd(TEXT("mob/enchantment/enchanting_table_book"))); return true;
	});
}
