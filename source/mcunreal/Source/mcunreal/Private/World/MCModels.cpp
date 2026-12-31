#include "World/MCModels.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCServerPacks.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCTextureUtil.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Util/MCDice.h"
#include "World/MCBlockRegistry.h"
#include "World/MCModModels.h"
#include "World/MCPackModels.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"
#include <atomic>

void MCBiomeColors_Again(); // World/MCBiomeColors.cpp
static std::atomic<const FMCModelStore*> Current{ nullptr }; static FCriticalSection Making; // replaced ones are never freed: a worker may still read them
static constexpr uint16 NoTile = 0xFFFF; static const TCHAR* const NoTexture = TEXT("missingno");
static bool ShowsWaterEdge(const FString& N) { return N.EndsWith(TEXT("stained_glass")) || N == TEXT("glass") || N == TEXT("tinted_glass") || N == TEXT("ice") || N == TEXT("frosted_ice") || N == TEXT("brittle_ice") || N == TEXT("blue_ice") || N == TEXT("slime_block") || N == TEXT("honey_block") || N.EndsWith(TEXT("copper_grate")); } // water next to these is seen through them, with a surface of its own
static int64 NumberOf(int32 X, int32 Y, int32 Z) // every place has one of its own; it chooses among several looks. The same as the server's
{
	const uint64 N = (uint64)(int64)(int32)((uint32)X * 3129871u) ^ (uint64)(int64)Z * 116129781ull ^ (uint64)(int64)Y; return (int64)(N * (N * 42317861ull + 11)) >> 16;
}
const FMCModelStore& FMCModelStore::Get() { if (const FMCModelStore* S = Current) return *S; FScopeLock L(&Making); if (!Current) { FMCModelStore* New = new FMCModelStore(); New->Load(); Current = New; } return *Current; }

// ---- what a block looks like at a place ----

bool FMCModelStore::ShouldRenderFace(const FMCRenderState& S, const FMCRenderState& N, int32 Dir) const // N: the neighbour on that side
{
	enum : uint8 { Nothing, LikeGlass, LikeIce, LikePane, LikeBars, LikeRoots }; enum : uint16 { Open, Full }; const int32 Back = Dir ^ 1; const uint16 Theirs = N.Occlusion[Back], Mine = S.Occlusion[Dir]; const bool bSame = N.Block == S.Block, bUpright = Dir < 2; if (Theirs == Full) return false;
	if (S.Skip == LikeGlass && bSame) return false; if (S.Skip == LikeIce && N.Connect & 128) return false; if (S.Skip == LikeRoots && bSame && bUpright) return false; if (S.Skip == LikePane || S.Skip == LikeBars) if (bSame || (S.Skip == LikeBars && N.Skip == LikeBars)) if (bUpright || (S.Connect >> (Dir - 2) & N.Connect >> (Back - 2) & 1)) return false; // panes that hold on to each other have no side there
	if (Theirs == Open || Mine == Open) return true; const int32 Both = Mine * NumShapes + Theirs; return Join[Both >> 3] >> (Both & 7) & 1;
}
void FMCModelStore::Collect(const FMCStateModel& M, const FMCRenderState& S, int32 X, int32 Y, int32 Z, TArray<const FMCModelPart*, TInlineAllocator<8>>& Out) const
{
	if (!M.bChooses) { for (const FMCStateModel::FGroup& G : M.Groups) Out.Add(&Parts[G.Entries[0].Part]); return; } // most have one look only
	FMCDice Dice(NumberOf(X + S.SeedOffset[0], Y + S.SeedOffset[1], Z + S.SeedOffset[2])); const int64 Again = M.bMultipart ? Dice.Long() : 0; for (const FMCStateModel::FGroup& G : M.Groups) { if (M.bMultipart) Dice.Start(Again); int32 I = 0; if (G.Entries.Num() > 1) for (int32 Left = Dice.Below(G.Total); Left >= G.Entries[I].Weight; ++I) Left -= G.Entries[I].Weight; Out.Add(&Parts[G.Entries[I].Part]); }
}
FVector3f FMCModelStore::Offset(const FMCRenderState& S, int32 X, int32 Z) // flowers and grass do not stand in rows: every column has its own small shift, one of sixteen each way
{
	if (!S.OffsetType) return FVector3f::ZeroVector; const int64 Place = NumberOf(X, 0, Z); auto Part = [Place](int32 Bit) { return (float)(Place >> Bit & 15) / 15; }; auto Side = [&](int32 Bit) { return (float)FMath::Clamp((Part(Bit) - 0.5) / 2, (double)-S.MaxH, (double)S.MaxH); }; return FVector3f(Side(0), S.OffsetType == 2 ? (Part(4) - 1) * S.MaxV : 0, Side(8));
}
void FMCStateModel::Count(const FMCModelPart& P) { bAnyQuads |= P.Quads.Num() > 0; for (const FMCBakedQuad& Q : P.Quads) bHides &= Q.Cull >= 0; }

// ---- reading them ----

void FMCModelStore::Lift(FMCModelPart& P) // a layer over another one, like the green edge of grass, lies a thousandth of a block in front of it: at the same depth the engine shows its holes too
{
	for (int32 I = 1; I < P.Quads.Num(); ++I) { FMCBakedQuad& Q = P.Quads[I]; const int32 A = Q.Dir < 2 ? 1 : Q.Dir < 4 ? 2 : 0; int32 Under = 0; for (int32 K = 0; K < I; ++K) { const FMCBakedQuad& O = P.Quads[K]; Under += O.Dir == Q.Dir && O.Tile != Q.Tile && FMath::Abs(O.Pos[A] - Q.Pos[A]) < 0.01f && FMath::Abs(O.Pos[A + 6] - Q.Pos[A + 6]) < 0.01f; } const float By = 0.001f * Under * (Q.Dir & 1 ? 1 : -1); for (int32 K = 0; K < 4; ++K) Q.Pos[K * 3 + A] += By; }
}
void FMCModelStore::FillUV(FMCBakedQuad& Q, const float U[4], const float V[4]) // a hair inwards, so that no pixel at an edge reads the next picture
{
	FVector2f From(0), To(0); if (Q.Tile != NoTile) MCAtlas().FrameUV(Q.Tile, 0, From.X, From.Y, To.X, To.Y); FVector2f Mid(0); for (int32 K = 0; K < 4; ++K) Mid += FVector2f(U[K], V[K]) / 4; for (int32 K = 0; K < 4; ++K) { const FVector2f At = From + FMath::Lerp(FVector2f(U[K], V[K]), Mid, 0.0005f) * (To - From); Q.AU[K] = At.X; Q.AV[K] = At.Y; }
}
void FMCModelStore::Load()
{
	MC_MEM("Models"); const double Start = FPlatformTime::Seconds(); States.SetNum(1); TArray<uint8> File; if (!FFileHelper::LoadFileToArray(File, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcmodels.bin"))) || File.Num() < 64 || FMemory::Memcmp(File.GetData(), "MCM1", 4)) { UE_LOG(LogMCUnreal, Error, TEXT("MODELS: cannot use mcmodels.bin")); return; }
	const uint8 *At = &File[4], *const End = File.GetData() + File.Num(); const auto Get = [&](auto& V) { if (End - At >= (int64)sizeof(V)) { FMemory::Memcpy(&V, At, sizeof(V)); At += sizeof(V); } else { FMemory::Memzero(V); At = End; } }; const auto Fill = [&](auto&... V) { (Get(V), ...); }; const auto Many = [&](auto Kind) { Get(Kind); return FMath::Clamp<int32>(Kind, 0, (int32)(End - At)); }; const auto Yes = [&] { return Many(uint8(0)) != 0; };
	TMap<FString, int32> TileOf; for (int32 I = 0; I < GMCBlockRegistry.Tiles.Num(); ++I) TileOf.Add(GMCBlockRegistry.Tiles[I].Key, I); TArray<uint16> Tiles; int32 Lost = 0; for (int32 N = Many(int32(0)); N > 0; --N) { const int32 Long = Many(uint8(0)); const int32* T = TileOf.Find(FString::ConstructFromPtrSize((const UTF8CHAR*)At, Long)); At += Long; Lost += !T; Tiles.Add(T ? (uint16)*T : NoTile); }
	Parts.SetNum(Many(int32(0))); for (FMCModelPart& P : Parts)
	{
		P.bAO = Yes(); P.Quads.SetNum(Many(uint16(0))); for (FMCBakedQuad& Q : P.Quads) { uint16 Picture = 0; float Uv[8]; Fill(Q.Cull, Q.Dir, Q.Tint, Q.ShadeDir, Q.Emission, Q.Layer, Picture, Q.Pos, Uv); Q.Tile = Tiles.IsValidIndex(Picture) ? Tiles[Picture] : NoTile; const float U[] = { Uv[0], Uv[2], Uv[4], Uv[6] }, V[] = { Uv[1], Uv[3], Uv[5], Uv[7] }; FillUV(Q, U, V); } Lift(P);
	}
	Models.SetNum(Many(int32(0))); for (FMCStateModel& M : Models) { M.bMultipart = Yes(); M.Groups.SetNum(Many(uint8(0))); for (auto& G : M.Groups) { G.Entries.SetNum(Many(uint16(0))); for (auto& E : G.Entries) { uint16 Weight; Fill(E.Part, Weight); E.Weight = Weight; G.Total += Weight; M.Count(Parts[E.Part]); } M.bChooses |= G.Entries.Num() > 1; } }
	NumShapes = Many(int32(0)); const int32 Bytes = FMath::Min((NumShapes * NumShapes + 7) / 8, (int32)(End - At)); Join.Append(At, Bytes); At += Bytes;
	States.SetNum(FMath::Max(1, Many(int32(0)))); for (int32 I = 0; I < States.Num(); ++I) { FMCRenderState& S = States[I]; Fill(S.Model, S.Flags, S.LightEmission, S.Shade, S.Occlusion, S.SeedOffset, S.OffsetType, S.MaxH, S.MaxV, S.Skip, S.Connect, S.Block, S.Tint, S.Fluid, S.Amount, S.Falling, S.Cover); static_assert(sizeof(S.Tint) == 8); if (const FMCBlockState* B = GMCBlockRegistry.GetState((uint32)I)) if (B->Skip & 64 || ShowsWaterEdge(B->Name)) S.Flags |= FMCRenderState::WaterOverlay; }
	const auto& Mods = UMCBlockRegistry::Mods(); if (Mods.Num()) States.SetNum(FMath::Max(States.Num(), UMCBlockRegistry::ModsFrom() + Mods.Num())); for (int32 I = 0; I < Mods.Num(); ++I) // their looks come out of the jars, like those of a pack (Gather)
	{
		const FMCModState& M = Mods[I]; FMCRenderState& S = States[UMCBlockRegistry::ModsFrom() + I]; S.Flags = M.Flags; S.LightEmission = M.Light; S.Shade = M.Shade; for (int32 D = 0; D < 6; ++D) { const bool bFull = M.Sides >> D & 1; S.Occlusion[D] = bFull; S.Cover[D] = bFull ? 16 : 0; } S.OffsetType = M.Shifts; S.Skip = M.Skip; S.Connect = M.Connect; S.Block = M.Block; S.Fluid = M.Fluid; S.Amount = M.Amount; S.Falling = M.Falling;
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MODELS: %d states, %d models, %d parts, %d occlusion shapes, %d sprites not in atlas, %d bytes left, %.0f ms"), States.Num(), Models.Num(), Parts.Num(), NumShapes, Lost, (int32)(End - At), (FPlatformTime::Seconds() - Start) * 1000);
}

// ---- what the packs of now change ----

namespace
{
using FJson = TSharedPtr<FJsonObject>; using FJsonAny = TSharedPtr<FJsonValue>; using FProps = TMap<FString, FString>;
uint8 LayerFor(int32 Tile, const float (&Part)[4], bool bClear) { return bClear ? 2 : (uint8)MCAtlas_Transparency(Tile, Part[0], Part[1], Part[2], Part[3]); } bool AlwaysClear(const FString& N) { return N.Contains(TEXT("glass")) || N.StartsWith(TEXT("block/redstone_dust")); } // solid, with holes, or one sees through it
bool Fits(const FString& Choice, const FProps& Is) // "facing=east,open=true"
{
	TArray<FString> All; Choice.ParseIntoArray(All, TEXT(",")); for (const FString& One : All) { FString K, V; if (!One.Split(TEXT("="), &K, &V)) return false; const FString* Has = Is.Find(K); if (!Has || *Has != V) return false; } return true;
}
bool Holds(const FJsonObject& When, const FProps& Is) // {"north": "low|tall", "up": "!true"}, or a list of such under AND, OR
{
	for (const TCHAR* Word : { TEXT("OR"), TEXT("AND") }) { const TArray<FJsonAny>* L; if (!When.TryGetArrayField(Word, L)) continue; const bool bAny = Word[0] == 'O'; for (const FJsonAny& E : *L) { const FJson* O; if ((E->TryGetObject(O) && Holds(**O, Is)) == bAny) return bAny; } return !bAny; }
	for (const auto& Pair : When.Values)
	{
		const FJsonAny& V = Pair.Value; const FString* Has = Is.Find(FString(Pair.Key)); FString Text; if (!Has) return false; if (V->Type == EJson::Boolean) Text = V->AsBool() ? TEXT("true") : TEXT("false"); else if (V->Type == EJson::Number) Text = FString::FromInt((int32)V->AsNumber()); else if (!V->TryGetString(Text)) return false;
		TArray<FString> May; Text.ParseIntoArray(May, TEXT("|")); if (!May.ContainsByPredicate([Has](const FString& M) { return M[0] == '!' ? *Has != M.Mid(1) : *Has == M; })) return false;
	}
	return true;
}
bool Speaks(const FString& Text, const TSet<FString>& Of) // of one of these models
{
	const FString Key = TEXT("\"model\":\""); for (int32 At = 0; Of.Num() && (At = Text.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, At)) >= 0;) { At += Key.Len(); int32 End = At; while (End < Text.Len() && Text[End] != '"') ++End; const FString M = Text.Mid(At, End - At); if (Of.Contains(M.Contains(TEXT(":")) ? M : TEXT("minecraft:") + M)) return true; } return false;
}
UMCWorldManager* Land() { UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; return W ? W->GetSubsystem<UMCWorldManager>() : nullptr; }
}

struct FMCModelStore::FPlan // everything that has to be made, before the sheet of textures is put together again
{
	struct FLook { int32 Model, Weight; }; struct FState { int32 Id; bool bMultipart; TArray<int32> Groups; }; TArray<FMCPackModel> Models; TMap<FString, int32> Known; TArray<TArray<FLook>> Groups; TArray<FState> States; TArray<FString> Textures;
	int32 Model(const FString& Id, int32 X, int32 Y, int32 Z, bool bLock) // quarter turns; bLock: the picture does not turn with them
	{
		const FString Key = FString::Printf(TEXT("%s|%d%d%d%d"), *Id, X, Y, Z, bLock); if (const int32* Had = Known.Find(Key)) return *Had; FMCPackModel M; if (Id.IsEmpty() || !MCPackModel_BakeBlock(Id, X, Y, Z, bLock, M))
		{
			if (!Id.IsEmpty()) UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot load block model %s"), *Id); M = FMCPackModel(); for (int32 D = 0; D < 6; ++D) // a whole block without a picture
			{
				FMCPackModel::FQuad& Q = M.Quads.AddDefaulted_GetRef(); Q.Dir = (uint8)D; Q.Cull = (int8)D; const int32 A = D < 2 ? 1 : D < 4 ? 2 : 0; for (int32 K = 0; K < 4; ++K) { const bool bRight = K > 1, bDown = K == 1 || K == 2; Q.U[K] = bRight; Q.V[K] = bDown; FVector3f P; P[A] = D & 1; if (A == 1) { P.X = bRight; P.Z = bDown == (D == 1); } else { P.Y = !bDown; P[2 - A] = bRight != (D == 2 || D == 5); } for (int32 E = 0; E < 3; ++E) Q.P[K * 3 + E] = P[E]; }
			}
		}
		return Known.Add(Key, Models.Add(MoveTemp(M)));
	}
	int32 Group(const FJsonAny& V) // one look, or several with weights; -1: none can be used
	{
		TArray<FLook> G; const TArray<FJsonAny>* L; const auto Add = [&](const FJsonAny& E) { const FJson* O; FString Id; if (!E || !E->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("model"), Id)) return; const auto Turn = [O](const TCHAR* Axis) { int32 D = 0; (*O)->TryGetNumberField(Axis, D); return D / 90 & 3; }; bool bLock = false; int32 Weight = 1; (*O)->TryGetBoolField(TEXT("uvlock"), bLock); (*O)->TryGetNumberField(TEXT("weight"), Weight); if (Weight > 0) G.Add({ Model(Id, Turn(TEXT("x")), Turn(TEXT("y")), Turn(TEXT("z")), bLock), Weight }); };
		if (V && V->TryGetArray(L)) for (const FJsonAny& E : *L) Add(E); else Add(V); return G.Num() ? Groups.Add(MoveTemp(G)) : -1;
	}
};
void FMCModelStore::Gather(FPlan& P)
{
	MC_MEM("Models"); const auto& Blocks = GMCBlockRegistry.States; const TSet<FString> Changed = MCPackModels_Changed(); TMap<FString, TArray<int32>> Of; for (int32 I = 0; I < Blocks.Num(); ++I) Of.FindOrAdd(Blocks[I].Name).Add(I); TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcblockstates.txt")));
	if (UMCBlockRegistry::Mods().Num()) for (const auto& J : GMCServerPackModelJson) if (FString Id = J.Key; Id.RemoveFromStart(TEXT("blockstates|")) && !Id.StartsWith(TEXT("minecraft:"))) Lines.Add(Id + TEXT("\t{}")); // blocks of mods
	TSet<int32> Finished; if (MCModModels::Any()) for (int32 S = 0; S < Blocks.Num(); ++S) if (int32 N = 0; Blocks[S].Name.Contains(TEXT(":"))) if (const FMCPackModel* M = MCModModels::Block(Blocks[S].Name, Blocks[S].Props, N)) { const FString Key = FString::Printf(TEXT("mod|%d"), N); int32* Had = P.Known.Find(Key); if (!Had) Had = &P.Known.Add(Key, P.Models.Add(*M)); const int32 G = P.Groups.Add({ { *Had, 1 } }); P.States.Add({ S, false, { G } }); Finished.Add(S); } // built by a mod itself
	for (const FString& Line : Lines) // "minecraft:stone", a tab, and what the game itself says about it
	{
		FString Id, Usual; if (!Line.Split(TEXT("\t"), &Id, &Usual)) continue; const TArray<int32>* Ids = Of.Find(Id.StartsWith(TEXT("minecraft:")) ? Id.Mid(10) : Id); const FString* Theirs = GMCServerPackModelJson.Find(TEXT("blockstates|") + Id); if (!Ids || (!Theirs && !Speaks(Usual, Changed))) continue; FJson All; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Theirs ? *Theirs : Usual), All) || !All) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot read block states of %s"), *Id); continue; }
		TArray<int32> Left = *Ids; if (Finished.Num()) { Left.RemoveAll([&Finished](int32 S) { return Finished.Contains(S); }); if (!Left.Num()) continue; } const FJson* Choices; const TArray<FJsonAny>* Pieces; if (All->TryGetObjectField(TEXT("variants"), Choices)) for (const auto& C : (*Choices)->Values) { TOptional<int32> G; Left.RemoveAll([&](int32 S) { if (!Fits(FString(C.Key), Blocks[S].Props)) return false; if (!G) G = P.Group(C.Value); P.States.Add({ S, false, *G >= 0 ? TArray<int32>{ *G } : TArray<int32>() }); return true; }); }
		if (All->TryGetArrayField(TEXT("multipart"), Pieces))
		{
			struct FPiece { int32 Group; FJson When; }; TArray<FPiece> Ps; for (const FJsonAny& E : *Pieces) { const FJson *O, *W; if (!E->TryGetObject(O)) continue; const int32 G = P.Group((*O)->TryGetField(TEXT("apply"))); if (G >= 0) Ps.Add({ G, (*O)->TryGetObjectField(TEXT("when"), W) ? *W : nullptr }); }
			for (const int32 S : Left) { FPlan::FState& T = P.States.AddDefaulted_GetRef(); T.Id = S; T.bMultipart = true; for (const FPiece& Pc : Ps) if (!Pc.When || Holds(*Pc.When, Blocks[S].Props)) T.Groups.Add(Pc.Group); } Left.Reset();
		}
		if (Theirs && Left.Num()) { const int32 G = P.Groups.Add({ { P.Model(FString(), 0, 0, 0, false), 1 } }); for (const int32 S : Left) P.States.Add({ S, false, { G } }); } // the pack forgot them
	}
	TSet<FString> All; for (const FMCPackModel& M : P.Models) for (const auto& Q : M.Quads) { FString T = Q.Texture; T.RemoveFromStart(TEXT("minecraft:")); All.Add(T.IsEmpty() ? FString(NoTexture) : T); } P.Textures = All.Array(); MCModModels::Textures(P.Textures);
}
void FMCModelStore::Build(const FPlan& P)
{
	MC_MEM("Models"); const FMCAtlasLayout& L = MCAtlas(); const int32 First = Parts.Num(); if (GMCServerPackTextures.Num()) for (FMCModelPart& Of : Parts) for (FMCBakedQuad& Q : Of.Quads) if (Q.Tile != NoTile && GMCServerPackTextures.Contains(MCAtlas_TexturePath(L.Names[Q.Tile]))) // a new picture on a model of the game may have holes where the old one had none
	{
		float U0, V0, U1, V1; L.FrameUV(Q.Tile, 0, U0, V0, U1, V1); const auto In = [](float V, float A, float B) { return FMath::RoundToFloat((V - A) / FMath::Max(B - A, 1e-9f) * 64) / 64; }; const auto Low = [](const float (&V)[4]) { return FMath::Min(FMath::Min(V[0], V[1]), FMath::Min(V[2], V[3])); }; const auto High = [](const float (&V)[4]) { return FMath::Max(FMath::Max(V[0], V[1]), FMath::Max(V[2], V[3])); }; Q.Layer = LayerFor(Q.Tile, { In(Low(Q.AU), U0, U1), In(Low(Q.AV), V0, V1), In(High(Q.AU), U0, U1), In(High(Q.AV), V0, V1) }, Q.Layer == 2 && AlwaysClear(L.Names[Q.Tile]));
	}
	for (const FMCPackModel& M : P.Models)
	{
		FMCModelPart& Of = Parts.AddDefaulted_GetRef(); Of.bAO = M.bAO; TArray<const FMCPackModel::FQuad*> Order; for (const auto& Q : M.Quads) Order.Add(&Q); Order.StableSort([](const FMCPackModel::FQuad& A, const FMCPackModel::FQuad& B) { return (uint8)A.Cull < (uint8)B.Cull; }); // those a neighbour can hide come first: which layer lies over which depends on it
		for (const FMCPackModel::FQuad* S : Order) { FMCBakedQuad& Q = Of.Quads.AddDefaulted_GetRef(); Q.Cull = S->Cull; Q.Dir = S->Dir; Q.Tint = S->Tint; Q.ShadeDir = S->ShadeDir; Q.Emission = S->Emission; FMemory::Memcpy(Q.Pos, S->P, sizeof(Q.Pos)); FString T = S->Texture; T.RemoveFromStart(TEXT("minecraft:")); int32 I = L.Find(T); if (I < 0) I = L.Find(NoTexture); Q.Tile = I < 0 ? NoTile : (uint16)I; Q.Layer = LayerFor(I, { S->Part[0], S->Part[1], S->Part[2], S->Part[3] }, S->bForce); FillUV(Q, S->U, S->V); } Lift(Of);
	}
	TMap<uint32, int32> Same; for (const FPlan::FState& S : P.States) // most states of a block share their looks
	{
		if (!States.IsValidIndex(S.Id)) continue; uint32 Key = S.bMultipart; for (const int32 G : S.Groups) Key = HashCombine(Key, GetTypeHash(G)); if (const int32* Had = Same.Find(Key)) { States[S.Id].Model = *Had; continue; }
		FMCStateModel M; M.bMultipart = S.bMultipart; for (const int32 G : S.Groups) { auto& To = M.Groups.AddDefaulted_GetRef(); for (const FPlan::FLook& K : P.Groups[G]) { To.Entries.Add({ First + K.Model, K.Weight }); To.Total += K.Weight; M.Count(Parts[First + K.Model]); } M.bChooses |= To.Entries.Num() > 1; } States[S.Id].Model = Same.Add(Key, Models.Add(MoveTemp(M)));
	}
}
void FMCModelStore::ApplyPacks()
{
	MC_MEM("Models"); static bool bHadColors = false; bool bColors = false, bBlocks = false, bPictures = false; for (const auto& T : GMCServerPackTextures) { bColors |= T.Key.StartsWith(TEXT("assets/minecraft/textures/colormap/")); bPictures |= T.Key.Contains(TEXT("/textures/block/")); } for (const auto& J : GMCServerPackModelJson) bBlocks |= !J.Key.Contains(TEXT("|")) || J.Key.StartsWith(TEXT("blockstates|"));
	if (bColors || bHadColors) MCBiomeColors_Again(); const bool bModels = bBlocks || bPictures || bPacked; if (bModels)
	{
		const double Start = FPlatformTime::Seconds(); MCLoadBlockAtlas(); FPlan P; if (bBlocks) Gather(P); MCAtlas_Restitch(P.Textures); bPacked = bBlocks || bPictures; FMCModelStore* New = new FMCModelStore(); New->Load(); if (bPacked) New->Build(P); MCModModels::Dress(New->States); Current = New; UE_LOG(LogMCUnreal, Log, TEXT("PACK: block models made again: %d models for %d states, %.0f ms"), P.Models.Num(), P.States.Num(), (FPlatformTime::Seconds() - Start) * 1000); MCParticles_AtlasChanged();
	}
	if (bModels || bColors || bHadColors) if (UMCWorldManager* W = Land()) W->RemeshAll(); bHadColors = bColors;
}
