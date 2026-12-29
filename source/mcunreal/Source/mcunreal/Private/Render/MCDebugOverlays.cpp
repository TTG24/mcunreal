#include "Render/MCDebugOverlays.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityMotion.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCEnvAttributeScreen.h"
#include "Gui/MCHud.h"
#include "Net/MCChunk.h"
#include "Net/MCConnection.h"
#include "Net/MCServerPacks.h"
#include "Player/MCBody.h"
#include "Player/MCPhysics.h"
#include "Player/MCSolids.h"
#include "Render/MCGizmo.h"
#include "Render/MCSectionGraph.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
struct FDebugScene
{
	FMCGizmoDraw& G; UWorld* World; UMCConnection& C; FIntVector Cell, Feet; // the block of the camera, and of the player
	uint32 State(const FIntVector& B) const { return C.GetBlockStateAt(B.X, B.Y, B.Z); } const FMCPhysState& Phys(const FIntVector& B) const { return FMCPhysicsData::Get().State(State(B)); }
	const FMCChunk* Chunk(int32 X, int32 Z) const { return C.Chunks.Find(UMCWorldManager::ChunkKey(X, Z)); } FMCPhysWorld Solid() const { FMCPhysWorld W; W.GetState = [this](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); }; return W; }
	FMCVisitor Me() const { FMCVisitor Who; Who.Feet = GMCPlayer.Pos.Y; Who.Fell = GMCPlayer.FallDistance; Who.bSneaks = GMCPlayer.bCrouching; Who.bSoftBoots = GMCPlayer.bLeatherBoots; return Who; }
};
template<typename F> void EachAround(const FIntVector& Mid, int32 Far, F Do) { for (int32 X = -Far; X <= Far; ++X) for (int32 Y = -Far; Y <= Far; ++Y) for (int32 Z = -Far; Z <= Far; ++Z) Do(Mid + FIntVector(X, Y, Z)); }
uint32 Mix(uint32 A, uint32 B, float T) { uint32 Out = 0; for (int32 S = 0; S < 32; S += 8) { const int32 P = A >> S & 255, Q = B >> S & 255; Out |= (uint32)(P + FMath::FloorToInt32(T * (Q - P))) << S; } return Out; }

void EachBox(const FMCVoxelShape& S, const FVector& At, TFunctionRef<void(const FBox3d&)> Do) // a shape as few boxes
{
	if (S.IsEmpty()) return; const FIntVector N(S.C[0].Num() - 1, S.C[1].Num() - 1, S.C[2].Num() - 1); TSet<FIntVector> Done; auto Free = [&](int32 X, int32 Y, int32 Z) { return S.IsFull(X, Y, Z) && !Done.Contains(FIntVector(X, Y, Z)); };
	for (int32 Y = 0; Y < N.Y; ++Y) for (int32 X = 0; X < N.X; ++X) for (int32 Z = 0; Z < N.Z; ++Z) if (Free(X, Y, Z))
	{
		FIntVector End(X + 1, Y + 1, Z + 1); auto All = [&](int32 X0, int32 X1, int32 Y0, int32 Y1, int32 Z0, int32 Z1) { for (int32 A = X0; A < X1; ++A) for (int32 B = Y0; B < Y1; ++B) for (int32 C = Z0; C < Z1; ++C) if (!Free(A, B, C)) return false; return true; }; // grows along z, then x, then y
		while (End.Z < N.Z && Free(X, Y, End.Z)) ++End.Z; while (End.X < N.X && All(End.X, End.X + 1, Y, Y + 1, Z, End.Z)) ++End.X; while (End.Y < N.Y && All(X, End.X, End.Y, End.Y + 1, Z, End.Z)) ++End.Y;
		for (int32 A = X; A < End.X; ++A) for (int32 B = Y; B < End.Y; ++B) for (int32 C = Z; C < End.Z; ++C) Done.Add(FIntVector(A, B, C)); Do(FBox3d(At + FVector(S.C[0][X], S.C[1][Y], S.C[2][Z]), At + FVector(S.C[0][End.X], S.C[1][End.Y], S.C[2][End.Z])));
	}
}

// ------------------------------------------------------------ blocks
void Water(const FDebugScene& S)
{
	EachAround(S.Feet, 10, [&](const FIntVector& B) { const FMCPhysState& P = S.Phys(B); if (P.Fluid != 1) return; const double High = S.Phys(B + FIntVector(0, 1, 0)).Fluid == 1 ? 1 : P.Amount / 9.0; const FVector O(B); S.G.Fill(O + FVector(0.01), O + FVector(0.99, High, 0.99), 0x2600FF00); S.G.Text(FString::FromInt(P.Amount), O + FVector(0.5, High, 0.5), 0xFF000000); });
}
void Heights(const FDebugScene& S) // one colour for every map of heights
{
	static const uint32 Inks[] = { 0xFFFFFF00, 0xFF00B200, 0xFFFF00FF, 0xFF00007F, 0xFF004C4C, 0xFF007F7F }; constexpr double Thin = 0.09375; for (int32 X = -2; X <= 2; ++X) for (int32 Z = -2; Z <= 2; ++Z)
	{
		const FIntPoint At((S.Cell.X >> 4) + X, (S.Cell.Z >> 4) + Z); const FMCChunk* C = S.Chunk(At.X, At.Y); if (!C) continue; for (int32 Kind = 0; Kind < 6; ++Kind) if (C->HasHeightmap(Kind)) for (int32 I = 0; I < 256; ++I) { const FVector O(At.X * 16 + (I & 15), C->GetHeightmap(Kind, I & 15, I >> 4) + Kind * Thin, At.Y * 16 + (I >> 4)); S.G.Fill(O + FVector(0.25, 0, 0.25), O + FVector(0.75, Thin, 0.75), Inks[Kind]); }
	}
}
void SolidFaces(const FDebugScene& S)
{
	const FMCPhysWorld W = S.Solid(); const FMCVisitor Me = S.Me(); EachAround(S.Cell, 6, [&](const FIntVector& B)
	{
		const FMCPhysState& P = S.Phys(B); FVector At; const FMCVoxelShape& Shape = MCBody::ShapeAt(W, B, Me, At); EachBox(Shape, At, [&](const FBox3d& Tight)
		{
			const FBox3d Box = Tight.ExpandBy(0.002); const FVector &L = Box.Min, &H = Box.Max; for (int32 Side = 0; Side < 6; ++Side) if (P.Sturdy(Side)) { const int32 Axis = Side < 2 ? 1 : Side < 4 ? 2 : 0, U = (Axis + 1) % 3, V = (Axis + 2) % 3; FVector A = L; A[Axis] = Side & 1 ? H[Axis] : L[Axis]; FVector C1 = A, C2 = A, C3 = A; C1[U] = C2[U] = H[U]; C2[V] = C3[V] = H[V]; S.G.Face(A, C1, C2, C3, 0x80FF0000); }
		});
	});
}
void Collision(const FDebugScene& S)
{
	FMCPhysWorld W = S.Solid(); MCSolids_Fill(W, S.C); TArray<FMCObstacle> All; MCBody::Obstacles(W, GMCPlayer.Bounds().ExpandBy(6), S.Me(), All); for (const FMCObstacle& O : All) if (O.Shape) EachBox(*O.Shape, O.At, [&](const FBox3d& B) { S.G.Stroke(B.Min, B.Max, 0xFFFFFFFF); });
}
void Footholds(const FDebugScene& S) // the blocks that carry things, red for the player, green for others
{
	const FMCPhysWorld W = S.Solid(); FMCVisitor Plain; auto Mark = [&](const FIntVector& B, double Pad, uint32 Ink) { const FVector O(B); S.G.Stroke(O - FVector(2 * Pad), O + FVector(1 + 2 * Pad), (Ink & 0xFFFFFF) | 0x66000000); Plain.Feet = -1e9; FVector At; const FMCVoxelShape& Shape = MCBody::ShapeAt(W, B, Plain, At); EachBox(Shape, At, [&](const FBox3d& Box) { S.G.Stroke(Box.Min, Box.Max, Ink); }); };
	auto Show = [&](FMCFoothold& F, const FBox3d& Box, const FVector& Pos, bool bStands, const FVector& Moved, double Pad, uint32 Ink) { FMCVisitor Who; Who.Feet = Pos.Y; F.Find(W, Box, Pos, bStands, Moved, Who); if (!F.bHas) return; Mark(F.Block, 0.02 + Pad, Ink); const FIntVector Moves = F.Below(W, Pos, 0.2f); if (Moves != F.Block) Mark(Moves, 0.04 + Pad, 0xFF00FFFF); }; // blue-green: the block whose ground it feels
	static FMCFoothold Mine; static TMap<int32, FMCFoothold> Theirs; Show(Mine, GMCPlayer.Bounds(), GMCPlayer.Pos, GMCPlayer.bOnGround, GMCPlayer.Delta, 0, 0xFFFF0000); const FBox3d Near = GMCPlayer.Bounds().ExpandBy(16);
	for (const auto& Pair : S.C.EntityStore.Entities) { const FMCEntityRecord& E = Pair.Value; const FMCMetaValue* Flags = E.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID); if (Flags && Flags->IntVal & 32) continue; FVector Lo, Hi; const FBox3d Box = MCEntity_WorldBox(E, Lo, Hi) ? FBox3d(Lo, Hi) : MCBody::Stand(E.Pos, MCEntity_Box(E)); if (Box.Intersect(Near)) Show(Theirs.FindOrAdd(E.Eid), Box, E.Pos, E.bOnGround, FVector::ZeroVector, FMath::Frac(E.Eid * 0.6180339887) * 0.02, 0xFF00FF00); }
}

// ------------------------------------------------------------ light
enum class ELit : uint8 { Has, Dark, Missing }; // what the server sent for a section: data, only that it is empty, or nothing
ELit SkyOf(const FDebugScene& S, const FIntVector& Section) { const FMCChunk* C = S.Chunk(Section.X, Section.Z); const int32 I = C ? Section.Y - C->MinSectionY + 1 : -1; if (!C || !C->SkyLight.IsValidIndex(I)) return ELit::Missing; return C->SkyLight[I].bHasData ? ELit::Has : C->SkyLight[I].bPresent ? ELit::Dark : ELit::Missing; }
void Light(const FDebugScene& S, bool bSky)
{
	TSet<FIntVector> Sections; EachAround(S.Cell, 10, [&](const FIntVector& B)
	{
		const FIntVector In(B.X >> 4, B.Y >> 4, B.Z >> 4); bool bKnown; Sections.Add(In, &bKnown); if (!bKnown) S.G.Text(FString::FromInt((int32)SkyOf(S, In)), FVector(In * 16) + FVector(8), 0xFFFF0000, 4.8f); const FMCChunk* C = S.Chunk(In.X, In.Z); const int32 L = !C ? bSky ? 15 : 0 : bSky ? C->GetSkyLight(B.X & 15, B.Y, B.Z & 15) : C->GetBlockLight(B.X & 15, B.Y, B.Z & 15);
		if (L != (bSky ? 15 : 0)) S.G.Text(FString::FromInt(L), FVector(B) + FVector(0.5, bSky ? 0.25 : 0.5, 0.5), bSky ? Mix(0xFF0000FF, 0xFF00FFFF, L / 15.0f) : Mix(0xFFAA0000, 0xFFFFFF00, L / 15.0f)); // full sky and no block light are left out
	});
}
void BlockLight(const FDebugScene& S) { Light(S, false); } void SkyLight(const FDebugScene& S) { Light(S, true); }
void SkySections(const FDebugScene& S) // the borders between sections with and without data for the sky
{
	constexpr int32 Far = 10, N = 2 * Far + 1; const FIntVector Start(S.Feet.X >> 4, S.Feet.Y >> 4, S.Feet.Z >> 4); TArray<ELit> All; for (int32 X = -Far; X <= Far; ++X) for (int32 Y = -Far; Y <= Far; ++Y) for (int32 Z = -Far; Z <= Far; ++Z) All.Add(SkyOf(S, Start + FIntVector(X, Y, Z)));
	const FVector O = FVector(Start - FIntVector(Far)) * 16; auto Outline = [&](TFunctionRef<bool(ELit)> Is, uint32 Edge, uint32 Side)
	{
		auto Full = [&](const FIntVector& P) { return P.GetMin() >= 0 && P.GetMax() < N && Is(All[(P.X * N + P.Y) * N + P.Z]); }; MCGizmo_Edges(FIntVector(N), Full, [&](const FIntVector& From, const FIntVector& To) { S.G.Line(O + FVector(From) * 16, O + FVector(To) * 16, Edge); });
		for (int32 X = 0; X <= N; ++X) for (int32 Y = 0; Y <= N; ++Y) for (int32 Z = 0; Z <= N; ++Z) for (int32 Axis = 0; Axis < 3; ++Axis) { const FIntVector P(X, Y, Z); FIntVector Q = P; --Q[Axis]; if (Full(P) == Full(Q)) continue; FVector U = FVector::ZeroVector, V = U; U[(Axis + 1) % 3] = V[(Axis + 2) % 3] = 16; const FVector C = O + FVector(P) * 16; S.G.Face(C, C + U, C + U + V, C + V, Side); }
	};
	Outline([](ELit L) { return L == ELit::Has; }, 0xFFFFFFF0, 0x3FFFFFF0); Outline([](ELit L) { return L != ELit::Missing; }, 0xFF3F1F00, 0x1F3F1F00);
}

// ------------------------------------------------------------ sections of the world
const FVector Ways[] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
template<typename F> void EachSeen(const FDebugScene& S, F Do) { const UMCWorldManager* Map = S.World->GetSubsystem<UMCWorldManager>(); const FMCViewPlanes View = MCDebug_ViewPlanes(S.World->GetFirstPlayerController(), S.G.Eye); if (Map) for (const auto& N : MCSectionGraph::Update(S.C, *Map, View)) if (const FVector Lo = FVector(N.Key) * 16; N.Value.bFilled && View.Test(Lo, Lo + FVector(16))) Do(N.Value, Lo); }
void SectionPaths(const FDebugScene& S) { EachSeen(S, [&](const FMCSectionNode& N, const FVector& Lo) { const uint32 Ink = N.Step ? 0xFF000000 | (FLinearColor::MakeFromHSV8((uint8)(N.Step * 255 / 50), 230, 230).ToFColor(false).DWColor() & 0xFFFFFF) : 0xFF000000; for (int32 I = 0; I < 6; ++I) if (N.Source >> I & 1) S.G.Line(Lo + FVector(8), Lo + FVector(8) - Ways[I] * 16, Ink); }); } // from which section each one was reached
void SectionViews(const FDebugScene& S) { EachSeen(S, [&](const FMCSectionNode& N, const FVector& Lo) { bool bShut = false; for (int32 A = 0; A < 6; ++A) for (int32 B = 0; B < 6; ++B) if (!MCSectionGraph::CanSee(N, A, B)) { bShut = true; S.G.Line(Lo + FVector(8) + Ways[A] * 8, Lo + FVector(8) + Ways[B] * 8, 0xFFFF0000); } if (bShut) S.G.Fill(Lo + FVector(0.5), Lo + FVector(15.5), 0x33E5E500); }); } // red: these two sides cannot see each other
void SectionTree(const FDebugScene& S)
{
	const UMCWorldManager* Map = S.World->GetSubsystem<UMCWorldManager>(); if (!Map) return; const FMCViewPlanes View = MCDebug_ViewPlanes(S.World->GetFirstPlayerController(), S.G.Eye); MCSectionGraph::Update(S.C, *Map, View); TArray<FMCOctNode> All; MCSectionGraph::Octree(View, All); int32 Leaf = 0;
	for (const FMCOctNode& N : All) { if (N.Size == 1) S.G.Text(FString::FromInt(++Leaf), (N.Lo + N.Hi) / 2, N.bClose ? 0xFF00FF00 : 0xFFFFFFFF, 4.8f); auto Part = [&N](float V) { return (uint32)((FMath::Frac(V * (N.Size + 5)) * 0.9f + 0.1f) * 255); }; const FVector Pad(0.1 * N.Depth); S.G.Stroke(N.Lo + Pad, N.Hi - Pad, (N.bFull ? 0x66000000 : 0xFF000000) | Part(0.3f) << 16 | Part(0.8f) << 8 | Part(0.5f)); }
}
void ServerChunks(const FDebugScene& S) { if (GMCServerPacks.ServerKey != MCOwnWorldKey()) return; for (int32 X = -12; X <= 12; ++X) for (int32 Z = -12; Z <= 12; ++Z) { const FIntPoint C((S.Cell.X >> 4) + X, (S.Cell.Z >> 4) + Z); S.G.Text(S.Chunk(C.X, C.Y) ? TEXT("Client: ") : TEXT("Client: 0n/a"), FVector(C.X * 16 + 8, S.G.Eye.Y * 0.85, C.Y * 16 + 8), 0xFFFFFFFF, 2.4f); } }
void Surroundings(const FDebugScene& S) // the chosen value of the environment, around the camera
{
	const TArray<TPair<FString, FNbtTag>>* Biomes = GMCEnvAttrSelected.IsEmpty() || GMCHud.bReducedDebug ? nullptr : S.C.Registries.Find(TEXT("minecraft:worldgen/biome")); if (!Biomes) return; FString Name = GMCEnvAttrSelected; Name.RemoveFromStart(TEXT("minecraft:visual/")); const int32 Shape = MCEnvAttrShape(GMCEnvAttrSelected); const FMCEnvironment& Env = FMCEnvironment::Get();
	auto BiomeAt = [&](int32 X, int32 Y, int32 Z) -> const FString* { const FMCChunk* C = S.Chunk(X >> 4, Z >> 4); const int32 I = C ? C->GetBiomeId(X & 15, Y, Z & 15) : -1; return Biomes->IsValidIndex(I) ? &(*Biomes)[I].Key : nullptr; }; auto Byte = [](float V) { return (uint32)FMath::Clamp(FMath::FloorToInt32(V * 255), 0, 255); };
	for (int32 X = -16; X <= 16; ++X) for (int32 Z = -16; Z <= 16; ++Z)
	{
		const FVector O(S.Cell + FIntVector(X, -1, Z)); FMCEnvironment::FBiomeMix Here; FMCEnvironment::SampleBiomes(O + FVector(0.5), BiomeAt, Here); const FVector4f V = Env.ValueAt(Name, &Here); const uint32 Rgb = Byte(V.X) << 16 | Byte(V.Y) << 8 | Byte(V.Z), Ink = Shape == 3 ? 0x3F000000 | Rgb : Shape == 4 ? Byte(V.W) / 4 << 24 | Rgb : Shape == 0 ? V.X != 0 ? 0x3F00FF00 : 0x3FFF0000 : 0x3F808080; S.G.Fill(O + FVector(0.05), O + FVector(0.95, 0.1125, 0.95), Ink);
	}
}

struct FOverlay { const TCHAR* Entry; double Every; void (*Draw)(const FDebugScene&); bool bShown = false; double Last = 0; }; // Every: seconds until it is drawn anew
FOverlay Overlays[] = { { TEXT("visualize_water_levels"), 0.05, Water }, { TEXT("visualize_heightmap"), 0.05, Heights }, { TEXT("visualize_solid_faces"), 0.05, SolidFaces }, { TEXT("visualize_collision_boxes"), 0.1, Collision }, { TEXT("visualize_entity_supporting_blocks"), 0.1, Footholds }, { TEXT("visualize_block_light_levels"), 0.05, BlockLight }, { TEXT("visualize_sky_light_levels"), 0.05, SkyLight }, { TEXT("visualize_sky_light_sections"), 0.5, SkySections },
	{ TEXT("chunk_section_paths"), 0, SectionPaths }, { TEXT("chunk_section_visibility"), 0, SectionViews }, { TEXT("chunk_section_octree"), 0, SectionTree }, { TEXT("visualize_chunks_on_server"), 0, ServerChunks }, { TEXT("visualize_environment_attribute"), 0.05, Surroundings } };
}
void MCDebugOverlays_Draw(UWorld* W)
{
	static_assert((int32)EMCGizmo::Overlays + UE_ARRAY_COUNT(Overlays) <= (int32)EMCGizmo::Most); UMCConnection* C = W ? MCSound_Connection() : nullptr; const double Now = FPlatformTime::Seconds(); int32 Slot = -1;
	for (FOverlay& O : Overlays)
	{
		++Slot; if (!C || !GMCDebugEntries.IsEnabledByStatus(O.Entry)) { if (O.bShown && W) FMCGizmoDraw::Hide(W, EMCGizmo::Overlays, Slot); O.bShown = false; continue; } if (O.bShown && Now - O.Last < O.Every) continue; FMCGizmoDraw G; if (!G.Begin(W)) return; O.bShown = true; O.Last = Now; const FDebugScene S{ G, W, *C, MCBody::Cell(G.Eye), MCBody::Cell(GMCPlayer.Pos) }; O.Draw(S); G.End(W, EMCGizmo::Overlays, Slot);
	}
}
