#include "World/MCModModels.h"
#include "MCUnreal.h"
#include "Net/MCBuffer.h"
#include "Net/MCServerPacks.h"
#include "World/MCBlockRegistry.h"
#include "World/MCPackItems.h"

void MCPacks_Reload();
namespace MCItemIcon { void ReloadPackTextures(); }
namespace
{
TMap<FString, FMCPackTexture> Pictures; struct FThing { int32 Model; TArray<uint32> Tints; }; TArray<TUniquePtr<FMCPackModel>> Models; TMap<FString, int32> States; struct FTint { FColor C[2]; uint8 Kind[2]; }; TMap<FString, FTint> Colors; TArray<MCModModels::FFluid> Wet; TMap<FString, uint8> WetStates; // Wet is only added to: threads that build chunks read it
FString KeyOf(const FString& Name, const TMap<FString, FString>& Props) { TArray<FString> Ks; Props.GetKeys(Ks); Ks.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; }); FString Key = Name + TEXT("|"); for (int32 I = 0; I < Ks.Num(); ++I) Key += (I ? TEXT(",") : TEXT("")) + Ks[I] + TEXT("=") + Props[Ks[I]]; return Key; }
 TMap<FString, FThing> Items;
FString Text(FMCReader& R) { const int32 N = (uint16)R.ReadShort(); TArray<uint8> B; B.SetNum(N); for (uint8& C : B) C = R.ReadUByte(); const FUTF8ToTCHAR U((const ANSICHAR*)B.GetData(), N); return FString::ConstructFromPtrSize(U.Get(), U.Length()); }
void ReadModel(FMCReader& R, FMCPackModel& M)
{
	enum { Soft = 1, FromSide = 2 }; const uint8 How = R.ReadUByte(); M.bAO = How & Soft; M.bBlockLight = (How & FromSide) != 0; const int32 N = R.ReadInt(); constexpr int32 Most = 1 << 18; for (int32 I = 0; I < N && I < Most && R.Remaining() > 0; ++I)
	{
		FMCPackModel::FQuad& Q = M.Quads.AddDefaulted_GetRef(); Q.Dir = R.ReadUByte(); Q.Cull = (int8)R.ReadUByte(); Q.Tint = (int8)R.ReadUByte(); Q.ShadeDir = (int8)R.ReadUByte(); Q.bShade = Q.ShadeDir < 0; Q.Emission = R.ReadUByte(); Q.bForce = Q.bTranslucent = R.ReadBool(); for (float& F : Q.P) F = R.ReadFloat(); for (float& F : Q.U) F = R.ReadFloat(); for (float& F : Q.V) F = R.ReadFloat(); Q.Texture = Text(R);
		Q.Part[0] = Q.Part[1] = 1; Q.Part[2] = Q.Part[3] = 0; for (int32 K = 0; K < 4; ++K) { const float U = FMath::Clamp(Q.U[K], 0.f, 1.f), V = FMath::Clamp(Q.V[K], 0.f, 1.f); Q.Part[0] = FMath::Min(Q.Part[0], U); Q.Part[1] = FMath::Min(Q.Part[1], V); Q.Part[2] = FMath::Max(Q.Part[2], U); Q.Part[3] = FMath::Max(Q.Part[3], V); } if (Q.Dir > 5) Q.Dir = 1;
	}
	if (R.ReadBool()) for (int32 C = 0; C < MCPackMCtxCount; ++C) { for (float& F : M.R[C]) F = R.ReadFloat(); for (float& F : M.T[C]) F = R.ReadFloat(); for (float& F : M.S[C]) F = R.ReadFloat(); }
}
}

void MCModModels::Hear(const TArray<uint8>& Word)
{
	FMCReader R(Word); const int32 First = Models.Num(), N = R.ReadInt(); for (int32 I = 0; I < N && R.Remaining() > 0; ++I) ReadModel(R, *Models.Add_GetRef(MakeUnique<FMCPackModel>())); const int32 Blocks = R.ReadInt(); for (int32 I = 0; I < Blocks && R.Remaining() > 0; ++I) { const FString K = Text(R); const int32 M = First + R.ReadInt(); if (Models.IsValidIndex(M)) States.Add(K, M); }
	const int32 Things = R.ReadInt(); for (int32 I = 0; I < Things && R.Remaining() > 0; ++I) { const FString K = Text(R); FThing T; T.Model = First + R.ReadInt(); T.Tints.SetNum(FMath::Clamp(R.ReadInt(), 0, 127)); for (uint32& C : T.Tints) C = (uint32)R.ReadInt(); if (Models.IsValidIndex(T.Model)) Items.Add(K, MoveTemp(T)); }
	const auto Color = [&R](uint8& Kind) { Kind = R.ReadUByte(); FColor C; C.R = R.ReadUByte(); C.G = R.ReadUByte(); C.B = R.ReadUByte(); C.A = 255; return C; }; const int32 Many = R.ReadInt(); for (int32 I = 0; I < Many && R.Remaining() > 0; ++I) { const FString K = Text(R); FTint T; for (int32 J = 0; J < 2; ++J) T.C[J] = Color(T.Kind[J]); Colors.Add(K, T); }
	const int32 Liquids = R.ReadInt(); constexpr int32 MostFluids = 250; if (!Wet.Num()) Wet.Reserve(MostFluids); for (int32 I = 0; I < Liquids && R.Remaining() > 0; ++I) { const FString K = Text(R); FFluid F; F.Still = Text(R); F.Flow = Text(R); F.Still.RemoveFromStart(TEXT("minecraft:")); F.Flow.RemoveFromStart(TEXT("minecraft:")); F.Color = Color(F.Kind); F.bClear = R.ReadBool(); F.Name = Text(R); int32 At = Wet.IndexOfByPredicate([&F](const FFluid& O) { return O.Name == F.Name && O.Still == F.Still; }); if (At < 0 && Wet.Num() < MostFluids) At = Wet.Add(F); if (At >= 0) WetStates.Add(K, (uint8)(At + 1)); }
	UE_LOG(LogMCUnreal, Log, TEXT("SHAPES: %d models that mods build themselves, for %d states of blocks and %d items, %d colors, %d places of fluids"), N, Blocks, Things, Many, Liquids); if (Blocks + Many + Liquids > 0) MCPacks_Reload(); else if (Things > 0) { MCPackItems_Clear(); MCItemIcon::ReloadPackTextures(); }
}
void MCModModels::HearPicture(const TArray<uint8>& Word)
{
	FMCReader R(Word); FString Space, Path; const FString Name = Text(R); if (!Name.Split(TEXT(":"), &Space, &Path)) return; FMCPackTexture T; T.W = R.ReadInt(); T.H = R.ReadInt(); constexpr int32 Most = 4096; if (T.W < 1 || T.H < 1 || T.W > Most || T.H > Most || R.Remaining() < T.W * T.H * 4) return;
	T.BGRA.SetNumUninitialized(T.W * T.H * 4); for (int32 I = 0; I < T.W * T.H; ++I) { const FColor C((uint32)R.ReadInt()); uint8* P = &T.BGRA[I * 4]; P[0] = C.B; P[1] = C.G; P[2] = C.R; P[3] = C.A; } Pictures.Add(TEXT("assets/") + Space + TEXT("/textures/") + Path + TEXT(".png"), MoveTemp(T)); AddPictures();
}
void MCModModels::AddPictures() { for (const auto& P : Pictures) if (!GMCServerPackTextures.Contains(P.Key)) GMCServerPackTextures.Add(P.Key, P.Value); }
const FMCPackModel* MCModModels::Block(const FString& Name, const TMap<FString, FString>& Props, int32& Number)
{
	if (!States.Num()) return nullptr; const int32* M = States.Find(KeyOf(Name, Props)); if (!M) return nullptr; Number = *M; return Models[*M].Get();
}
const TArray<MCModModels::FFluid>& MCModModels::Fluids() { return Wet; }
void MCModModels::Textures(TArray<FString>& Add) { for (const FFluid& F : Wet) { Add.AddUnique(F.Still); Add.AddUnique(F.Flow); } }
void MCModModels::Dress(TArray<FMCRenderState>& Looks)
{
	if (!Colors.Num() && !WetStates.Num()) return; for (int32 S = 0; S < Looks.Num() && S < GMCBlockRegistry.States.Num(); ++S) if (const FMCBlockState& B = GMCBlockRegistry.States[S]; B.Name.Contains(TEXT(":")))
	{
		const FString K = KeyOf(B.Name, B.Props); if (const FTint* T = Colors.Find(K)) for (int32 I = 0; I < 2; ++I) { auto& To = Looks[S].Tint[I]; To.Kind = T->Kind[I]; To.R = T->C[I].R; To.G = T->C[I].G; To.B = T->C[I].B; } if (const uint8* W = WetStates.Find(K)) Looks[S].Other = *W;
	}
}
bool MCModModels::Any() { return States.Num() > 0; }
bool MCModModels::Item(const FString& Id, TArray<FMCPackItemLayer>& Out) { const FThing* T = Items.Num() ? Items.Find(Id) : nullptr; if (!T) return false; FMCPackItemLayer& L = Out.AddDefaulted_GetRef(); L.Model = Models[T->Model].Get(); L.Tints = T->Tints; return true; }
void MCModModels::Forget() { Models.Reset(); States.Reset(); Items.Reset(); Pictures.Reset(); Colors.Reset(); WetStates.Reset(); }
