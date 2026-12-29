#include "Player/MCToolUse.h"
#include "Net/MCBuffer.h"
#include "Net/MCRegistryData.h"
#include "Net/MCTagStore.h"
#include "Player/MCBlockRules.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace
{
using FProps = TMap<FString, FString>; const TCHAR* const SideNames[] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; enum { WaxOn = 3003, WaxOff = 3004, Scrapes = 3005 };
FMCToolUse Works(const TCHAR* Sound = nullptr, int32 Effect = 0) { FMCToolUse R; R.bSuccess = R.bSwing = true; if (Sound) R.Sound = Sound; R.LevelEvent = Effect; R.bChestHalf = Effect != 0; return R; } FString Plain(FString N) { N.RemoveFromStart(TEXT("minecraft:")); return N; } FIntVector Beside(const FIntVector& P, int32 Side) { FIntVector Q = P; Q[Side < 2 ? 1 : Side < 4 ? 2 : 0] += Side & 1 ? 1 : -1; return Q; }

// ---- blocks that tools change
struct FCopper { bool bIs = false, bWaxed = false; int32 Age = 0; }; // Age: 0 fresh to 3 all green
FCopper CopperOf(FString Name)
{
	static const TSet<FString> Things = { TEXT("copper_block"), TEXT("cut_copper"), TEXT("cut_copper_slab"), TEXT("cut_copper_stairs"), TEXT("chiseled_copper"), TEXT("copper_door"), TEXT("copper_trapdoor"), TEXT("copper_bars"), TEXT("copper_grate"), TEXT("copper_bulb"), TEXT("copper_chest"), TEXT("copper_golem_statue"), TEXT("lightning_rod"), TEXT("copper_lantern"), TEXT("copper_chain") };
	FCopper C; C.bWaxed = Name.RemoveFromStart(TEXT("waxed_")); int32 I = 0; for (const TCHAR* const Old : { TEXT("exposed_"), TEXT("weathered_"), TEXT("oxidized_") }) { ++I; if (Name.RemoveFromStart(Old)) C.Age = I; } C.bIs = Things.Contains(C.Age && Name == TEXT("copper") ? TEXT("copper_block") : Name); return C;
}
bool Becomes(const FMCToolTarget& T, const FString& Block, const TCHAR* Tag, const TSet<FString>& Usual) { return GMCTags.Find(TEXT("minecraft:block"), FString(TEXT("minecraft:")) + Tag) ? MCBlockRules::HasTag(T.World->At(T.Pos), Tag) : Usual.Contains(Block); }
bool CanWork(const FMCToolTarget& T) { return T.Face != 0 && MCBlockRules::Air(T.World->At(Beside(T.Pos, 1))); } // the ground from above, with nothing on it

FMCToolUse Axe(const FString& Block) { if (!Block.StartsWith(TEXT("stripped_")) && MCPlace_StateOf(TEXT("stripped_") + Block, {}) != MAX_uint32) return Works(TEXT("minecraft:item.axe.strip")); const FCopper C = CopperOf(Block); return !C.bIs ? FMCToolUse() : C.bWaxed ? Works(TEXT("minecraft:item.axe.wax_off"), WaxOff) : C.Age ? Works(TEXT("minecraft:item.axe.scrape"), Scrapes) : FMCToolUse(); }
FMCToolUse Shovel(const FString& Block, const FMCToolTarget& T) { static const TSet<FString> Usual = { TEXT("grass_block"), TEXT("dirt"), TEXT("podzol"), TEXT("coarse_dirt"), TEXT("mycelium"), TEXT("rooted_dirt") }; return CanWork(T) && Becomes(T, Block, TEXT("turns_into_dirt_path"), Usual) ? Works(TEXT("minecraft:item.shovel.flatten")) : FMCToolUse(); }
FMCToolUse Hoe(const FString& Block, const FMCToolTarget& T) { static const TSet<FString> Usual = { TEXT("grass_block"), TEXT("dirt_path"), TEXT("dirt") }; return Block == TEXT("rooted_dirt") || (CanWork(T) && (Block == TEXT("coarse_dirt") || Becomes(T, Block, TEXT("turns_into_farmland"), Usual))) ? Works(TEXT("minecraft:item.hoe.till")) : FMCToolUse(); }
FMCToolUse Honeycomb(const FString& Block) { const FCopper C = CopperOf(Block); if (!C.bIs || C.bWaxed) return FMCToolUse(); FMCToolUse R = Works(TEXT("minecraft:item.honeycomb.wax_on"), WaxOn); R.NewBlock = TEXT("waxed_") + Block; R.bHalfSound = true; return R; }
FMCToolUse Lighter(const FString& Block, const FProps& Props, const FMCToolTarget& T)
{
	const bool bCake = Block.EndsWith(TEXT("candle_cake")), bLights = bCake || Block.EndsWith(TEXT("campfire")) || Block == TEXT("candle") || Block.EndsWith(TEXT("_candle")); FMCToolUse R = Works(); if (bLights && Props.FindRef(TEXT("lit")) != TEXT("true") && (bCake || Props.FindRef(TEXT("waterlogged")) != TEXT("true"))) { R.KeepProps.Add(TEXT("lit"), TEXT("true")); return R; }
	const FIntVector At = Beside(T.Pos, T.Face); if (MCBlockRules::FireFits(*T.World, At, T.bPortalDimension)) { R.RelState = MCBlockRules::Fire(*T.World, At); return R; } R = FMCToolUse(); R.bFail = true; return R;
}
FMCToolUse Shears(const FString& Block, const FProps& Props) { static const TSet<FString> Tips = { TEXT("kelp"), TEXT("cave_vines"), TEXT("twisting_vines"), TEXT("weeping_vines") }; const FString* Age = Props.Find(TEXT("age")); if (!Tips.Contains(Block) || (Age && FCString::Atoi(**Age) >= 25)) return FMCToolUse(); FMCToolUse R = Works(TEXT("minecraft:block.growing_plant.crop")); R.NewBlock = Block; R.KeepProps.Add(TEXT("age"), TEXT("25")); return R; } // a tip that is cut grows no more
FMCToolUse BoneMeal(const FMCToolTarget& T) { return MCBlockRules::Bonemeal(*T.World, T.Pos) || (MCBlockRules::Sturdy(T.World->At(T.Pos), T.Face) && MCBlockRules::FullWater(*T.World, Beside(T.Pos, T.Face))) ? Works() : FMCToolUse(); }

// ---- the same said by a data pack: a list of changes, each with conditions on the blocks around
bool AnyOf(const FNbtTag* Set, TFunctionRef<bool(const FString& Name, bool bTag)> Is) { if (!Set) return false; if (Set->Type == ENbtType::List) { for (const auto& E : Set->List) if (E && AnyOf(E.Get(), Is)) return true; return false; } FString N = Set->Str; const bool bTag = N.RemoveFromStart(TEXT("#")); return Is(Plain(N), bTag); }
bool BlockIn(const FNbtTag* Set, uint32 State) { return AnyOf(Set, [State](const FString& N, bool bTag) { const FMCBlockState* B = GMCBlockRegistry.GetState(State); return bTag ? MCBlockRules::HasTag(State, *N) : B && B->Name == N; }); }
bool IdIn(const FNbtTag* Set, const TCHAR* Registry, int32 Id, const FString& Name) { return Id >= 0 && AnyOf(Set, [&](const FString& N, bool bTag) { const FString Full = N.Contains(TEXT(":")) ? N : TEXT("minecraft:") + N; return bTag ? GMCTags.Has(Registry, Full, Id) : Plain(Name) == N; }); }
FIntVector Offset(const FNbtTag* O) { FIntVector V = FIntVector::ZeroValue; if (O) for (int32 I = 0; I < 3; ++I) V[I] = O->IntArray.Num() == 3 ? O->IntArray[I] : O->List.Num() == 3 ? O->List[I]->I : 0; return V; }
int32 Height(const FNbtTag* A, const FMCRuleWorld& W) { if (A) for (const auto& E : A->Compound) { const int32 N = (int32)MCReg_Num(A, *E.Key, 0); return E.Key == TEXT("above_bottom") ? W.MinY + N : E.Key == TEXT("below_top") ? W.MinY + W.Height - 1 - N : E.Key == TEXT("relative_to_sea_level") ? W.SeaLevel + N : N; } return 0; }
bool FluidLike(const FMCPhysState& F, const FNbtTag* Want) // "source": true, "level": 3 or from "min" to "max"
{
	if (Want) for (const auto& E : Want->Compound)
	{
		const bool bLevel = E.Key == TEXT("level"); if (!E.Value || !F.Fluid || (!bLevel && E.Key != TEXT("source"))) return false; const int32 Now = bLevel ? F.Amount : F.Amount == 8 && !F.Falling; auto Num = [bLevel](const FString& T, int32& N) { N = bLevel ? FCString::Atoi(*T) : T == TEXT("true"); return bLevel ? T.IsNumeric() && N >= 1 && N <= 8 : N || T == TEXT("false"); };
		int32 N = 0; if (E.Value->Type == ENbtType::String) { if (!Num(E.Value->Str, N) || N != Now) return false; continue; } if (const FString T = MCReg_Str(E.Value.Get(), TEXT("min")); !T.IsEmpty() && (!Num(T, N) || Now < N)) return false; if (const FString T = MCReg_Str(E.Value.Get(), TEXT("max")); !T.IsEmpty() && (!Num(T, N) || Now > N)) return false;
	}
	return true;
}
struct FAsk { const FNbtTag* P; const FMCRuleWorld& W; FIntVector From, At; uint32 S; const FNbtTag* Get(const TCHAR* K) const { return P->Find(K); } FString Str(const TCHAR* K) const { return MCReg_Str(P, K); } }; // From: where the item is used, At: the place that is asked about
bool Holds(const FNbtTag* P, const FMCRuleWorld& W, const FIntVector& From);
bool Survives(const FAsk& Q) { const FNbtTag* St = Q.Get(TEXT("state")); if (!St) return true; FProps Props; const bool bWhole = St->Type == ENbtType::Compound; if (const FNbtTag* All = bWhole ? St->Find(TEXT("properties")) : nullptr) for (const auto& E : All->Compound) if (E.Value) Props.Add(E.Key, E.Value->Str); const uint32 X = MCPlace_StateOf(bWhole ? MCReg_Str(St, TEXT("id")) : St->Str, Props); return X == MAX_uint32 || MCPlace_Survives(Q.W, X, Q.At); }
bool Every(const FAsk& Q) { const FIntVector Lo = Offset(Q.Get(TEXT("min"))), Hi = Offset(Q.Get(TEXT("max"))); for (int32 X = Lo.X; X <= Hi.X; ++X) for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z) for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y) if (!Holds(Q.Get(TEXT("match")), Q.W, Q.From + FIntVector(X, Y, Z))) return false; return true; }
bool BelowTop(const FAsk& Q) { static const TCHAR* const Maps[] = { TEXT("WORLD_SURFACE_WG"), TEXT("WORLD_SURFACE"), TEXT("OCEAN_FLOOR_WG"), TEXT("OCEAN_FLOOR"), TEXT("MOTION_BLOCKING"), TEXT("MOTION_BLOCKING_NO_LEAVES") }; const FString Map = Q.Str(TEXT("heightmap")); for (int32 I = 0; I < 6; ++I) if (Map == Maps[I]) return !Q.W.Top || Q.From.Y < Q.W.Top(I, Q.From.X, Q.From.Z); return true; }
bool Holds(const FNbtTag* P, const FMCRuleWorld& W, const FIntVector& From)
{
	using FTest = bool (*)(const FAsk&); static const TMap<FString, FTest> Tests = {
		{ TEXT("matching_blocks"), [](const FAsk& Q) { return BlockIn(Q.Get(TEXT("blocks")), Q.S); } }, { TEXT("matching_block_tag"), [](const FAsk& Q) { FString Tag = Q.Str(TEXT("tag")); Tag.RemoveFromStart(TEXT("#")); return MCBlockRules::HasTag(Q.S, *Plain(Tag)); } },
		{ TEXT("matching_fluids"), [](const FAsk& Q) { static const TCHAR* const Fluids[] = { TEXT("empty"), TEXT("water"), TEXT("lava") }; const FMCPhysState& F = FMCPhysicsData::Get().State(Q.S); return IdIn(Q.Get(TEXT("fluids")), TEXT("minecraft:fluid"), F.Fluid, Fluids[FMath::Min<int32>(F.Fluid, 2)]) && FluidLike(F, Q.Get(TEXT("state"))); } },
		{ TEXT("matching_biomes"), [](const FAsk& Q) { const TCHAR* const Biomes = TEXT("minecraft:worldgen/biome"); const int32 B = Q.W.Biome ? Q.W.Biome(Q.From.X, Q.From.Y, Q.From.Z) : -1; return IdIn(Q.Get(TEXT("biomes")), Biomes, B, MCEntity_RegistryName(Biomes, B)); } },
		{ TEXT("all_of"), [](const FAsk& Q) { if (const FNbtTag* L = Q.Get(TEXT("predicates"))) for (const auto& E : L->List) if (!Holds(E.Get(), Q.W, Q.From)) return false; return true; } }, { TEXT("any_of"), [](const FAsk& Q) { if (const FNbtTag* L = Q.Get(TEXT("predicates"))) for (const auto& E : L->List) if (Holds(E.Get(), Q.W, Q.From)) return true; return false; } },
		{ TEXT("not"), [](const FAsk& Q) { return !Holds(Q.Get(TEXT("predicate")), Q.W, Q.From); } }, { TEXT("solid"), [](const FAsk& Q) { return MCBlockRules::Solid(Q.S); } }, { TEXT("replaceable"), [](const FAsk& Q) { return MCBlockRules::Air(Q.S) || MCAmbientParticles::IsReplaceable(Q.S); } }, { TEXT("inside_world_bounds"), [](const FAsk& Q) { return Q.W.Inside(Q.At.Y); } },
		{ TEXT("has_sturdy_face"), [](const FAsk& Q) { const FString To = Q.Str(TEXT("direction")); for (int32 I = 0; I < 6; ++I) if (To == SideNames[I]) return MCBlockRules::Sturdy(Q.S, I); return false; } }, { TEXT("unobstructed"), [](const FAsk& Q) { return !Q.W.Clear || Q.W.Clear(Q.From); } },
		{ TEXT("height_range"), [](const FAsk& Q) { return Q.From.Y >= Height(Q.Get(TEXT("min_inclusive")), Q.W) && Q.From.Y <= Height(Q.Get(TEXT("max_inclusive")), Q.W); } }, { TEXT("would_survive"), Survives }, { TEXT("volume_match"), Every }, { TEXT("below_heightmap"), BelowTop } };
	if (!P) return true; const FIntVector At = From + Offset(P->Find(TEXT("offset"))); const FTest* T = Tests.Find(Plain(MCReg_Str(P, TEXT("type")))); return !T || (*T)(FAsk{ P, W, From, At, W.At(At) });
}
bool Gives(const FNbtTag* V, const FMCRuleWorld& W, const FIntVector& At, int32 Depth = 0) // whether a block comes out of it at all; which one the server decides
{
	if (!V || Depth > 8) return false; if (V->Type == ENbtType::String) { const FNbtTag* D = MCReg_Find(TEXT("block_state_provider"), V->Str); return !D || Gives(D, W, At, Depth + 1); } const FString T = Plain(MCReg_Str(V, TEXT("type"))); if (T == TEXT("random_block")) { const FNbtTag* B = V->Find(TEXT("blocks")); return B && (B->Type != ENbtType::List || B->List.Num()); }
	if (T != TEXT("rule_based")) return true; if (const FNbtTag* R = V->Find(TEXT("rules"))) for (const auto& E : R->List) if (E && Holds(E->Find(TEXT("if_true")), W, At) && Gives(E->Find(TEXT("then")), W, At, Depth + 1)) return true; return Gives(V->Find(TEXT("fallback")), W, At, Depth + 1);
}
FMCToolUse ByPack(const FNbtTag& Data, const FMCToolTarget& T)
{
	static const TMap<FString, int32> Effects = { { TEXT("scrape"), Scrapes }, { TEXT("wax_off"), WaxOff }, { TEXT("wax_on"), WaxOn } }; for (const auto& X : Data.List)
	{
		const FNbtTag* Not = X ? X->Find(TEXT("disallowed_faces")) : nullptr; if (!X || (Not && Not->List.ContainsByPredicate([&T](const TUniquePtr<FNbtTag>& E) { return E && E->Str == SideNames[FMath::Clamp(T.Face, 0, 5)]; })) || !Gives(X->Find(TEXT("block_state_provider")), *T.World, T.Pos)) continue;
		FMCToolUse R = Works(*MCReg_Sound(X.Get(), TEXT("sound")), Effects.FindRef(MCReg_Str(X.Get(), TEXT("particle")))); R.bChestHalf = MCReg_Str(X.Get(), TEXT("transform_type")) == TEXT("copper_chest"); R.Consume = MCReg_Num(X.Get(), TEXT("consume_on_use"), 1) != 0; return R;
	}
	return FMCToolUse();
}
}

FMCToolUse MCToolUse_On(const FString& Item, const FString& Block, const TMap<FString, FString>& Props, const FMCToolTarget* T)
{
	enum class ETool : uint8 { None, Axe, Shovel, Hoe, Wax }; static const TMap<FString, ETool> ByName = { { TEXT("minecraft:axe"), ETool::Axe }, { TEXT("minecraft:shovel"), ETool::Shovel }, { TEXT("minecraft:hoe"), ETool::Hoe }, { TEXT("minecraft:honeycomb"), ETool::Wax } }; const bool bSign = Block.EndsWith(TEXT("_sign")) && Props.Contains(TEXT("maybuild"));
	if (T) // what the item does by itself, or what a pack says instead
	{
		const TCHAR* const Own = Item.EndsWith(TEXT("_axe")) ? TEXT("minecraft:axe") : Item.EndsWith(TEXT("_shovel")) ? TEXT("minecraft:shovel") : Item.EndsWith(TEXT("_hoe")) ? TEXT("minecraft:hoe") : Item == TEXT("honeycomb") ? TEXT("minecraft:honeycomb") : TEXT(""); const FString Name = T->Transformer.IsEmpty() ? Own : T->Transformer; const FNbtTag* Pack = Name.IsEmpty() ? nullptr : MCReg_Find(TEXT("block_transformer"), Name); if (Pack && Pack->Type != ENbtType::List) Pack = nullptr;
		if (Own == FString(TEXT("minecraft:shovel")) && !T->bSneaking && Block.EndsWith(TEXT("campfire")) && Props.FindRef(TEXT("lit")) == TEXT("true")) { FMCToolUse R = Works(); R.KeepProps.Add(TEXT("lit"), TEXT("false")); return R; } // puts it out
		const ETool Tool = ByName.FindRef(Name); if (Pack || Name != Own || (Tool != ETool::None && Tool != ETool::Wax)) { if (T->bBlockingIntent) return FMCToolUse(); if (Pack) return ByPack(*Pack, *T); switch (Tool) { case ETool::Axe: return Axe(Block); case ETool::Shovel: return Shovel(Block, *T); case ETool::Hoe: return Hoe(Block, *T); case ETool::Wax: break; default: return FMCToolUse(); } }
		if (Tool == ETool::Wax && !bSign) return Honeycomb(Block);
	}
	if (bSign) { const bool bPaints = Item.EndsWith(TEXT("_dye")) || Item.EndsWith(TEXT("ink_sac")) || Item == TEXT("honeycomb"); FMCToolUse R; R.bSuccess = true; R.bSwing = Props.FindRef(TEXT("waxed")) == TEXT("true") || (bPaints && Props.FindRef(TEXT("maybuild")) == TEXT("true")); return R; } if (!T) return FMCToolUse();
	if (Item == TEXT("flint_and_steel") || Item == TEXT("fire_charge")) return Lighter(Block, Props, *T); if (Item == TEXT("shears")) return Shears(Block, Props); if (Item == TEXT("bone_meal")) return BoneMeal(*T);
	const bool bOpens = Item == TEXT("ender_eye") && Block == TEXT("end_portal_frame") && Props.FindRef(TEXT("eye")) != TEXT("true"), bMarks = (Item == TEXT("map") || Item == TEXT("filled_map")) && Block.EndsWith(TEXT("_banner")); return bOpens || bMarks || Item.EndsWith(TEXT("_spawn_egg")) ? Works() : FMCToolUse();
}
