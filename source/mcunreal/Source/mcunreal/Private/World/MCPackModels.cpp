#include "World/MCPackModels.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCServerPacks.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

namespace
{
using FJson = TSharedPtr<FJsonObject>; using V3 = FVector3f; using V2 = FVector2f; TMap<FString, TUniquePtr<FMCPackModel>> Made; TSet<FString> Failed;
struct FFace { const TCHAR* Name; V3 Out, U, V; }; const FFace Faces[] = { { TEXT("down"), { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } }, { TEXT("up"), { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, { TEXT("north"), { 0, 0, -1 }, { -1, 0, 0 }, { 0, -1, 0 } }, { TEXT("south"), { 0, 0, 1 }, { 1, 0, 0 }, { 0, -1, 0 } }, { TEXT("west"), { -1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } }, { TEXT("east"), { 1, 0, 0 }, { 0, 0, -1 }, { 0, -1, 0 } } }; // Out: where it looks; U, V: which way its picture goes to the right and down
const V3 Middle(0.5f);
int32 FaceNamed(const FString& Name) { for (int32 I = 0; I < 6; ++I) if (Name == Faces[I].Name) return I; return -1; }
int32 FaceOf(const V3& N) { int32 Best = -1; float Most = 0; for (int32 I = 0; I < 6; ++I) if (const float D = N | Faces[I].Out; D > Most) { Most = D; Best = I; } return Best; }
V3 CornerOf(const FFace& F, const V3& Lo, const V3& Hi, int32 K) { V3 R; for (int32 A = 0; A < 3; ++A) { const float Way = F.Out[A] + F.U[A] * (K < 2 ? -1 : 1) + F.V[A] * (K == 0 || K == 3 ? -1 : 1); R[A] = Way > 0 ? Hi[A] : Lo[A]; } return R; } // the corners of a face of a box: left above, left below, right below, right above
struct FTurn // three axes: where x, y and z go
{
	V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }; V3 operator()(const V3& P) const { return X * P.X + Y * P.Y + Z * P.Z; } FTurn operator*(const FTurn& First) const { return { (*this)(First.X), (*this)(First.Y), (*this)(First.Z) }; }
	static FTurn About(int32 Axis, float Degrees) { float S, C; FMath::SinCos(&S, &C, FMath::DegreesToRadians(Degrees)); if (FMath::Fmod(Degrees, 90.0f) == 0) { S = FMath::RoundToFloat(S); C = FMath::RoundToFloat(C); } return Axis == 0 ? FTurn{ { 1, 0, 0 }, { 0, C, S }, { 0, -S, C } } : Axis == 1 ? FTurn{ { C, 0, -S }, { 0, 1, 0 }, { S, 0, C } } : FTurn{ { C, S, 0 }, { -S, C, 0 }, { 0, 0, 1 } }; }
};
struct FPlace { FTurn Turn; bool bTurned = false, bLock = false; }; // how a block state turns the model; bLock: the pictures stay upright

bool Named(const FString& In, FString& Out) // "stone" is "minecraft:stone"; only small letters, numbers and a few signs
{
	FString Space, Path; if (!In.Split(TEXT(":"), &Space, &Path)) Path = In; if (Space.IsEmpty()) Space = TEXT("minecraft"); auto Good = [](const FString& S, bool bDirs) { for (const TCHAR C : S) if (!((C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '.' || C == '_' || C == '-' || (bDirs && C == '/'))) return false; return true; }; if (Space == TEXT("..") || !Good(Space, false) || !Good(Path, true)) return false; Out = Space + TEXT(":") + Path; return true;
}
const TMap<FString, FString>& Own() { static const TMap<FString, FString> All = [] { TMap<FString, FString> R; TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcmodels.txt"))); for (const FString& L : Lines) if (FString K, V; L.Split(TEXT("\t"), &K, &V)) R.Add(MoveTemp(K), MoveTemp(V)); return R; }(); return All; } // the game's own models
struct FModelFile { FString Id; FJson Says; }; bool Family(FString Id, TArray<FModelFile>& Out) // a model, the one it goes by, and so on. The last one may be made from the picture of an item: then it says nothing
{
	for (;;) { FString Key; if (!Named(Id, Key) || Out.ContainsByPredicate([&Key](const FModelFile& F) { return F.Id == Key; })) return false; const FString* Text = GMCServerPackModelJson.Find(Key); if (!Text) Text = Own().Find(Key); FModelFile& F = Out.Add_GetRef({ Key }); if (!Text) return Key == TEXT("minecraft:builtin/generated") || Key == TEXT("minecraft:item/generated"); if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Text), F.Says) || !F.Says) return false; if (!F.Says->TryGetStringField(TEXT("parent"), Id) || Id.IsEmpty()) return true; }
}
bool Three(const FJson& From, const TCHAR* Key, V3& Out) { const TArray<TSharedPtr<FJsonValue>>* L; if (!From->TryGetArrayField(Key, L)) return !From->HasField(Key); if (L->Num() != 3) return false; for (int32 I = 0; I < 3; ++I) if (double D; (*L)[I]->TryGetNumber(D)) Out[I] = (float)D; else return false; return true; }

struct FBaker
{
	FMCPackModel& Out; FPlace Place; TMap<FString, FString> Slots; TSet<FString> Glassy; // Slots: a name for a picture, or "#" and another name; Glassy: always seen through
	bool Picture(FString Name, FString& Tex, bool& bForce) const { Name.RemoveFromStart(TEXT("#")); for (int32 Left = 64; Left--;) { const FString* V = Slots.Find(Name); if (!V) break; if (!V->StartsWith(TEXT("#"))) { Tex = *V; bForce = Glassy.Contains(Name); return Tex.Len() > 0; } Name = V->Mid(1); } return false; }
	static bool HasHole(const FString& Tex, const FBox2f& Part) { int32 W = 0, H = 0; TArray<uint8> Px; if (Tex.IsEmpty() || !MCPackItem_Picture(Tex, W, H, Px)) return false; auto Span = [](float A, float B, int32 N) { const int32 Lo = FMath::Clamp(FMath::FloorToInt32(A * N), 0, N - 1); return FIntPoint(Lo, FMath::Clamp(FMath::CeilToInt32(B * N) - 1, Lo, N - 1)); }; const FIntPoint X = Span(Part.Min.X, Part.Max.X, W), Y = Span(Part.Min.Y, Part.Max.Y, H); for (int32 J = Y.X; J <= Y.Y; ++J) for (int32 I = X.X; I <= X.Y; ++I) if (!Px[(J * W + I) * 4 + 3]) return true; return false; }
	FMCPackModel::FQuad* Add(int32 Dir, const V3& Lo, const V3& Hi, V2 A, V2 B, int32 Quarter, const FTurn* Turn, const V3& About, const FString& Texture) // one side of a box, all in sixteenths; A, B: the part of the picture; Quarter: how far that is turned
	{
		const FFace& F = Faces[Dir]; A /= 16; B /= 16; V3 P[4]; V2 T[4]; for (int32 K = 0; K < 4; ++K)
		{
			const int32 C = (K + Quarter) & 3; T[K] = V2(C < 2 ? A.X : B.X, C == 0 || C == 3 ? A.Y : B.Y); P[K] = CornerOf(F, Lo, Hi, K) / 16; if (Turn) P[K] = (*Turn)(P[K] - About) + About; if (!Place.bTurned) continue; P[K] = Place.Turn(P[K] - Middle) + Middle; if (!Place.bLock) continue;
			const V3 To = Place.Turn(F.U) * (T[K].X - 0.5f) + Place.Turn(F.V) * (T[K].Y - 0.5f); const FFace& Now = Faces[FMath::Max(0, FaceOf(Place.Turn(F.Out)))]; T[K] = V2(To | Now.U, To | Now.V) + 0.5f; // where that point of the picture would lie on the side it is on now
		}
		const int32 Looks = FaceOf((P[1] - P[0]) ^ (P[2] - P[0])); if (!Turn && Looks >= 0) // the corners in the usual order again
		{
			V3 Min = P[0], Max = P[0]; for (const V3& Q : P) { Min = V3::Min(Min, Q); Max = V3::Max(Max, Q); } for (int32 K = 0; K < 4; ++K) { const V3 Want = CornerOf(Faces[Looks], Min, Max, K); int32 I = K; while (I < 4 && P[I] != Want) ++I; if (I == 4) return nullptr; Swap(P[I], P[K]); Swap(T[I], T[K]); }
		}
		FMCPackModel::FQuad& Q = Out.Quads.AddDefaulted_GetRef(); const FBox2f Part(V2::Min(A, B), V2::Max(A, B)); Q.Dir = (uint8)(Looks < 0 ? 1 : Looks); Picture(Texture, Q.Texture, Q.bForce); Q.bTranslucent = Q.bForce || HasHole(Q.Texture, Part); Q.Part[0] = Part.Min.X; Q.Part[1] = Part.Min.Y; Q.Part[2] = Part.Max.X; Q.Part[3] = Part.Max.Y; for (int32 K = 0; K < 4; ++K) { for (int32 I = 0; I < 3; ++I) Q.P[K * 3 + I] = P[K][I]; Q.U[K] = T[K].X; Q.V[K] = T[K].Y; } return &Q;
	}
	bool Box(const FJson& E);
	bool FromItem();
};
bool FBaker::Box(const FJson& E)
{
	V3 Lo, Hi, About(0); if (!E->HasField(TEXT("from")) || !E->HasField(TEXT("to")) || !Three(E, TEXT("from"), Lo) || !Three(E, TEXT("to"), Hi) || FMath::Min(Lo.GetMin(), Hi.GetMin()) < -16 || FMath::Max(Lo.GetMax(), Hi.GetMax()) > 32) return false; TOptional<FTurn> Turn; int32 Shade = -1, Glow = 0; const FJson* R = nullptr; const FJson* Sides = nullptr; FString Word;
	if (E->TryGetObjectField(TEXT("rotation"), R)) // about one axis, or about all three
	{
		const FJson& Way = *R; if (!Way->HasField(TEXT("origin")) || !Three(Way, TEXT("origin"), About)) return false; About /= 16; double Angle = 0; if (Way->TryGetStringField(TEXT("axis"), Word)) { const int32 Axis = FString(TEXT("xyz")).Find(Word.ToLower()); if (Word.Len() != 1 || Axis < 0 || !Way->TryGetNumberField(TEXT("angle"), Angle)) return false; Turn = FTurn::About(Axis, (float)Angle); }
		else { FTurn All; bool bAny = false; for (int32 A = 0; A < 3; ++A) if (Way->TryGetNumberField(FString::Chr('x' + A), Angle)) { All = All * FTurn::About(A, (float)Angle); bAny = true; } if (!bAny) return false; Turn = All; }
		if (bool bFill = false; Way->TryGetBoolField(TEXT("rescale"), bFill) && bFill) for (V3* A : { &Turn->X, &Turn->Y, &Turn->Z }) if (const float Long = A->GetAbsMax(); Long > 1e-6f) *A /= Long; // made longer, so that it still reaches the edge of the block
	}
	if (E->TryGetStringField(TEXT("shade_direction_override"), Word) && (Shade = FaceNamed(Word)) < 0) return false; E->TryGetNumberField(TEXT("light_emission"), Glow); if (Glow < 0 || Glow > 15 || !E->TryGetObjectField(TEXT("faces"), Sides) || !(*Sides)->Values.Num()) return false; for (const auto& S : (*Sides)->Values) if (FaceNamed(FString(S.Key)) < 0) return false;
	for (int32 D = 0; D < 6; ++D)
	{
		const FJson* Side = nullptr; if (!(*Sides)->TryGetObjectField(Faces[D].Name, Side)) continue; const FFace& F = Faces[D]; const FJson& S = *Side; FString Tex; if (!S->TryGetStringField(TEXT("texture"), Tex) || Tex.IsEmpty()) return false; bool bFlat = false; for (int32 A = 0; A < 3; ++A) bFlat |= F.Out[A] == 0 && Lo[A] == Hi[A]; if (bFlat) continue;
		auto Along = [&](const V3& Axis) { const float L = Axis | Lo, H = Axis | Hi; return V2(FMath::Min(L, H), FMath::Max(L, H)) + (Axis.GetMin() < 0 ? 16.0f : 0.0f); }; const V2 U = Along(F.U), V = Along(F.V); V2 A(U.X, V.X), B(U.Y, V.Y); const TArray<TSharedPtr<FJsonValue>>* L; if (S->TryGetArrayField(TEXT("uv"), L)) { double N[4]; if (L->Num() != 4) return false; for (int32 I = 0; I < 4; ++I) if (!(*L)[I]->TryGetNumber(N[I])) return false; A = V2((float)N[0], (float)N[1]); B = V2((float)N[2], (float)N[3]); } // without a word about it, the part of the picture that lies over the box
		int32 Degrees = 0, Tint = -1; S->TryGetNumberField(TEXT("rotation"), Degrees); S->TryGetNumberField(TEXT("tintindex"), Tint); if (Degrees % 90) return false; FMCPackModel::FQuad* Q = Add(D, Lo, Hi, A, B, Degrees / 90, Turn ? &*Turn : nullptr, About, Tex); if (!Q) return false; Q->Tint = (int8)Tint; Q->Emission = (uint8)Glow; Q->bShade = Shade < 0; Q->ShadeDir = (int8)Shade; if (FString Hides; S->TryGetStringField(TEXT("cullface"), Hides)) if (const int32 C = FaceNamed(Hides); C >= 0) Q->Cull = (int8)(Place.bTurned ? FaceOf(Place.Turn(Faces[C].Out)) : C);
	}
	return true;
}
bool FBaker::FromItem() // the picture as a thin plate: a front, a back, and an edge wherever a pixel has none beside it
{
	enum { Down, Up, North, South, West, East }; for (int32 Layer = 0; Layer < 5; ++Layer)
	{
		const FString Slot = FString::Printf(TEXT("#layer%d"), Layer); FString Tex; bool bForce = false; if (!Picture(Slot, Tex, bForce)) break; auto Put = [&](int32 D, const V3& Lo, const V3& Hi, const V2& A, const V2& B) { if (FMCPackModel::FQuad* Q = Add(D, Lo, Hi, A, B, 0, nullptr, V3(0), Slot)) Q->Tint = (int8)Layer; }; Put(South, V3(0, 0, 7.51f), V3(16, 16, 8.49f), V2(0, 0), V2(16, 16)); Put(North, V3(0, 0, 7.51f), V3(16, 16, 8.49f), V2(16, 0), V2(0, 16));
		int32 W = 0, H = 0; TArray<uint8> Px; if (!MCPackItem_Picture(Tex, W, H, Px)) continue; auto Solid = [&](int32 X, int32 Y) { return X >= 0 && Y >= 0 && X < W && Y < H && Px[(Y * W + X) * 4 + 3]; }; const V2 Pixel(16.0f / W, 16.0f / H); constexpr float In = 0.01f; const float Off = 0.001f * Layer; // every layer lies a little outside the one before
		for (const int32 D : { (int32)Up, (int32)Down, (int32)West, (int32)East })
		{
			const bool bRows = D == Up || D == Down; const FIntPoint Next = D == Up ? FIntPoint(0, -1) : D == Down ? FIntPoint(0, 1) : D == West ? FIntPoint(-1, 0) : FIntPoint(1, 0); for (int32 Line = 0; Line < (bRows ? H : W); ++Line) for (int32 I = 0, From = -1, End = bRows ? W : H; I <= End; ++I) // pixels side by side make one edge
			{
				const FIntPoint P = bRows ? FIntPoint(I, Line) : FIntPoint(Line, I); const bool bEdge = I < End && Solid(P.X, P.Y) && !Solid(P.X + Next.X, P.Y + Next.Y); if (bEdge && From < 0) From = I; if (bEdge || From < 0) continue; const V2 A = bRows ? V2((float)From, (float)Line) : V2((float)Line, (float)From), B = (bRows ? V2((float)I, (float)Line + 1) : V2((float)Line + 1, (float)I)); From = -1;
				V3 Lo(A.X * Pixel.X, 16 - B.Y * Pixel.Y, 7.5f - Off), Hi(B.X * Pixel.X, 16 - A.Y * Pixel.Y, 8.5f + Off); if (D == Up) Lo.Y = Hi.Y += Off; else if (D == Down) Hi.Y = Lo.Y -= Off; else if (D == West) Hi.X = Lo.X -= Off; else Lo.X = Hi.X += Off; Put(D, Lo, Hi, (A + In) * Pixel, (B - In) * Pixel);
			}
		}
	}
	return true;
}
bool Bake(const FString& Id, FMCPackModel& Out, const FPlace& Place = FPlace())
{
	TArray<FModelFile> All; if (!Family(Id, All)) return false; const bool bItem = !All.Last().Says; FBaker B{ Out, Place }; if (bItem) B.Slots.Add(TEXT("particle"), TEXT("#layer0")); TSet<FString> Told; TOptional<bool> bRound, bSide; const TArray<TSharedPtr<FJsonValue>>* Boxes = nullptr; bool bBoxes = false; // what the nearest one says counts
	static const TCHAR* const Uses[MCPackMCtxCount] = { TEXT("none"), TEXT("thirdperson_lefthand"), TEXT("thirdperson_righthand"), TEXT("firstperson_lefthand"), TEXT("firstperson_righthand"), TEXT("head"), TEXT("gui"), TEXT("ground"), TEXT("fixed"), TEXT("on_shelf") }; bool bHeld[MCPackMCtxCount] = {}; for (const FModelFile& F : All)
	{
		if (!F.Says) continue; const FJson* Part = nullptr; if (F.Says->TryGetObjectField(TEXT("textures"), Part)) for (const auto& T : (*Part)->Values)
		{
			const FString Slot(T.Key); bool bTold; Told.Add(Slot, &bTold); if (bTold) continue; const FJson* More = nullptr; FString Tex; bool bGlass = false; if (T.Value->TryGetObject(More)) { if (!(*More)->TryGetStringField(TEXT("sprite"), Tex)) return false; (*More)->TryGetBoolField(TEXT("force_translucent"), bGlass); } else if (!T.Value->TryGetString(Tex)) return false; if (!Tex.StartsWith(TEXT("#")) && !Named(FString(Tex), Tex)) return false; B.Slots.Add(Slot, Tex); if (bGlass) B.Glassy.Add(Slot);
		}
		if (F.Says->TryGetObjectField(TEXT("display"), Part)) for (int32 C = 1; C < MCPackMCtxCount; ++C)
		{
			const FJson* How = nullptr; const bool bLeft = C == 1 || C == 3; if (bHeld[C] || (!(*Part)->TryGetObjectField(Uses[C], How) && !(bLeft && (*Part)->TryGetObjectField(Uses[C + 1], How)))) continue; bHeld[C] = true; V3 R(0), T(0), S(1); if (!Three(*How, TEXT("rotation"), R) || !Three(*How, TEXT("translation"), T) || !Three(*How, TEXT("scale"), S)) return false; for (int32 I = 0; I < 3; ++I) { Out.R[C][I] = R[I]; Out.T[C][I] = FMath::Clamp(T[I] / 16, -5.0f, 5.0f); Out.S[C][I] = FMath::Clamp(S[I], -4.0f, 4.0f); } // the left hand holds it as the right one does, if nothing else is said
		}
		if (FString Light; !bSide && F.Says->TryGetStringField(TEXT("gui_light"), Light)) { if (Light != TEXT("front") && Light != TEXT("side")) return false; bSide = Light == TEXT("side"); } if (bool bAo; !bRound && F.Says->TryGetBoolField(TEXT("ambientocclusion"), bAo)) bRound = bAo; if (!bBoxes) bBoxes = F.Says->TryGetArrayField(TEXT("elements"), Boxes);
	}
	Out.bBlockLight = bSide.Get(!bItem); Out.bAO = bRound.Get(true); if (!bBoxes) return !bItem || B.FromItem(); for (const auto& E : *Boxes) if (const FJson* O = nullptr; !E->TryGetObject(O) || !B.Box(*O)) return false; return true;
}
}
const FMCPackModel* MCPackModel_Find(const FString& Id)
{
	FString Key; if (!Named(Id, Key)) return nullptr; if (const TUniquePtr<FMCPackModel>* M = Made.Find(Key)) return M->Get(); if (Failed.Contains(Key)) return nullptr; TUniquePtr<FMCPackModel> New = MakeUnique<FMCPackModel>(); if (!Bake(Key, *New)) { Failed.Add(Key); UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot load model %s"), *Key); return nullptr; } return Made.Add(Key, MoveTemp(New)).Get();
}
bool MCPackModel_BakeBlock(const FString& Id, int32 X, int32 Y, int32 Z, bool bUvLock, FMCPackModel& Out) { FPlace P; P.bTurned = X || Y || Z; P.bLock = bUvLock; P.Turn = FTurn::About(2, -90.0f * Z) * FTurn::About(1, -90.0f * Y) * FTurn::About(0, -90.0f * X); FString Key; return Named(Id, Key) && Bake(Key, Out, P); }
TSet<FString> MCPackModels_Changed() // the models of the packs, and all of the game's own that go by one of them
{
	TSet<FString> R; for (const auto& K : GMCServerPackModelJson) if (!K.Key.Contains(TEXT("|"))) R.Add(K.Key); if (!R.Num()) return R; TMultiMap<FString, FString> Below; for (const auto& M : Own()) if (FString Rest, Parent; M.Value.Split(TEXT("\"parent\":\""), nullptr, &Rest, ESearchCase::CaseSensitive) && Rest.Split(TEXT("\""), &Parent, nullptr) && Named(FString(Parent), Parent)) Below.Add(Parent, M.Key);
	TArray<FString> Todo = R.Array(); while (Todo.Num()) { TArray<FString> Kids; Below.MultiFind(Todo.Pop(), Kids); for (const FString& K : Kids) { bool bHad; R.Add(K, &bHad); if (!bHad) Todo.Add(K); } } return R;
}
void MCPackModels_Clear() { Made.Empty(); Failed.Empty(); }
bool MCPackModel_UsesPack(const FString& Id) { TArray<FModelFile> All; FString Key; Family(Id, All); return (Named(Id, Key) && GMCServerPackModelJson.Contains(Key)) || All.ContainsByPredicate([](const FModelFile& F) { return GMCServerPackModelJson.Contains(F.Id); }); }
