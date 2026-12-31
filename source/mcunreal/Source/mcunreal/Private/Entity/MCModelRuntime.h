// Models made of named parts, their recorded movements, and all that is known about a creature at the moment it is drawn. Shapes and movements are read from the player's own copy (Data/mcentities.bin); MCMobMotion.cpp moves the parts.
// Plain C++ without anything of Unreal, so that Tools/check_poses.sh can use it outside of the engine. Angles are radians unless a name says otherwise; lengths sixteenths of a block.
#pragma once
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mcm
{
using int32 = std::int32_t; using int64 = std::int64_t; constexpr double Circle = 6.283185307179586;

// ---- numbers ----

inline float WrapDeg(float A) { A = std::fmod(A, 360.0f); return A >= 180 ? A - 360 : A < -180 ? A + 360 : A; }                      // the same angle from -180 up to 180
inline float MixDeg(float T, float A, float B) { return A + T * WrapDeg(B - A); }                                                    // T of the short way from A to B
inline float MixRad(float T, float A, float B) { const float Way = B - A, Round = (float)Circle; return A + T * (Way - Round * std::floor(Way / Round + 0.5f)); }
inline float ZigZag(float T, float Long) { return std::fabs(std::fmod(T, Long) / Long - 0.5f) * 4 - 1; }                              // 1 at 0, -1 after half of Long, 1 again after all of it
struct Ease { static float inOutSine(float X) { return (1 - std::cos((float)Circle / 2 * X)) / 2; } static float inOutExpo(float X) { if (X <= 0 || X >= 1) return X > 0; const float Half = std::exp2(-std::fabs(20 * X - 10)) / 2; return X < 0.5f ? Half : 1 - Half; } };
struct Vector3f { float X = 0, Y = 0, Z = 0; }; struct Vec3 { double x = 0, y = 0, z = 0; };
struct Quat
{
	float W = 1, X = 0, Y = 0, Z = 0; static Quat Axis(float A, float Ax, float Ay, float Az) { const float S = std::sin(A / 2); return { std::cos(A / 2), Ax * S, Ay * S, Az * S }; }
	Quat operator*(const Quat& B) const { return { W * B.W - (X * B.X + Y * B.Y + Z * B.Z), W * B.X + X * B.W + (Y * B.Z - Z * B.Y), W * B.Y + Y * B.W + (Z * B.X - X * B.Z), W * B.Z + Z * B.W + (X * B.Y - Y * B.X) }; }
};

// ---- parts ----

struct Vertex { float x, y, z, u, v; }; struct Polygon { float Normal[3]; Vertex V[4]; };
struct PartPose { float x, y, z, xRot, yRot, zRot, xScale, yScale, zScale; }; constexpr int32 PoseNumbers = sizeof(PartPose) / sizeof(float);
struct PartDef { std::string Name; PartPose Pose{ 0, 0, 0, 0, 0, 0, 1, 1, 1 }; std::vector<Polygon> Faces; std::vector<PartDef> Children; }; // as it lies in the file, shared by all that use it

struct ModelPart : PartPose // turned about Z, then Y, then X. What hangs on it lies right behind it in memory
{
	bool visible = true, skipDraw = false; int32 Span = 1; const PartDef* Def = nullptr; // skipDraw: only itself is not drawn; Span: itself and all that hangs on it
	struct FKids { ModelPart *A, *B; struct It { ModelPart* P; ModelPart& operator*() const { return *P; } It& operator++() { P += P->Span; return *this; } bool operator!=(const It& O) const { return P != O.P; } }; It begin() const { return { A }; } It end() const { return { B }; } };
	FKids Kids() const { ModelPart* Me = const_cast<ModelPart*>(this); return { Me + 1, Me + Span }; }
	ModelPart* Child(std::string_view Name) const;  // one that belongs to nothing if there is none, so that nobody has to ask
	ModelPart* Below(std::string_view Name) const;  // at any depth; null if there is none
	void Rest() { static_cast<PartPose&>(*this) = Def->Pose; } void RestAll() { for (ModelPart *P = this, *End = this + Span; P != End; ++P) P->Rest(); }
	void MoveTo(float X, float Y, float Z) { x = X; y = Y; z = Z; }
	void TurnBy(const Quat& Q); // on top of how it is turned now
};
class Parts // a shape with parts of its own that can be moved
{
	std::vector<ModelPart> All;
public:
	explicit Parts(const PartDef& D); ModelPart* Root() { return All.data(); }
};

// ---- recorded movements ----

struct AnimClock { int32 Start = -1; bool bOn = false; bool Runs() const { return bOn; } }; using FMCAnimClock = AnimClock; // Start: the age at which it began
struct AnimKey { float T; Vector3f Pre, Post; bool bCatmull; }; struct AnimChannel { int Target; std::vector<AnimKey> Keys; };  // Pre: on the way to this key, Post: on the way from it; Target 0 place, 1 turn, 2 size
struct AnimDef { float Length = 0; bool bLoop = false; std::vector<std::pair<std::string, std::vector<AnimChannel>>> Bones; };
std::unordered_map<std::string, PartDef>& Layers();       // "pig#main"
std::unordered_map<std::string, AnimDef>& Animations();
bool LoadEntityData(const std::vector<std::uint8_t>& Bytes);

class Recording // one movement on the parts of one model; what the file does not have moves nothing
{
	const AnimDef* Def = nullptr; std::vector<std::pair<ModelPart*, const AnimChannel*>> Tracks;
public:
	Recording() = default; Recording(const std::string& Name, ModelPart* Root);
	void At(float Seconds, float Size = 1) const;
	void Since(const AnimClock& C, float Age) const { if (C.bOn) At((float)(int64)((Age - C.Start) * 50) / 1000); }
	void Walked(float Way, float Speed, float Pace, float Size) const { const float S = Speed * Size; At((float)(int64)(Way * 50 * Pace) / 1000, S < 1 ? S : 1); }
};

// ---- what is known ----

struct RenderState
{
#define MCF(Type, Name, Default) Type Name = Default;
#include "MCRenderStateFields.inl"
#undef MCF
	int32 swingHand = -1, swingType = 1;             // 0 main hand, 1 the other, -1 none; a SwingAnimationType
	bool mainHandEmpty = true, leftHandEmpty = true, rightHandEmpty = true, carriedBlockEmpty = true, bodyItemEmpty = true, bodyArmorEmpty = true, hasLookTarget = false, hasBeamOffset = false;
	float spearSway[2][3] = {};                      // left, right arm: how a spear that is being used turns it about Y, Z, X
	Vec3 lookAtPosition, lookDirection, eyePosition, beamOffset; float xHeadRots[2] = {}, yHeadRots[2] = {}; // of guardians; to the crystal that heals; the side heads of a wither
	Vector3f stand_headPose, stand_bodyPose, stand_leftArmPose{ -10, 0, -10 }, stand_rightArmPose{ -15, 0, 10 }, stand_leftLegPose{ -1, 0, -1 }, stand_rightLegPose{ 1, 0, 1 }; // degrees
	struct Sample { double Y = 0; float YRot = 0; }; Sample flightHistory[64]; // of a dragon, a tick apart, the newest first
	Sample Past(int32 Ticks) const { const Sample &New = flightHistory[Ticks & 63], &Old = flightHistory[(Ticks + 1) & 63]; return { Old.Y + (New.Y - Old.Y) * partialTicks, MixDeg(partialTicks, Old.YRot, New.YRot) }; }
	int32 Arm(int32 Side) const { return Side ? rightArmPose : leftArmPose; }
};
inline int32 SideOfHand(int32 Hand, int32 MainArm) { return Hand ? 1 - MainArm : MainArm; } struct SwingAnimationType { enum : int32 { NONE, WHACK, STAB }; };

struct Model
{
	Parts Own; ModelPart* root; // usually the first part; a few models hang everything on an inner one
	explicit Model(const PartDef& D) : Own(D), root(Own.Root()) {} Model(const Model&) = delete; virtual ~Model() {} virtual void Animate(const RenderState&) { Own.Root()->RestAll(); } // puts every part where it belongs at this moment
};
std::unique_ptr<Model> MakeModel(const std::string& Kind, const std::string& Layer); // the shape Layer ("pig#main") with the motion Kind null if either is unknown
}
