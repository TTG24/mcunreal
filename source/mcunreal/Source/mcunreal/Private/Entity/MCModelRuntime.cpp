#include "Entity/MCModelRuntime.h"
#include <cstring>

namespace mcm
{
std::unordered_map<std::string, PartDef>& Layers() { static std::unordered_map<std::string, PartDef> M; return M; }
std::unordered_map<std::string, AnimDef>& Animations() { static std::unordered_map<std::string, AnimDef> M; return M; }

namespace
{
	struct Reader
	{
		const std::uint8_t* P; const std::uint8_t* End; bool Bad = false;
		int U8() { if (P >= End) { Bad = true; return 0; } return *P++; } int U16() { const int A = U8(); return A | U8() << 8; } int32 I32() { const unsigned A = U16(); return (int32)(A | (unsigned)U16() << 16); }
		float F() { const int32 I = I32(); float V; std::memcpy(&V, &I, 4); return V; } std::string Str() { std::string S; for (int N = U8(); N > 0; --N) S.push_back((char)U8()); return S; }
		Vector3f V3() { Vector3f V; V.X = F(); V.Y = F(); V.Z = F(); return V; }
		void Part(PartDef& D)
		{
			D.Name = Str(); for (float& V : D.Pose.V) V = F();
			for (int C = U16(); C > 0 && !Bad; --C) for (int N = U8(); N > 0 && !Bad; --N) { Polygon G; for (float& V : G.Normal) V = F(); for (Vertex& V : G.V) { V.x = F(); V.y = F(); V.z = F(); V.u = F(); V.v = F(); } D.Faces.push_back(G); }
			const int N = U16(); D.Children.resize(Bad ? 0 : N); for (PartDef& C : D.Children) Part(C);
		}
	};
}

bool LoadEntityData(const std::vector<std::uint8_t>& B)
{
	if (B.size() < 8 || std::memcmp(B.data(), "MCE1", 4) != 0) return false;
	Reader R{ B.data() + 4, B.data() + B.size() };
	for (int32 N = R.I32(); N > 0 && !R.Bad; --N) { const std::string S = R.Str(); R.Part(Layers()[S]); }
	for (int32 N = R.I32(); N > 0 && !R.Bad; --N)
	{
		AnimDef& A = Animations()[R.Str()]; A.Length = R.F(); A.bLoop = R.U8() != 0;
		for (int32 Bn = R.I32(); Bn > 0 && !R.Bad; --Bn)
		{
			A.Bones.push_back({ R.Str(), {} });
			for (int32 C = R.I32(); C > 0 && !R.Bad; --C) { AnimChannel Ch; Ch.Target = R.U8(); for (int32 K = R.I32(); K > 0 && !R.Bad; --K) { AnimKey X; X.T = R.F(); X.Pre = R.V3(); X.Post = R.V3(); X.bCatmull = R.U8() != 0; Ch.Keys.push_back(X); } A.Bones.back().second.push_back(std::move(Ch)); }
		}
	}
	return !R.Bad && R.P == R.End;
}
}
