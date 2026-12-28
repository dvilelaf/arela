#pragma once

// data/solids.bin has the shapes of David's models, which are not in the public repository
// (docs/licenses.md). Without it, what flies round them is not tried.
#include <cstdio>
#include <fstream>

inline constexpr const char *SolidsFile = ARELA_REPO "/core/tests/data/solids.bin";
inline constexpr int Skipped = 77; // what ctest shows as skipped

inline bool without_models() {
    if (std::ifstream(SolidsFile))
        return false;
    std::printf("skipped: %s is not here, it has the shapes of David's models\n", SolidsFile);
    return true;
}
