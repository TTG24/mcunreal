// MCGrowth.cpp: what bone meal does something to. Saplings, azaleas and mushrooms are missing on purpose: whether they grow only the server knows, so nothing is shown before it answers.
#include "Player/MCBlockRules.h"
#include "World/MCBlock.h"
#include "World/MCBlockRegistry.h"

using namespace MCBlk;

namespace
{
struct FPlant
{
	const FMCRuleWorld& W; const FIntVector P; const FB B;
	FB At(const FIntVector& Q) const { return { W.At(Q) }; } FB To(int32 D) const { return At(P + Step[D]); } bool Room(const FIntVector& Q) const { return W.Inside(Q.Y) && At(Q).Air(); } bool Room(int32 D) const { return Room(P + Step[D]); }
	template<typename F> FIntVector Along(int32 D, F Goes, int32 Most = 4096) const { FIntVector Q = P + Step[D]; while (Most-- > 0 && Goes(At(Q))) Q += Step[D]; return Q; } // the first place that is no longer part of it
	static bool Sticks(FB To, int32 D) { return To.Firm(Back(D)) || To.FullSide(Back(D)); } bool Holds(const FIntVector& Q, int32 D) const { return Sticks(At(Q + Step[D]), D); }
};

bool Vine(const FPlant& G) // grows at its tip, wherever it is touched
{
	const bool bUp = !G.B.Name().StartsWith(TEXT("weeping")), bWet = G.B.Name().StartsWith(TEXT("kelp")); FIntVector Tip = G.P; if (G.B.Is(EF::ShootBody)) { Tip = G.Along(bUp, [&G](FB O) { return O.Same(G.B); }); if (!G.At(Tip).Is(*G.B.Name().LeftChop(6))) return false; }
	Tip += Step[bUp]; return bWet ? G.W.Inside(Tip.Y) && G.At(Tip).Is(TEXT("water")) : G.Room(Tip);
}
bool Bamboo(const FPlant& G)
{
	const auto Same = [&G](FB O) { return O.Same(G.B); }; const FIntVector Over = G.Along(Up, Same, 16), Under = G.Along(Down, Same, 16); return Over.Y - Under.Y - 1 < 16 && G.At(Over + Step[Down]).Num(TEXT("stage")) != 1 && G.Room(Over);
}
bool BigLeaf(const FPlant& G)
{
	const FIntVector Leaf = G.B.Is(EF::BigLeaf) ? G.P : G.Along(Up, [&G](FB O) { return O.Same(G.B); }), Over = Leaf + Step[Up]; const FB O = G.At(Over); return G.At(Leaf).Is(EF::BigLeaf) && G.W.Inside(Over.Y) && (O.Air() || O.Is(TEXT("water")) || O.Is(EF::SmallLeaf));
}
template<bool bDry> bool Spreads(const FPlant& G) { for (const int32 D : Round) { const FIntVector Q = G.P + Step[D]; if (G.At(Q).Air() && G.At(Q + Step[Down]).Tag(bDry ? TEXT("supports_dry_vegetation") : TEXT("supports_vegetation"))) return true; } return false; }

bool Lichen(const FPlant& G) // from each side it covers on to the next one: in the same place, on the block beside, or round the corner
{
	const auto Takes = [&G](const FIntVector& Q, int32 D) { const FB O = G.At(Q); return (O.Air() || (O.Same(G.B) && !O.On(Named[D])) || (O.Is(TEXT("water")) && !O.Num(TEXT("level")))) && G.Holds(Q, D); };
	for (int32 On = 0; On < 6; ++On) if (G.B.On(Named[On])) for (int32 D = 0; D < 6; ++D) if (Line(D) != Line(On) && !G.B.On(Named[D])) if (const FIntVector Q = G.P + Step[D]; Takes(G.P, D) || Takes(Q, On) || Takes(Q + Step[On], Back(D))) return true; return false;
}
bool MossCarpet(const FPlant& G) // climbs one up the walls that it already touches
{
	const FIntVector Q = G.P + Step[Up]; const FB Was = G.At(Q), Over = G.At(Q + Step[Up]); const bool bThere = Was.Same(G.B); if (!G.B.On(TEXT("bottom")) || (bThere ? Was.On(TEXT("bottom")) : !Was.GivesWay())) return false; bool bClimbs = false, bNew = !bThere;
	for (const int32 D : Round)
	{
		const TCHAR *const S = Named[D], *Now = TEXT("none"); if (!G.B.Says(S, TEXT("none")) && G.Holds(Q, D)) { Now = Over.Same(G.B) && !Over.On(TEXT("bottom")) && !Over.Says(S, TEXT("none")) ? TEXT("tall") : TEXT("low"); bClimbs = true; } bNew |= !Was.Says(S, Now);
	}
	return bClimbs && bNew;
}
bool Pitcher(const FPlant& G) // asked about its lower half
{
	const auto Low = [&G](FB O) { return O.Same(G.B) && O.Says(TEXT("half"), TEXT("lower")); }; const FIntVector Q = Low(G.B) ? G.P : G.P + Step[Down], Over = Q + Step[Up]; const FB B = G.At(Q), O = G.At(Over); const int32 Age = B.Num(TEXT("age")); return Low(B) && Age < 4 && G.W.Light(Q.X, Q.Y, Q.Z) >= 8 && G.W.Inside(Over.Y) && (Age < 2 || O.Air() || O.Same(B)); // from its third step on it is two blocks high
}
bool Netherrack(const FPlant& G)
{
	const FB Over = G.To(Up); const FMCBlockState* S = GMCBlockRegistry.GetState(Over.Id); if (Over.Id && !(S && S->Flags & GMCBlockModels::MCOF_SKY_DOWN)) return false; for (int32 I = 0; I < 27; ++I) if (G.At(G.P + FIntVector(I % 3 - 1, I / 3 % 3 - 1, I / 9 - 1)).Tag(TEXT("nylium"))) return true; return false;
}

using FGrows = bool (*)(const FPlant&); const struct { const TCHAR* Names; FGrows Grows; } Rules[] =
{
	{ TEXT("pink_petals wildflowers short_dry_grass sunflower lilac rose_bush peony torchflower_crop"), [](const FPlant&) { return true; } },
	{ TEXT("wheat carrots potatoes beetroots melon_stem pumpkin_stem sweet_berry_bush cocoa shelf_mushroom"), [](const FPlant& G) { const FSetting* Age = G.B.Key(TEXT("age")); return Age && G.B.Index(*Age) + 1 < Age->Values.Num(); } },
	{ TEXT("bamboo_sapling grass_block warped_nylium crimson_nylium"), [](const FPlant& G) { return G.Room(Up); } }, { TEXT("moss_block pale_moss_block"), [](const FPlant& G) { return G.To(Up).Air(); } }, { TEXT("short_grass fern"), [](const FPlant& G) { return G.Room(Up) && G.To(Down).Tag(TEXT("supports_vegetation")); } },
	{ TEXT("rooted_dirt"), [](const FPlant& G) { return G.Room(Down); } }, { TEXT("mangrove_leaves"), [](const FPlant& G) { return G.To(Down).Air(); } }, { TEXT("pale_hanging_moss"), [](const FPlant& G) { return G.Room(G.Along(Down, [&G](FB O) { return O.Same(G.B); })); } },
	{ TEXT("bush red_shrub firefly_bush"), Spreads<false> }, { TEXT("tall_dry_grass"), Spreads<true> }, { TEXT("glow_lichen"), Lichen }, { TEXT("pale_moss_carpet"), MossCarpet }, { TEXT("bamboo"), Bamboo }, { TEXT("big_dripleaf big_dripleaf_stem"), BigLeaf },
	{ TEXT("kelp kelp_plant twisting_vines twisting_vines_plant weeping_vines weeping_vines_plant"), Vine }, { TEXT("cave_vines cave_vines_plant"), [](const FPlant& G) { return !G.B.On(TEXT("berries")); } }, { TEXT("mangrove_propagule"), [](const FPlant& G) { return !G.B.On(TEXT("hanging")) || G.B.Num(TEXT("age")) != 4; } },
	{ TEXT("warped_fungus"), [](const FPlant& G) { return G.W.Inside(G.P.Y + 1) && G.To(Down).Is(TEXT("warped_nylium")); } }, { TEXT("crimson_fungus"), [](const FPlant& G) { return G.W.Inside(G.P.Y + 1) && G.To(Down).Is(TEXT("crimson_nylium")); } }, { TEXT("netherrack"), Netherrack }, { TEXT("pitcher_crop"), Pitcher },
	{ TEXT("sea_pickle"), [](const FPlant& G) { return G.B.On(TEXT("waterlogged")) && G.To(Down).Tag(TEXT("coral_blocks")); } }, { TEXT("seagrass"), [](const FPlant& G) { return G.To(Up).Is(TEXT("water")); } },
	{ TEXT("small_dripleaf"), [](const FPlant& G) { const bool bLow = G.B.Says(TEXT("half"), TEXT("lower")); const FB O = G.To(bLow ? Up : Down); return O.Same(G.B) && O.Says(TEXT("half"), bLow ? TEXT("upper") : TEXT("lower")); } },
};
}

bool MCBlockRules::Bonemeal(const FMCRuleWorld& W, const FIntVector& Pos)
{
	static TMap<int32, FGrows> By; if (!By.Num()) for (const auto& R : Rules) FKinds::Get().Find(R.Names, [&R](int32 Nr) { By.Add(Nr, R.Grows); }); const FB B{ W.At(Pos) }; const FGrows* Grows = By.Find(B.Nr()); return Grows && (*Grows)({ W, Pos, B });
}
