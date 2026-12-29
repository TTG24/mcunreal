// PERF JOB 1 (TASK-PERF) — rate-limit log util. Header-only, game-thread only:
// every throttled UE_LOG call-site in mcunreal runs on the game thread (chunk mesh
// apply, world tick, connection dispatch). Worker-thread call-sites (MeshJobPool
// builds) use their own one-shot/thread_local probes, not this map.
//
// Semantics (task card): log the 1st occurrence of each key, then every Nth.
#pragma once

#include "CoreMinimal.h"

namespace MCLogThrottle
{
	// One shared counter map: ShouldLog/GetCount must agree (a second static map here
	// would make GetCount always read 0). Inline function statics are program-wide.
	inline TMap<FName, int32>& Counts()
	{
		static TMap<FName, int32> C; // game-thread only, see header note
		return C;
	}

	// True on the 1st call per Key and every Nth call thereafter. N<=1 => always true.
	inline bool ShouldLog(const TCHAR* Key, int32 N)
	{
		int32& C = Counts().FindOrAdd(FName(Key));
		++C;
		return C == 1 || N <= 1 || (C % N) == 0;
	}

	// Occurrence count for a key (for summary logs). 0 if never seen.
	inline int32 GetCount(const TCHAR* Key)
	{
		const int32* C = Counts().Find(FName(Key));
		return C ? *C : 0;
	}
}