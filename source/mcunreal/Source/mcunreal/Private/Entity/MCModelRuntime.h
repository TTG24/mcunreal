// The parts of net.minecraft.client.model.geom / .animation and Mth that entity pose code needs, in plain C++ (no Unreal types), so the translated
// models in MCEntityPoses.generated.cpp read like the Java source and can be checked outside the engine (Tools/dev_tests/pose_check.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#pragma push_macro("PI")
#pragma push_macro("min")
#pragma push_macro("max")
#undef PI // Unreal and Windows macros
#undef min
#undef max

namespace mcm
{
using int32 = std::int32_t; using int64 = std::int64_t;
template <class T> using List = std::vector<T>;

struct Math
{
	static constexpr double PI = 3.14159265358979323846;
	template <class A, class B> static auto min(A a, B b) { using T = std::common_type_t<A, B>; return (T)a < (T)b ? (T)a : (T)b; }
	template <class A, class B> static auto max(A a, B b) { using T = std::common_type_t<A, B>; return (T)a > (T)b ? (T)a : (T)b; }
	template <class A, class B, class C> static auto clamp(A v, B lo, C hi) { using T = std::common_type_t<A, B, C>; return (T)v < (T)lo ? (T)lo : (T)v > (T)hi ? (T)hi : (T)v; }
	template <class A> static A abs(A a) { return a < 0 ? -a : a; }
	template <class A> static A signum(A a) { return (A)(a > 0 ? 1 : a < 0 ? -1 : 0); }
	static double sin(double a) { return std::sin(a); } static double cos(double a) { return std::cos(a); } static double sqrt(double a) { return std::sqrt(a); }
	static double pow(double a, double b) { return std::pow(a, b); }
};
struct Mth
{
	static const float* Table() { static const std::vector<float> S = [] { std::vector<float> s(65536); for (int i = 0; i < 65536; ++i) s[i] = (float)std::sin(i / 10430.378350470453); s[0] = 0; s[16384] = 1; s[32768] = 0; s[49152] = -1; return s; }(); return S.data(); }
	static float sin(double i) { return i >= 0.0 ? Table()[(int64)(i * 10430.378350470453 + 0.5) & 65535] : -Table()[(int64)(-i * 10430.378350470453 + 0.5) & 65535]; }
	static float cos(double i) { return Table()[(int64)((i >= 0.0 ? i : -i) * 10430.378350470453 + 16384.0 + 0.5) & 65535]; }
	static float sqrt(float x) { return std::sqrt(x); } static float abs(float x) { return std::fabs(x); } static float square(float x) { return x * x; }
	static float lerp(float a, float p0, float p1) { return p0 + a * (p1 - p0); }
	static float clampedLerp(float f, float a, float b) { return f < 0 ? a : f > 1 ? b : lerp(f, a, b); }
	static float inverseLerp(float v, float a, float b) { return (v - a) / (b - a); }
	static float wrapDegrees(float a) { float n = std::fmod(a, 360.0f); if (n >= 180.0f) n -= 360.0f; if (n < -180.0f) n += 360.0f; return n; }
	static float rotLerp(float a, float f, float t) { return f + a * wrapDegrees(t - f); }
	static float rotLerpRad(float a, float f, float t) { float d = t - f; while (d < (float)-Math::PI) d += (float)(Math::PI * 2); while (d >= (float)Math::PI) d -= (float)(Math::PI * 2); return f + a * d; }
	static float triangleWave(float i, float p) { return (std::fabs(std::fmod(i, p) - p * 0.5f) - p * 0.25f) / (p * 0.25f); }
	static float catmullrom(float a, float p0, float p1, float p2, float p3) { return 0.5f * (2.0f * p1 + (p2 - p0) * a + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * a * a + (3.0f * p1 - p0 - 3.0f * p2 + p3) * a * a * a); }
	static int32 floor(float v) { return (int32)std::floor(v); }
};
struct Ease // net.minecraft.util.Ease
{
	static float sq(float x) { return x * x; } static float cu(float x) { return x * x * x; }
	static float inQuad(float x) { return x * x; } static float outQuart(float x) { return 1.0f - sq(sq(1.0f - x)); } static float outCubic(float x) { return 1.0f - cu(1.0f - x); }
	static float inOutSine(float x) { return -(Mth::cos((float)Math::PI * x) - 1.0f) / 2.0f; }
	static float inOutExpo(float x) { return x < 0.5f ? (x == 0.0f ? 0.0f : (float)(std::pow(2.0, 20.0 * x - 10.0) / 2.0)) : x == 1.0f ? 1.0f : (float)((2.0 - std::pow(2.0, -20.0 * x + 10.0)) / 2.0); }
	static float outBack(float x) { return 1.0f + 2.70158f * cu(x - 1.0f) + 1.70158f * sq(x - 1.0f); }
	static float outCirc(float x) { return (float)std::sqrt(1.0f - sq(x - 1.0f)); } static float inCirc(float x) { return (float)(-std::sqrt(1.0f - x * x)) + 1.0f; }
	static float inOutBack(float x) { const float c = 2.5949094f; return x < 0.5f ? 4.0f * x * x * ((c + 1) * 2.0f * x - c) / 2.0f : ((2.0f * x - 2.0f) * (2.0f * x - 2.0f) * ((c + 1) * (x * 2.0f - 2.0f) + c) + 2.0f) / 2.0f; }
	static float inOutElastic(float x) { const float c = (float)(Math::PI * 4.0 / 9.0); if (x == 0.0f) return 0.0f; if (x == 1.0f) return 1.0f; const float s = Mth::sin((20.0 * x - 11.125) * c); return x < 0.5f ? (float)(-(std::pow(2.0, 20.0 * x - 10.0) * s) / 2.0) : (float)(std::pow(2.0, -20.0 * x + 10.0) * s / 2.0 + 1.0); }
};

struct Vector3f { float X = 0, Y = 0, Z = 0; float x() const { return X; } float y() const { return Y; } float z() const { return Z; } };
struct Quat // joml Quaternionf, only what rotateBy needs
{
	float W = 1, X = 0, Y = 0, Z = 0;
	static Quat Axis(float A, float x, float y, float z) { const float S = std::sin(A * 0.5f); return { std::cos(A * 0.5f), x * S, y * S, z * S }; }
	Quat operator*(const Quat& B) const { return { W * B.W - X * B.X - Y * B.Y - Z * B.Z, W * B.X + X * B.W + Y * B.Z - Z * B.Y, W * B.Y - X * B.Z + Y * B.W + Z * B.X, W * B.Z + X * B.Y - Y * B.X + Z * B.W }; }
};
struct Vec3
{
	double x = 0, y = 0, z = 0; Vec3() {} Vec3(double X, double Y, double Z) : x(X), y(Y), z(Z) {}
	Vec3 normalize() const { const double L = std::sqrt(x * x + y * y + z * z); return L < 1.0E-5 ? Vec3() : Vec3(x / L, y / L, z / L); }
	Vec3 yRot(float A) const { const float C = Mth::cos(A), S = Mth::sin(A); return Vec3(x * C + z * S, y, z * C - x * S); }
	double dot(const Vec3& V) const { return x * V.x + y * V.y + z * V.z; }
};
template <class T, class... R> std::vector<T> ListOf(T A, R... B) { return { A, B... }; }
template <class T> int32 Len(const std::vector<T>& V) { return (int32)V.size(); }
struct PartPose { float V[9] = { 0, 0, 0, 0, 0, 0, 1, 1, 1 }; float x() const { return V[0]; } float y() const { return V[1]; } float z() const { return V[2]; } float xRot() const { return V[3]; } float yRot() const { return V[4]; } float zRot() const { return V[5]; } };

struct Vertex { float x, y, z, u, v; };                 // model units (1/16 block), normalised texture uv
struct Polygon { float Normal[3]; Vertex V[4]; };
struct PartDef { std::string Name; PartPose Pose; std::vector<Polygon> Faces; std::vector<PartDef> Children; }; // one exported layer, shared by all entities

struct ModelPart
{
	float x = 0, y = 0, z = 0, xRot = 0, yRot = 0, zRot = 0, xScale = 1, yScale = 1, zScale = 1;
	bool visible = true, skipDraw = false;
	const PartDef* Def = nullptr;
	std::vector<std::unique_ptr<ModelPart>> Children;

	explicit ModelPart(const PartDef& D) : Def(&D) { for (const PartDef& C : D.Children) Children.emplace_back(new ModelPart(C)); resetPose(); }
	ModelPart* Find(const std::string& N) const { for (auto& C : Children) if (C->Def->Name == N) return C.get(); return nullptr; }
	bool hasChild(const std::string& N) const { return Find(N) != nullptr; }
	ModelPart* getChild(const std::string& N) const { ModelPart* P = Find(N); if (P) return P; static const PartDef Empty; static ModelPart Missing(Empty); Missing.Def = &Empty; ++MissingParts(); return &Missing; }
	static int& MissingParts() { static int N = 0; return N; }
	const PartPose& getInitialPose() const { return Def->Pose; }
	PartPose storePose() const { return PartPose{ { x, y, z, xRot, yRot, zRot, 1, 1, 1 } }; }
	void loadPose(const PartPose& P) { x = P.V[0]; y = P.V[1]; z = P.V[2]; xRot = P.V[3]; yRot = P.V[4]; zRot = P.V[5]; xScale = P.V[6]; yScale = P.V[7]; zScale = P.V[8]; }
	void resetPose() { loadPose(Def->Pose); }
	void setPos(float X, float Y, float Z) { x = X; y = Y; z = Z; }
	void setRotation(float X, float Y, float Z) { xRot = X; yRot = Y; zRot = Z; }
	void offsetPos(const Vector3f& V) { x += V.X; y += V.Y; z += V.Z; }
	void offsetRotation(const Vector3f& V) { xRot += V.X; yRot += V.Y; zRot += V.Z; }
	void offsetScale(const Vector3f& V) { xScale += V.X; yScale += V.Y; zScale += V.Z; }
	void rotateBy(const Quat& Q) // old ZYX rotation times Q, back to ZYX angles
	{
		const Quat R = Quat::Axis(zRot, 0, 0, 1) * Quat::Axis(yRot, 0, 1, 0) * Quat::Axis(xRot, 1, 0, 0) * Q;
		const float m02 = 2 * (R.X * R.Z - R.W * R.Y), m12 = 2 * (R.Y * R.Z + R.W * R.X), m22 = 1 - 2 * (R.X * R.X + R.Y * R.Y), m01 = 2 * (R.X * R.Y + R.W * R.Z), m00 = 1 - 2 * (R.Y * R.Y + R.Z * R.Z);
		setRotation(std::atan2(m12, m22), std::atan2(-m02, std::sqrt(1 - m02 * m02)), std::atan2(m01, m00));
	}
	void Collect(std::vector<ModelPart*>& Out) { Out.push_back(this); for (auto& C : Children) C->Collect(Out); }
	ModelPart* Lookup(const std::string& N) { if (ModelPart* P = Find(N)) return P; for (auto& C : Children) if (ModelPart* P = C->Lookup(N)) return P; return nullptr; }
};

struct AnimClock // AnimationState
{
	int32 Start = -1; bool bOn = false;
	bool isStarted() const { return bOn; }
	int64 getTimeInMillis(float Age) const { return (int64)((Age - (float)Start) * 50.0f); }
};

struct AnimKey { float T; Vector3f Pre, Post; bool bCatmull; };
struct AnimChannel { int Target; std::vector<AnimKey> Keys; };
struct AnimDef { float Length = 0; bool bLoop = false; std::vector<std::pair<std::string, std::vector<AnimChannel>>> Bones; };
std::unordered_map<std::string, PartDef>& Layers();       // "pig#main"
std::unordered_map<std::string, AnimDef>& Animations();   // "RabbitAnimation.HOP"
bool LoadEntityData(const std::vector<std::uint8_t>& Bytes); // Content/MCUnreal/Data/mcentities.bin

struct KeyframeAnimation
{
	const AnimDef* Def = nullptr; std::vector<std::pair<ModelPart*, const AnimChannel*>> Entries;
	KeyframeAnimation() {}
	KeyframeAnimation(const char* Name, ModelPart* Root) { auto It = Animations().find(Name); if (It == Animations().end()) return; Def = &It->second; for (auto& B : Def->Bones) { ModelPart* P = B.first == "root" ? Root : Root->Lookup(B.first); if (P) for (auto& C : B.second) Entries.push_back({ P, &C }); } }
	void applyStatic() const { apply((int64)0, 1.0f); }
	void applyWalk(float Pos, float Speed, float SpeedFactor, float ScaleFactor) const { apply((int64)(Pos * 50.0f * SpeedFactor), Math::min(Speed * ScaleFactor, 1.0f)); }
	void apply(const AnimClock& S, float Now, float SpeedFactor = 1.0f) const { if (S.isStarted()) apply((int64)((float)S.getTimeInMillis(Now) * SpeedFactor), 1.0f); }
	void apply(int64 Millis, float Scale) const
	{
		if (!Def) return;
		float T = (float)Millis / 1000.0f; if (Def->bLoop) T = std::fmod(T, Def->Length);
		for (auto& E : Entries)
		{
			const auto& K = E.second->Keys; const int N = (int)K.size(); int I = 0; while (I < N && !(T <= K[I].T)) ++I;
			const int P = std::max(0, I - 1), X = std::min(N - 1, P + 1); const float A = X != P ? Math::clamp((T - K[P].T) / (K[X].T - K[P].T), 0.0f, 1.0f) : 0.0f;
			Vector3f V;
			if (K[X].bCatmull) { const Vector3f &a = K[std::max(0, P - 1)].Post, &b = K[P].Post, &c = K[X].Post, &d = K[std::min(N - 1, X + 1)].Post; V = { Mth::catmullrom(A, a.X, b.X, c.X, d.X) * Scale, Mth::catmullrom(A, a.Y, b.Y, c.Y, d.Y) * Scale, Mth::catmullrom(A, a.Z, b.Z, c.Z, d.Z) * Scale }; }
			else { const Vector3f &a = K[P].Post, &b = K[X].Pre; V = { (a.X + (b.X - a.X) * A) * Scale, (a.Y + (b.Y - a.Y) * A) * Scale, (a.Z + (b.Z - a.Z) * A) * Scale }; }
			if (E.second->Target == 0) E.first->offsetPos(V); else if (E.second->Target == 1) E.first->offsetRotation(V); else E.first->offsetScale(V);
		}
	}
};

using FMCAnimClock = AnimClock;
struct RenderState // union of all 26.4 entity render states, vanilla field names; enums are ordinals
{
#define MCF(Type, Name, Default) Type Name = Default;
#include "MCRenderStateFields.inl"
#undef MCF
	// Values vanilla keeps in objects.
	int32 swingHand = -1, swingType = 1;   // currentSwing: hand (0 main, 1 off, -1 none) and SwingAnimationType
	bool mainHandEmpty = true, leftHandEmpty = true, rightHandEmpty = true, carriedBlockEmpty = true, bodyItemEmpty = true, bodyArmorEmpty = true, hasLookTarget = false;
	float spearSway[2][3] = {};             // y, z, x turn of the left / right arm while it uses a kinetic weapon (MCSpearAnim::ThirdPersonHandSway)
	Vec3 lookAtPosition, lookDirection, eyePosition; // guardian eye
	float xHeadRots[2] = {}, yHeadRots[2] = {};      // wither side heads
	Vector3f stand_headPose, stand_bodyPose, stand_leftArmPose{ -10, 0, -10 }, stand_rightArmPose{ -15, 0, 10 }, stand_leftLegPose{ -1, 0, -1 }, stand_rightLegPose{ 1, 0, 1 };
	struct Sample { double Y = 0; float YRot = 0; double y() const { return Y; } float yRot() const { return YRot; } };
	Sample flightHistory[64];              // ender dragon, index = ticks ago
	Sample getHistoricalPos(int32 Delay) const { const Sample &A = flightHistory[Delay & 63], &B = flightHistory[(Delay + 1) & 63]; return { B.Y + (A.Y - B.Y) * partialTicks, Mth::rotLerp(partialTicks, B.YRot, A.YRot) }; }
	Vec3 beamOffset; bool hasBeamOffset = false;      // EnderDragonRenderState.beamOffset @Nullable; set EnderDragonRenderer.java:200-206, read :76-80
	float getHeadPartYOffset(int32 Part, const Sample& Body, const Sample& P) const { return (float)(isLandingOrTakingOff ? Part / Math::max(distanceToEgg / 4.0, 1.0) : isSitting ? (double)Part : Part == 6 ? 0.0 : P.Y - Body.Y); }
	int32 getArmPose(int32 Arm) const { return Arm == 0 ? leftArmPose : rightArmPose; }
	float getBodyRollAngle(float Offset) const { const float P = Math::clamp((shakeAnim + Offset) / 1.8f, 0.0f, 1.0f); return Mth::sin(P * (float)Math::PI) * Mth::sin(P * (float)Math::PI * 11.0f) * 0.15f * (float)Math::PI; }
};
inline int32 asArm(int32 Hand, int32 MainArm) { return Hand == 0 ? MainArm : 1 - MainArm; } // InteractionHand.asArm; arm 0 = left, 1 = right
struct SwingAnimationType { enum : int32 { NONE, WHACK, STAB }; };

struct Model
{
	std::unique_ptr<ModelPart> Owned; ModelPart* root = nullptr; std::vector<ModelPart*> allParts;
	explicit Model(ModelPart* R) : root(R) { R->Collect(allParts); }
	virtual ~Model() {}
	void resetPose() { for (ModelPart* P : allParts) P->resetPose(); }
	virtual void setupAnim(const RenderState&) { resetPose(); }
};
struct EntityModel : Model { using Model::Model; };
// A posed instance of model class Class ("PigModel") on exported layer Layer ("pig#main"); null if either is unknown.
std::unique_ptr<Model> MakeModel(const std::string& Class, const std::string& Layer);
}
#pragma pop_macro("max")
#pragma pop_macro("min")
#pragma pop_macro("PI")
