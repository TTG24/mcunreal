#include "World/MCSpecialShapes.h"
#include "MCUltra.h"
#include "MCUnreal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCNameTagMesh.h"
#include "Entity/MCSkins.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRichText.h"
#include "Net/MCRegistryData.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "Render/MCGlint.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCNbtItem.h"
#include "World/MCPackItems.h"
#include "World/MCSpecialLife.h"
#include "World/MCStructureBoxes.h"
#include "World/MCWorldManager.h"

namespace
{
using mcm::ModelPart;
// ---- directions and colours by name
struct FSide { const TCHAR* Name; FIntVector Step; float Turn; }; const FSide Sides[] = { { TEXT("down"), { 0, -1, 0 }, 0 }, { TEXT("up"), { 0, 1, 0 }, 0 }, { TEXT("north"), { 0, 0, -1 }, 180 }, { TEXT("south"), { 0, 0, 1 }, 0 }, { TEXT("west"), { -1, 0, 0 }, 90 }, { TEXT("east"), { 1, 0, 0 }, 270 } }; // as the server numbers them
const FSide& SideOf(const FString& Name) { for (const FSide& S : Sides) if (Name == S.Name) return S; return Sides[2]; }
FColor DyeOf(const FString& Name) { static const TCHAR* const Dyes[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") }; for (int32 I = 0; I < 16; ++I) if (Name == Dyes[I]) return GMCDye[I]; return GMCDye[0]; }
FString Bare(FString S) { S.RemoveFromStart(TEXT("minecraft:")); return S; }
FString Rust(const FString& Name) { for (const TCHAR* R : { TEXT("exposed"), TEXT("weathered"), TEXT("oxidized") }) if (Name.Contains(R)) return FString(TEXT("_")) + R; return FString(); }

// ---- models
ModelPart* Fresh(const FString& Layer) // the model of a layer with all parts where they belong; null: there is none
{
	static TMap<FString, TUniquePtr<ModelPart>> All; TUniquePtr<ModelPart>* Had = All.Find(Layer); if (!Had) { const auto It = mcm::Layers().find(TCHAR_TO_UTF8(*Layer)); Had = &All.Add(Layer, It == mcm::Layers().end() ? nullptr : MakeUnique<ModelPart>(It->second)); if (!*Had) UE_LOG(LogMCUnreal, Warning, TEXT("SPECIAL: no model %s"), *Layer); }
	ModelPart* P = Had->Get(); if (P) { TArray<ModelPart*> Todo = { P }; while (Todo.Num()) { ModelPart* Q = Todo.Pop(); Q->resetPose(); for (auto& C : Q->Children) Todo.Add(C.get()); } } return P;
}
void Put(FMCShapeSheet& Out, const TCHAR* Layer, const FMCPose& P, const FString& Texture, const FColor& Tint = FColor::White) { Out.Add(Fresh(Layer), P, TEXT("mob/") + Texture, Tint); }
constexpr double Thin = 0.0015; // between layers of colour

FString ChestLook(const FString& Name)
{
	if (Name.Contains(TEXT("copper"))) return TEXT("copper") + Rust(Name); if (Name == TEXT("ender_chest")) return TEXT("ender"); const FDateTime Day = FDateTime::Now(); if (Day.GetMonth() == 12 && Day.GetDay() >= 24 && Day.GetDay() <= 26) return TEXT("christmas"); return Name == TEXT("trapped_chest") ? TEXT("trapped") : TEXT("normal");
}
FString ShulkerLook(const FString& Name) { FString Dye = Name; return TEXT("shulker/shulker") + (Dye.RemoveFromEnd(TEXT("_shulker_box")) ? TEXT("_") + Dye : FString()); }
FString GolemLook(const FString& Name) { const FString T = TEXT("copper_golem/copper_golem") + Rust(Name); return MCMob_TextureExists(T) ? T : FString(TEXT("copper_golem/copper_golem")); }
void Golem(FMCShapeSheet& Out, const FMCPose& P, const FString& Pose, const FString& Name) { ModelPart* M = Fresh(Pose == TEXT("running") || Pose == TEXT("sitting") || Pose == TEXT("star") ? TEXT("copper_golem_") + Pose + TEXT("#main") : FString(TEXT("copper_golem#main"))); if (!M) return; M->y = 0; M->zRot = UE_PI; Out.Add(M, P, TEXT("mob/") + GolemLook(Name)); }
void Patterns(FMCShapeSheet& Out, ModelPart* On, const FMCPose& P, const TCHAR* Kind, const FColor& Ground, const TArray<TPair<FString, FColor>>& Layers) // a flag or a shield: its ground, and the patterns over it
{
	Out.Lift += Thin; Out.Add(On, P, FString::Printf(TEXT("mob/%s/base"), Kind), Ground); int32 Left = 16; for (const auto& L : Layers) { if (--Left < 0) break; const FString T = MCReg_PatternTexture(Bare(L.Key), Kind); if (!MCReg_HasTexture(T)) continue; Out.Lift += Thin; Out.Add(On, P, TEXT("mob/") + T + (T.Contains(TEXT("gradient")) ? TEXT("|t") : TEXT("")), L.Value); }
}
void Head(FMCShapeSheet& Out, const FMCPose& P, const FString& Name, float Age, const FString& Skin = FString())
{
	struct FHead { const TCHAR* Of; const char *Motion, *Layer; const TCHAR* Texture; std::unique_ptr<mcm::Model> Model; }; static FHead Heads[] = { { TEXT("wither_skeleton"), "SkullModel", "wither_skeleton_skull#main", TEXT("skeleton/wither_skeleton") }, { TEXT("skeleton"), "SkullModel", "skeleton_skull#main", TEXT("skeleton/skeleton") }, { TEXT("zombie"), "SkullModel", "zombie_head#main", TEXT("zombie/zombie") },
		{ TEXT("creeper"), "SkullModel", "creeper_head#main", TEXT("creeper/creeper") }, { TEXT("dragon"), "DragonHeadModel", "dragon_skull#main", TEXT("enderdragon/dragon") }, { TEXT("piglin"), "PiglinHeadModel", "piglin_head#main", TEXT("piglin/piglin") }, { TEXT("player"), "SkullModel", "player_head#main", TEXT("player/slim/steve") } };
	for (FHead& H : Heads) if (Name.StartsWith(H.Of)) { if (!H.Model) H.Model = mcm::MakeModel(H.Motion, H.Layer); if (!H.Model) return; mcm::RenderState R; R.animationPos = Age; H.Model->Animate(R); Out.Add(H.Model->root, P, Skin.IsEmpty() ? FString(TEXT("mob/")) + H.Texture : Skin); return; }
}
void Book(FMCShapeSheet& Out, const FMCPose& P, float Age, float Left, float Right, float Open) // Left, Right: how far two loose pages have turned
{
	ModelPart* M = Fresh(TEXT("book#main")); if (!M) return; const float Wide = (FMath::Sin(Age * 0.02f) * 0.1f + 1.25f) * Open, Out_ = FMath::Sin(Wide); M->getChild("left_lid")->yRot = UE_PI + Wide; M->getChild("right_lid")->yRot = -Wide; const TPair<const char*, float> Pages[] = { { "left_pages", 1.0f }, { "right_pages", -1.0f }, { "flip_page1", 1 - 2 * Left }, { "flip_page2", 1 - 2 * Right } }; // it breathes a little
	for (const auto& Q : Pages) { ModelPart* Leaf = M->getChild(Q.Key); Leaf->yRot = Wide * Q.Value; Leaf->x = Out_; } Out.Add(M, P, TEXT("mob/enchantment/enchanting_table_book"));
}
void PotSides(FMCShapeSheet& Out, const FMCPose& P, TFunctionRef<FString(int32 I, const TCHAR* Name)> Texture)
{
	Put(Out, TEXT("decorated_pot_base#main"), P, TEXT("decorated_pot/decorated_pot_base")); ModelPart* M = Fresh(TEXT("decorated_pot_sides#main")); if (!M) return; static const TCHAR* const Names[] = { TEXT("back"), TEXT("left"), TEXT("right"), TEXT("front") };
	for (int32 I = 0; I < 4; ++I) { FString T = Texture(I, Names[I]); if (T.IsEmpty() || !MCReg_HasTexture(T)) T = TEXT("decorated_pot/decorated_pot_side"); Out.Add(M->getChild(TCHAR_TO_UTF8(Names[I])), P, TEXT("mob/") + T); }
}
void Void(FMCShapeSheet& Out, const FMCPose& P, const TCHAR* Key, uint8 Faces) // the stars of the end on sides of a cube; Faces: a bit for each side
{
	static const uint8 Corners[6][4] = { { 1, 0, 4, 5 }, { 2, 3, 7, 6 }, { 6, 4, 0, 2 }, { 3, 1, 5, 7 }, { 2, 0, 1, 3 }, { 7, 5, 4, 6 } }; FMCModelMesh& M = Out.Meshes.FindOrAdd(Key); // a corner: x, y and z as bits
	for (int32 F = 0; F < 6; ++F) if (Faces >> F & 1) { const int32 V = M.P.Num(); for (const uint8 C : Corners[F]) { const FVector X = P.Point(C >> 2, C >> 1 & 1, C & 1); M.P.Add(FVector(X.X, X.Z, X.Y) * 100 + Out.Origin); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D::ZeroVector); M.L.Add(Out.Light); M.C.Add(FColor::White); } for (const int32 I : { 0, 1, 2, 0, 2, 3 }) M.T.Add(V + I); }
}

// ---- one block in the world
struct FBlock
{
	FMCShapeSheet& Out; const FMCSpecialBlock& B; const UMCWorldManager& World; const float Partial; FIntVector At; const FMCBlockState* State; const FNbtTag* Data; const FMCBlockLife* Life; FMCPose P;
	FString Prop(const TCHAR* K, const TCHAR* Else = TEXT("")) const { const FString* V = State->Props.Find(K); return V ? *V : FString(Else); } const FString& Name() const { return State->Name; } const FSide& Facing() const { return SideOf(Prop(TEXT("facing"), TEXT("north"))); }
	bool OnWall() const { return State->Props.Contains(TEXT("facing")); } float Turn() const { return OnWall() ? Facing().Turn : 22.5f * FCString::Atoi(*Prop(TEXT("rotation"), TEXT("0"))); } // on a wall it faces away from it, on the ground it has 16 ways
	template<typename T> const T* As() const { return Life && Life->Kind == B.Kind ? static_cast<const T*>(Life) : nullptr; } double Time() const { return (double)FMCEnvironment::Get().GetGameTime() + Partial; }
	FVector2D LightAt(const FIntVector& Q) const { return FVector2D(World.GetBlockLight(Q.X, Q.Y, Q.Z) * 16, FMCEnvironment::Get().HasSkyLight() ? World.GetSkyLight(Q.X, Q.Y, Q.Z) * 16 : 0); }

	void Chest()
	{
		const FString Half = Prop(TEXT("type"), TEXT("single")), Look = ChestLook(Name()); const bool bPair = Half != TEXT("single"); auto OpenOf = [this](const FMCBlockLife* L) { return L && L->Kind == EMCSpecial::Chest ? static_cast<const FMCLidLife*>(L)->Open(Partial) : 0.0f; }; float Open = OpenOf(Life); P.About(YP, -Facing().Turn, 0.5, 0, 0.5);
		if (bPair) { const FIntVector F = Facing().Step, Right(-F.Z, 0, F.X), Other = Half == TEXT("left") ? At + Right : At - Right; Open = FMath::Max(Open, OpenOf(MCSpecial::Life(Other))); Out.Light = FVector2D::Max(Out.Light, LightAt(Other)); } // both halves are as bright and as open as the other
		ModelPart* M = Fresh(bPair ? TEXT("double_chest_") + Half + TEXT("#main") : FString(TEXT("chest#main"))); if (!M) return; M->getChild("lid")->xRot = M->getChild("lock")->xRot = (FMath::Cube(1 - Open) - 1) * UE_HALF_PI; Out.Add(M, P, TEXT("mob/chest/") + Look + (bPair && Look != TEXT("ender") ? TEXT("_") + Half : FString()));
	}
	void Shulker()
	{
		const FString F = Prop(TEXT("facing"), TEXT("up")); P.Translate(0.5, 0.5, 0.5); P.Scale(0.9995, 0.9995, 0.9995); if (F == TEXT("down")) P.Deg(XP, 180); else if (F != TEXT("up")) { P.Deg(XP, 90); P.Deg(ZP, F == TEXT("north") ? 180 : F == TEXT("west") ? 90 : F == TEXT("east") ? -90 : 0); } P.Scale(1, -1, -1); P.Translate(0, -1, 0);
		ModelPart* M = Fresh(TEXT("shulker_box#main")); if (!M) return; const FMCLidLife* L = As<FMCLidLife>(); const float Open = L ? L->Open(Partial) : 0; ModelPart* Lid = M->getChild("lid"); Lid->setPos(0, 24 - Open * 8, 0); Lid->yRot = FMath::DegreesToRadians(270 * Open); Out.Add(M, P, TEXT("mob/") + ShulkerLook(Name())); // it turns while it rises
	}
	void Skull()
	{
		if (OnWall()) { const FIntVector F = Facing().Step; P.Translate(0.5 - F.X * 0.25, 0.25, 0.5 - F.Z * 0.25); P.Deg(YP, 180 - Turn()); } else { P.Translate(0.5, 0, 0.5); P.Deg(YP, -Turn()); } P.Scale(-1, -1, 1);
		FString Skin; if (const FNbtTag* Who = Data && Name().StartsWith(TEXT("player")) ? Data->Find(TEXT("profile")) : nullptr) { FMCProfile Q; if (Q.Read(*Who)) Skin = MCSkin_Head(Q); } const FMCHeadLife* L = As<FMCHeadLife>(); Head(Out, P, Name(), L ? L->Age + Partial : 0, Skin);
	}
	void Banner()
	{
		P.Translate(0.5, 0, 0.5); P.Deg(YP, -Turn()); P.Scale(2 / 3.0, -2 / 3.0, -2 / 3.0); const FString Kind = OnWall() ? TEXT("wall_banner") : TEXT("standing_banner"); ModelPart* Flag = Fresh(Kind + TEXT("#flag")); if (!Flag) return; ModelPart* Cloth = Flag->getChild("flag");
		const int64 Shift = At.X * 7 + At.Y * 9 + At.Z * 13 + FMCEnvironment::Get().GetGameTime(); const float Phase = (FMath::Modulo<int64>(Shift, 100) + Partial) / 100; Cloth->xRot = (0.01f * FMath::Cos(UE_TWO_PI * Phase) - 0.0125f) * UE_PI; if (MCUltra_On() && GMCOptions.Get(TEXT("ultraWind")) > 0) Blow(*Cloth); // each one at its own moment
		Put(Out, *(Kind + TEXT("#main")), P, TEXT("banner/banner_base")); Out.Add(Flag, P, TEXT("mob/banner/banner_base")); FString Dye = Name(); if (!Dye.RemoveFromEnd(TEXT("_wall_banner"))) Dye.RemoveFromEnd(TEXT("_banner"));
		TArray<TPair<FString, FColor>> Layers; if (const FNbtTag* All = Data ? Data->Find(TEXT("patterns")) : nullptr) for (const TUniquePtr<FNbtTag>& L : All->List) if (const FNbtTag* Id = L ? L->Find(TEXT("pattern")) : nullptr) Layers.Emplace(Id->Type == ENbtType::Compound ? MCReg_Str(Id, TEXT("asset_id")) : Id->Str, DyeOf(MCReg_Str(L.Get(), TEXT("color")))); Patterns(Out, Flag, P, TEXT("banner"), DyeOf(Dye), Layers);
	}
	void Blow(ModelPart& Cloth) const // the wind of ULTRA, only under the open sky
	{
		const FMCEnvironment& E = FMCEnvironment::Get(); const float T = (float)FPlatformTime::Seconds(), Wave = At.X * 0.105f + At.Z * 0.045f - T * 0.95f, Force = World.GetSkyLight(At.X, At.Y, At.Z) / 15.0f * (0.3f + 0.7f * FMath::Square(0.5f + 0.5f * FMath::Sin(Wave))) * (1 + 1.4f * E.RainLevel(E.PartialTick));
		Cloth.xRot -= Force * (0.12f + 0.05f * FMath::Sin(T * 2.6f + At.X) + 0.03f * FMath::Sin(T * 5.7f + At.Z * 2)); Cloth.zRot = Force * 0.05f * FMath::Sin(T * 1.9f + At.X * 1.3f + At.Z);
	}
	void Pot()
	{
		P.About(YP, 180 - Turn(), 0.5, 0.5, 0.5); if (const FMCPotLife* L = As<FMCPotLife>(); L && L->Way >= 0)
		{
			const float T = (float)(Time() - L->Since) / L->Lasts(); auto Lean = [this](int32 Axis, float Rad) { P.About(Axis, FMath::RadiansToDegrees(Rad), 0.5, 0, 0.5); }; if (T >= 0 && T <= 1) { if (L->Way == 0) { const float A = T * UE_TWO_PI; Lean(XP, 1.5f * (FMath::Cos(A) + 0.5f) * FMath::Sin(A / 2) / 64); Lean(ZP, FMath::Sin(A) / 64); } else Lean(YP, FMath::Sin(T * 3 * UE_PI) * 0.125f * (1 - T)); }
		}
		const FNbtTag* All = Data ? Data->Find(TEXT("sherds")) : nullptr; PotSides(Out, P, [All](int32 I, const TCHAR* Side) { const FNbtTag* One = !All ? nullptr : All->Type == ENbtType::List ? All->List.IsValidIndex(I) ? All->List[I].Get() : nullptr : All->Find(Side); const FString Id = !One ? FString() : One->Type == ENbtType::String ? One->Str : MCReg_Str(One, TEXT("id")); return Id.IsEmpty() ? FString() : MCSpecialPotTexture(Bare(Id), MCReg_Str(One, TEXT("components.minecraft:provides_pottery_pattern"))); });
	}
	void Bell()
	{
		ModelPart* M = Fresh(TEXT("bell#main")); if (!M) return; if (const FMCBellLife* L = As<FMCBellLife>(); L && L->Swings >= 0 && L->Side < 6) { const float T = L->Swings + Partial, A = FMath::Sin(T / UE_PI) / (4 + T / 3); const FIntVector To = Sides[FMath::Max(L->Side, 0)].Step; ModelPart* Cup = M->getChild("bell_body"); Cup->xRot = A * To.Z; Cup->zRot = -A * To.X; } Out.Add(M, P, TEXT("mob/bell/bell_body")); // away from where it was hit, less and less
	}
	void EnchantTable()
	{
		static const FMCBookLife Closed; const FMCBookLife* L = As<FMCBookLife>(); if (!L) L = &Closed; const float T = L->Age + Partial, Page = FMath::Lerp(L->PageWas, L->Page, Partial); auto Loose = [](float V) { return FMath::Clamp(FMath::Frac(V) * 1.6f - 0.3f, 0.0f, 1.0f); };
		P.Translate(0.5, 0.85 + FMath::Sin(T * 0.1f) * 0.01, 0.5); P.Rot(YP, -(L->TurnWas + FMath::UnwindRadians(L->Turn - L->TurnWas) * Partial)); P.Deg(ZP, 80); Book(Out, P, T, Loose(Page + 0.25f), Loose(Page + 0.75f), FMath::Lerp(L->OpenWas, L->Open, Partial));
	}
	void Lectern() { if (Prop(TEXT("has_book")) != TEXT("true")) return; P.Translate(0.5, 1.0625, 0.5); P.Deg(YP, -(Facing().Turn + 90)); P.Deg(ZP, 67.5); P.Translate(0, -0.125, 0); Book(Out, P, 0, 0.1f, 0.9f, 1.2f); }
	void Conduit()
	{
		static const FMCConduitLife Still; const FMCConduitLife* L = As<FMCConduitLife>(); if (!L) L = &Still; const float Turn = (L->Turn + (L->bActive ? Partial : 0)) * -0.0375f; if (!L->bActive) { P.Translate(0.5, 0.5, 0.5); P.Deg(YP, Turn); return Put(Out, TEXT("conduit#shell"), P, TEXT("conduit/base")); }
		const float Swing = FMath::Sin((L->Age + Partial) * 0.1f) / 2 + 0.5f; const double High = 0.3 + (Swing * Swing + Swing) * 0.2; const int32 Way = L->Age / 66 % 3; FMCPose Q = P; Q.Translate(0.5, High, 0.5); Q.RotAxis(FVector(0.5, 1, 0.5), Turn); Put(Out, TEXT("conduit#cage"), Q, TEXT("conduit/cage"));
		const FString Wind = Way == 1 ? TEXT("conduit/wind_vertical") : TEXT("conduit/wind"); const int32 First = Out.Meshes.FindOrAdd(TEXT("mob/") + Wind).UV.Num(); Q = P; Q.Translate(0.5, 0.5, 0.5); if (Way) Q.Deg(Way == 1 ? XP : ZP, 90); Put(Out, TEXT("conduit#wind"), Q, Wind); Q = P; Q.Translate(0.5, 0.5, 0.5); Q.Scale(0.875, 0.875, 0.875); Q.Deg(XP, 180); Q.Deg(ZP, 180); Put(Out, TEXT("conduit#wind"), Q, Wind); // two shells of wind
		constexpr double Frames = 22; const int32 Frame = (int32)(FMCEnvironment::Get().GetGameTime() / 3 % (int64)Frames); FMCModelMesh& M = Out.Meshes[TEXT("mob/") + Wind]; for (int32 I = First; I < M.UV.Num(); ++I) M.UV[I].Y = 1 - (Frame + 1 - M.UV[I].Y) / Frames;
		Q = P; Q.Translate(0.5, High, 0.5); Q.Scale(2 / 3.0, 2 / 3.0, 2 / 3.0); Q.Deg(YP, 180 - GMCPlayer.YRot); Q.Deg(XP, -GMCPlayer.XRot); Q.Deg(ZP, 180); Q.Deg(YP, 180); Put(Out, TEXT("conduit#eye"), Q, L->Frame >= 42 ? TEXT("conduit/open_eye") : TEXT("conduit/closed_eye")); // the eye looks at the player, and opens when the frame is complete
	}
	void EndPortal() { P.Translate(0, 0.375, 0); P.Scale(1, 0.375, 1); Out.Light = FVector2D::ZeroVector; Void(Out, P, TEXT("@portal"), 3); }
	void Gateway() { const FMCModelStore& M = FMCModelStore::Get(); uint8 Seen = 0; for (int32 F = 0; F < 6; ++F) { const FIntVector Q = At + Sides[F].Step; if (M.ShouldRenderFace(M.State(B.State), M.State(World.GetStateId(Q.X, Q.Y, Q.Z)), F)) Seen |= 1 << F; } Out.Light = FVector2D::ZeroVector; Void(Out, P, TEXT("@gateway"), Seen); }
	template<typename F> void EachItem(F Do) const { if (const FNbtTag* All = Data ? Data->Find(TEXT("Items")) : nullptr) for (const TUniquePtr<FNbtTag>& One : All->List) { FMCEquipItem Item; if (One && MCNbtItem_Read(*One, Item)) { const FNbtTag* Slot = One->Find(TEXT("Slot")); Do(Slot ? Slot->B : 0, Item, MCPackItem_Tints(Item)); } } }
	void Campfire() { EachItem([this](int32 Slot, const FMCEquipItem& Item, const FMCItemTints& Tint) { FMCPose Q = P; Q.Translate(0.5, 0.44921875, 0.5); Q.Deg(YP, -(Slot * 90 + Facing().Turn)); Q.Deg(XP, 90); Q.Translate(-0.3125, -0.3125, 0); Q.Scale(0.375, 0.375, 0.375); MCItemModels::Emit(Item.ItemId, EMCItemContext::Fixed, Q, Out.Light, Out.Meshes, Out.Origin, 255, &Tint); }); }
	void Shelf()
	{
		const bool bLow = MCReg_Num(Data, TEXT("align_items_to_bottom"), 0) != 0; const int64 Key = ((int64)(At.X & 0x3FFFFFF) << 38) | ((int64)(At.Z & 0x3FFFFFF) << 12) | (At.Y & 0xFFF); const int32 Seed = (int32)(Key ^ (Key >> 32));
		EachItem([&](int32 Slot, const FMCEquipItem& Item, const FMCItemTints& Tint) { const FBox Size = MCItemModels::Bounds(MCItemModels::ViewOf(Item.ItemId, Tint.Trim, Tint.Dye, Tint.Comps), EMCItemContext::OnShelf); FMCPose Q = P; Q.Translate(0.5, 0.5, 0.5); Q.Deg(YP, -Facing().Turn); Q.Translate((Slot - 1) * 0.3125, bLow ? -0.25 : 0, -0.25); Q.Scale(0.25, 0.25, 0.25); Q.Translate(0, bLow ? -Size.Min.Y : -(Size.Min.Y + Size.Max.Y) / 2, 0); MCItemModels::Emit(Item.ItemId, EMCItemContext::OnShelf, Q, Out.Light, Out.Meshes, Out.Origin, 255, &Tint, Seed + Slot); });
	}
	void Statue() { P.Translate(0.5, 0, 0.5); P.Deg(YP, 180 - Facing().Turn); Golem(Out, P, Prop(TEXT("copper_golem_pose")), Name()); }
	void Sign()
	{
		if (!Data) return; const bool bHangs = Name().EndsWith(TEXT("hanging_sign")), bGlass = GMCameraType == 0 && GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass, bClose = bGlass || FVector::DistSquared(GMCPlayer.Pos, FVector(At) + FVector(0.5)) < 256;
		for (const bool bBack : { false, true })
		{
			FMCPose Q = P; Q.Translate(0.5, bHangs ? 0.9375 : 0.5, 0.5); Q.Deg(YP, -Turn()); if (bHangs) Q.Translate(0, -0.3125, 0); else if (OnWall()) Q.Translate(0, -0.3125, -0.4375); if (bBack) Q.Deg(YP, 180);
			const double Size = bHangs ? 0.0140625 : 1 / 96.0; if (bHangs) Q.Translate(0, -0.32, 0.073); else Q.Translate(0, 1 / 3.0, 0.047666667); Q.Scale(Size, -Size, Size); Written(Q, Data->Find(bBack ? TEXT("back_text") : TEXT("front_text")), bHangs ? 9 : 10, bHangs ? 60 : 90, bClose);
		}
	}
	void Written(const FMCPose& Q, const FNbtTag* Side, int32 Step, int32 Wide, bool bClose) const // four lines; Close: near enough to see the edge of glowing letters
	{
		static const TMap<FString, uint32> Inks = { { TEXT("white"), 0xFFFFFF }, { TEXT("orange"), 0xFF681F }, { TEXT("magenta"), 0xFF00FF }, { TEXT("light_blue"), 0x9AC0CD }, { TEXT("yellow"), 0xFFFF00 }, { TEXT("lime"), 0xBFFF00 }, { TEXT("pink"), 0xFF69B4 }, { TEXT("gray"), 0x808080 }, { TEXT("light_gray"), 0xD3D3D3 }, { TEXT("cyan"), 0x00FFFF }, { TEXT("purple"), 0xA020F0 }, { TEXT("blue"), 0x0000FF }, { TEXT("brown"), 0x8B4513 }, { TEXT("green"), 0x00FF00 }, { TEXT("red"), 0xFF0000 }, { TEXT("black"), 0x000000 } }; // the dyes as ink
		const FNbtTag* Lines = Side ? Side->Find(TEXT("messages")) : nullptr; if (!Lines) return; const FString Dye = MCReg_Str(Side, TEXT("color")); const uint32* Known = Inks.Find(Dye); FColor Ink(0xFF000000 | (Known ? *Known : 0)); const bool bGlows = MCReg_Num(Side, TEXT("has_glowing_text"), 0) != 0, bBlack = !Known || !*Known; const FColor Dim((uint8)(Ink.R * 0.4f), (uint8)(Ink.G * 0.4f), (uint8)(Ink.B * 0.4f));
		FMCWordsLook Look; Look.Ink = bGlows ? Ink : Dim; if (bGlows && bBlack) Look.Halo = FColor(0xF0, 0xEB, 0xCC); else if (bGlows && bClose) Look.Halo = Dim; const FVector2D Light = bGlows ? FVector2D(240, 240) : Out.Light;
		for (int32 I = 0; I < 4 && I < Lines->List.Num(); ++I) { TArray<FMCRichText> Rows; MCGui_Split(MCText_Read(*Lines->List[I]), Wide, Rows); if (Rows.Num() && Rows[0].Num()) MCWords_Draw(Rows[0], Q, (float)(-(int32)MCWords_Width(Rows[0]) / 2), (float)((I - 2) * Step), Look, Light, Out.Meshes); } // what does not fit is left out
	}
	template<typename F> void Shifted(F Do) const // for what draws itself around the corner of its block
	{
		TMap<FString, int32> Had; for (const auto& M : Out.Meshes) Had.Add(M.Key, M.Value.P.Num()); Do(); const FVector By = Out.Origin + FVector(At.X & 15, At.Z & 15, At.Y) * 100; for (auto& M : Out.Meshes) for (int32 I = Had.FindRef(M.Key); I < M.Value.P.Num(); ++I) M.Value.P[I] += By;
	}
	void Cage() { if (Data) Shifted([this] { const FMCCageLife* L = As<FMCCageLife>(); MCSpinningMob_Emit(*Data, B.Kind == EMCSpecial::TrialSpawner, L ? L->Spin.Spin : 0, L ? L->Spin.OSpin : 0, Partial, Out.Light, Out.Meshes); }); }
	void Vault() { if (Data) Shifted([this] { const FMCVaultLife* L = As<FMCVaultLife>(); MCVault_Emit(L ? L->Item : FMCVaultClient(), *Data, Partial, Out.Light, Out.Meshes); }); }
	void Brushable() // the find comes out on the side where it is brushed
	{
		const FNbtTag *Hit = Data ? Data->Find(TEXT("hit_direction")) : nullptr, *What = Data ? Data->Find(TEXT("item")) : nullptr; const int32 Dusted = FCString::Atoi(*Prop(TEXT("dusted"))); FMCEquipItem Item; if (!Dusted || !Hit || !What || !MCNbtItem_Read(*What, Item) || Item.ItemId < 0) return; const int32 F = FMath::Clamp<int32>(Hit->B, 0, 5); const FIntVector To = Sides[F].Step; const double Far = Dusted * 0.075;
		static const double Start[] = { -0.23, 0.25, 0.25, 0.73, 0.25, 0.73 }; FVector Place(0.5, 0, 0.5); (To.X ? Place.X : To.Y ? Place.Y : Place.Z) = Start[F] + Far * (To.X + To.Y + To.Z); Out.Light = LightAt(At + To); P.Translate(Place.X, Place.Y + 0.5, Place.Z); P.Deg(YP, To.X ? 176 : 86); P.Scale(0.5, 0.5, 0.5); const FMCItemTints Tint = MCPackItem_Tints(Item); MCItemModels::Emit(Item.ItemId, EMCItemContext::Fixed, P, Out.Light, Out.Meshes, Out.Origin, 255, &Tint);
	}
	void Structure() { MCStructureBoxes::DrawStructure(Out.Meshes, B, Data, Partial); } void TestInstance() { MCStructureBoxes::DrawTestInstance(Out.Meshes, B, Data, Partial); }
};
struct FKindShape { EMCSpecial Kind; void (FBlock::*Draw)(); };
const FKindShape Shapes[] = { { EMCSpecial::Chest, &FBlock::Chest }, { EMCSpecial::Shulker, &FBlock::Shulker }, { EMCSpecial::Skull, &FBlock::Skull }, { EMCSpecial::Banner, &FBlock::Banner }, { EMCSpecial::Pot, &FBlock::Pot }, { EMCSpecial::Bell, &FBlock::Bell }, { EMCSpecial::EnchantTable, &FBlock::EnchantTable }, { EMCSpecial::Lectern, &FBlock::Lectern }, { EMCSpecial::Conduit, &FBlock::Conduit }, { EMCSpecial::Statue, &FBlock::Statue }, { EMCSpecial::Sign, &FBlock::Sign },
	{ EMCSpecial::EndPortal, &FBlock::EndPortal }, { EMCSpecial::Gateway, &FBlock::Gateway }, { EMCSpecial::Campfire, &FBlock::Campfire }, { EMCSpecial::Shelf, &FBlock::Shelf }, { EMCSpecial::Spawner, &FBlock::Cage }, { EMCSpecial::TrialSpawner, &FBlock::Cage }, { EMCSpecial::Vault, &FBlock::Vault }, { EMCSpecial::Brushable, &FBlock::Brushable }, { EMCSpecial::Structure, &FBlock::Structure }, { EMCSpecial::TestInstance, &FBlock::TestInstance } };
}

void FMCShapeSheet::Add(const ModelPart* P, const FMCPose& Pose, const FString& Texture, const FColor& Tint)
{
	if (!P) return; FMCModelMesh& M = Meshes.FindOrAdd(Texture); MCModel_Emit(*P, Pose, Tint, 255, Lift, M, Origin); while (M.L.Num() < M.P.Num()) M.L.Add(Light); if (Crack < 0) return;
	FMCModelMesh& C = Meshes.FindOrAdd(TEXT("mcdestroy")); const int32 First = C.P.Num(); MCModel_Emit(*P, Pose, FColor::White, 255, Lift + 0.00625, C, Origin); while (C.L.Num() < C.P.Num()) C.L.Add(FVector2D(240, 240)); MCModel_CrackUV(C, First, Crack); // the cracks lie just above it
}
FString MCSpecialPotTexture(const FString& Sherd, const FString& Pattern)
{
	FString Name = Sherd; Name.RemoveFromEnd(TEXT("_pottery_sherd")); if (!Pattern.IsEmpty()) Name = Bare(Pattern); const FString Asset = MCReg_Str(MCReg_Find(TEXT("decorated_pot_pattern"), Name), TEXT("asset_id")); if (Asset.IsEmpty()) return TEXT("decorated_pot/") + Name + TEXT("_pottery_pattern"); FString Ns, Path = Asset; Asset.Split(TEXT(":"), &Ns, &Path); return (Ns.IsEmpty() || Ns == TEXT("minecraft") ? FString() : Ns + TEXT(":")) + TEXT("decorated_pot/") + Path;
}
void MCSpecialShape_Block(FMCShapeSheet& Out, const FMCSpecialBlock& B, const UMCWorldManager& World, float Partial)
{
	const FMCBlockState* State = GMCBlockRegistry.GetState(B.State); if (!State) return; const FIntVector At(B.X, B.Y, B.Z); FBlock X{ Out, B, World, Partial, At, State, MCSpecial::Data(At), MCSpecial::Life(At), FMCPose() }; X.P.Translate(B.X & 15, B.Y, B.Z & 15); Out.Light = X.LightAt(At); Out.Lift = 0; for (const FKindShape& S : Shapes) if (S.Kind == B.Kind) return (X.*S.Draw)();
}

// ------------------------------------------------------------ the same as items
void MCSpecial::EmitItem(const FString& Renderer, const FString& Item, const FMCPose& P, const FVector2D& Light, TMap<FString, FMCModelMesh>& Out, const FVector& Origin, const FMCItemTints* Tint)
{
	if (!MCModels_Load()) return; FMCShapeSheet S; S.Light = Light; S.Origin = Origin; static const FMCItemTints Plain; const FMCItemTints& T = Tint ? *Tint : Plain; auto Is = [&Renderer](const TCHAR* Name) { return Renderer.StartsWith(Name); };
	TArray<TPair<FString, FColor>> Layers; FString Skin; TMap<FString, FString> Sherds; for (const auto& L : T.BannerPatterns) { FString Rest = L.Key, Side, What; if (Rest.RemoveFromStart(TEXT("pot/"))) { if (Rest.Split(TEXT("/"), &Side, &What)) Sherds.Add(Side, What); } else if (Rest.Contains(TEXT("/"))) Skin = Rest; else Layers.Emplace(Rest, GMCDye[FMath::Clamp(L.Value, 0, 15)]); } // skins and sherds travel as patterns
	if (Is(TEXT("Chest"))) Put(S, TEXT("chest#main"), P, TEXT("chest/") + ChestLook(Item)); else if (Is(TEXT("ShulkerBox"))) Put(S, TEXT("shulker_box#main"), P, ShulkerLook(Item)); else if (Is(TEXT("Skull")) || Is(TEXT("PlayerHead"))) Head(S, P, Item, 0, Item.StartsWith(TEXT("player")) ? Skin : FString()); else if (Is(TEXT("Conduit"))) Put(S, TEXT("conduit#shell"), P, TEXT("conduit/base"));
	else if (Is(TEXT("CopperGolemStatue"))) { FString Of, Pose; Item.Split(TEXT("@="), &Of, &Pose); Golem(S, P, Pose, Item); } else if (Is(TEXT("DecoratedPot"))) PotSides(S, P, [&Sherds](int32, const TCHAR* Side) { const FString* Sherd = Sherds.Find(Side); return Sherd ? MCSpecialPotTexture(*Sherd, FString()) : FString(); });
	else if (Is(TEXT("Trident"))) Put(S, TEXT("trident#main"), P, TEXT("trident/trident")); else if (Is(TEXT("Bell"))) Put(S, TEXT("bell#main"), P, TEXT("bell/bell_body")); else if (Is(TEXT("Book"))) Book(S, P, 0, 0, 0, 0); else if (Is(TEXT("EndCube"))) Void(S, P, TEXT("@portal"), 63);
	else if (Is(TEXT("Shield"))) { if (!Layers.Num() && T.BaseColor < 0) Put(S, TEXT("shield#main"), P, TEXT("shield/shield_base_nopattern")); else { Put(S, TEXT("shield#main"), P, TEXT("shield/shield_base")); Patterns(S, Fresh(TEXT("shield#main")), P, TEXT("shield"), GMCDye[FMath::Clamp(T.BaseColor, 0, 15)], Layers); } }
	else if (Is(TEXT("Banner"))) { Put(S, TEXT("standing_banner#main"), P, TEXT("banner/banner_base")); if (ModelPart* Flag = Fresh(TEXT("standing_banner#flag"))) { Flag->getChild("flag")->xRot = -0.0025f * UE_PI; S.Add(Flag, P, TEXT("mob/banner/banner_base")); FString Dye = Item; Dye.RemoveFromEnd(TEXT("_banner")); Patterns(S, Flag, P, TEXT("banner"), DyeOf(Dye), Layers); } }
	else { static TSet<FString> Told; bool bHad; Told.Add(Renderer, &bHad); if (!bHad) UE_LOG(LogMCUnreal, Warning, TEXT("ITEMS: nothing draws %s"), *Renderer); }
	for (auto& M : S.Meshes) { FMCModelMesh &To = Out.FindOrAdd(M.Key), &A = M.Value; const int32 First = To.P.Num(); To.P.Append(A.P); To.N.Append(A.N); To.UV.Append(A.UV); To.L.Append(A.L); To.C.Append(A.C); for (const int32 I : A.T) To.T.Add(First + I); }
}
void MCSpecial::GlintItem(const FString& Renderer, const FMCPose& P, FMCItemMeshes& Out, const FVector& Origin, int32 Layers) // the shine over shield and trident
{
	if (!MCModels_Load()) return; const bool bShield = Renderer.StartsWith(TEXT("Shield")); if (!bShield && !Renderer.StartsWith(TEXT("Trident"))) return; const TCHAR* Texture = !bShield ? TEXT("mob/trident/trident") : Layers < 0 ? TEXT("mob/shield/shield_base_nopattern") : TEXT("mob/shield/shield_base");
	if (const ModelPart* M = Fresh(bShield ? TEXT("shield#main") : TEXT("trident#main"))) MCItemModels::GlintModel(*M, P, Texture, 255, bShield && Layers >= 0 ? Thin * (FMath::Min(Layers, 16) + 2) : 0, Out, MCGlintScale::Entity, false, Origin);
}
