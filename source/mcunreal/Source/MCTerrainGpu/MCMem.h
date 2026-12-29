// MCMem.h: labels for memory, so that a run with -llm -llmcsv shows how much every part of the game takes (tags MC/...). A label counts what is asked for while its block runs, inner ones win. Nothing is left of it in a shipping build.
#pragma once
#include "HAL/LowLevelMemTracker.h"
#define MC_MEM(Name) LLM_SCOPE_BYNAME(TEXT("MC/" Name))
