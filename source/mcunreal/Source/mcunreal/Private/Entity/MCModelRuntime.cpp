#include "Entity/MCModelRuntime.h"
#include <algorithm>
#include <cstring>

namespace mcm
{
std::unordered_map<std::string, PartDef>& Layers() { static std::unordered_map<std::string, PartDef> M; return M; }
std::unordered_map<std::string, AnimDef>& Animations() { static std::unordered_map<std::string, AnimDef> M; return M; }

// ---- parts ----

static int32 Count(const PartDef& D) { int32 N = 1; for (const PartDef& C : D.Children) N += Count(C); return N; }
static void Lay(const PartDef& D, std::vector<ModelPart>& To) { const size_t I = To.size(); ModelPart& P = To.emplace_back(); P.Def = &D; P.Rest(); for (const PartDef& C : D.Children) Lay(C, To); To[I].Span = (int32)(To.size() - I); }
Parts::Parts(const PartDef& D) { All.reserve(Count(D)); Lay(D, All); }
ModelPart* ModelPart::Child(std::string_view Name) const
{
	for (ModelPart& C : Kids()) if (C.Def->Name == Name) return &C; static const PartDef Nothing; static ModelPart Lost; Lost.Span = 1; Lost.Def = &Nothing; return &Lost;
}
ModelPart* ModelPart::Below(std::string_view Name) const // the nearer one first
{
	for (ModelPart& C : Kids()) if (C.Def->Name == Name) return &C; for (ModelPart& C : Kids()) if (ModelPart* P = C.Below(Name)) return P; return nullptr;
}
void ModelPart::TurnBy(const Quat& Q) // where the three axes of the part lie then says how it is turned
{
	const Quat R = Quat::Axis(zRot, 0, 0, 1) * Quat::Axis(yRot, 0, 1, 0) * Quat::Axis(xRot, 1, 0, 0) * Q; const float Down = 2 * (R.W * R.Y - R.X * R.Z);
	xRot = std::atan2(2 * (R.Y * R.Z + R.W * R.X), 1 - 2 * (R.X * R.X + R.Y * R.Y)); yRot = std::asin(Down < -1 ? -1 : Down > 1 ? 1 : Down); zRot = std::atan2(2 * (R.X * R.Y + R.W * R.Z), 1 - 2 * (R.Y * R.Y + R.Z * R.Z));
}

// ---- recorded movements ----

Recording::Recording(const std::string& Name, ModelPart* Root)
{
	const auto It = Animations().find(Name); if (It == Animations().end()) return; Def = &It->second; for (const auto& B : Def->Bones) if (ModelPart* P = B.first == "root" ? Root : Root->Below(B.first)) for (const AnimChannel& C : B.second) if (!C.Keys.empty()) Tracks.push_back({ P, &C });
}
void Recording::At(float T, float Size) const
{
	if (!Def || Size == 0) return; if (Def->bLoop) T = std::fmod(T, Def->Length); for (const auto& Track : Tracks)
	{
		const auto& K = Track.second->Keys; const int32 Last = (int32)K.size() - 1, Next = (int32)(std::lower_bound(K.begin(), K.end(), T, [](const AnimKey& A, float V) { return A.T < V; }) - K.begin()), A = std::max(0, Next - 1), B = std::min(Last, A + 1); const float Way = K[B].T - K[A].T, F = Way > 0 ? std::min(1.0f, std::max(0.0f, (T - K[A].T) / Way)) : 0; float* To = &Track.first->x + 3 * Track.second->Target;
		const auto Add = [&](const Vector3f& V, float Part) { Part *= Size; To[0] += V.X * Part; To[1] += V.Y * Part; To[2] += V.Z * Part; }; if (!K[B].bCatmull) { Add(K[A].Post, 1 - F); Add(K[B].Pre, F); continue; }
		const float G = 1 - F, Bow = F * G / 2; Add(K[std::max(0, A - 1)].Post, -Bow * G); Add(K[A].Post, G + Bow * (2 * G - F)); Add(K[B].Post, F + Bow * (2 * F - G)); Add(K[std::min(Last, B + 1)].Post, -Bow * F); // a curve through all keys: straight on, and a bow that the neighbours pull
	}
}

// ---- the file ----

namespace
{
struct Reader
{
	const std::uint8_t *P, *End; bool Bad = false;
	template<typename T> T Get() { T V{}; if ((size_t)(End - P) < sizeof V) { Bad = true; P = End; } else { std::memcpy(&V, P, sizeof V); P += sizeof V; } return V; } int Small() { return Get<std::uint8_t>(); } int Middle() { return Get<std::uint16_t>(); }
	int32 Many() { const int32 N = Get<int32>(); return Bad ? 0 : N; } std::string Word() { const int N = Small(); if (End - P < N) { Bad = true; return {}; } P += N; return std::string((const char*)P - N, N); }
	void Part(PartDef& D) { D.Name = Word(); D.Pose = Get<PartPose>(); for (int Boxes = Middle(); Boxes > 0 && !Bad; --Boxes) for (int N = Small(); N > 0 && !Bad; --N) D.Faces.push_back(Get<Polygon>()); D.Children.resize(Bad ? 0 : Middle()); for (PartDef& C : D.Children) if (!Bad) Part(C); }
	AnimChannel Channel() { AnimChannel C; C.Target = Small(); for (int32 N = Many(); N > 0 && !Bad; --N) { AnimKey K; K.T = Get<float>(); K.Pre = Get<Vector3f>(); K.Post = Get<Vector3f>(); K.bCatmull = Small() != 0; C.Keys.push_back(K); } return C; }
};
static_assert(sizeof(Polygon) == 23 * sizeof(float) && sizeof(PartPose) == 9 * sizeof(float) && sizeof(Vector3f) == 3 * sizeof(float)); // they lie in the file as they are
}
bool LoadEntityData(const std::vector<std::uint8_t>& Bytes)
{
	if (Bytes.size() < 8 || std::memcmp(Bytes.data(), "MCE1", 4)) return false; Reader R{ Bytes.data() + 4, Bytes.data() + Bytes.size() }; for (int32 N = R.Many(); N > 0 && !R.Bad; --N) R.Part(Layers()[R.Word()]);
	for (int32 N = R.Many(); N > 0 && !R.Bad; --N) { AnimDef& A = Animations()[R.Word()]; A.Length = R.Get<float>(); A.bLoop = R.Small() != 0; for (int32 B = R.Many(); B > 0 && !R.Bad; --B) { auto& Bone = A.Bones.emplace_back(R.Word(), std::vector<AnimChannel>()); for (int32 C = R.Many(); C > 0 && !R.Bad; --C) Bone.second.push_back(R.Channel()); } }
	return !R.Bad && R.P == R.End;
}
}
