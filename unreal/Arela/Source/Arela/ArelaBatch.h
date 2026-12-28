#pragma once

#include "CoreMinimal.h"

// Many jobs in one session, so that the engine starts once. scripts/ue-batch writes them.
//   -ArelaBatch=<file>   a line for each job: the arguments that would start the game for it
//   -ArelaCmds=<a;b>     in a job: console commands, first of all
namespace ArelaBatch {
void Begin();             // the arguments of this job take the place of the last one's
bool Next(UWorld &World); // begins the game again for the next job, if there is one
} // namespace ArelaBatch
