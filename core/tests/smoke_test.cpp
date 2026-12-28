#include "arela/sea.h"
#include "arela/terrain.h"
#include "arela/vec.h"
#include "arela/wind.h"
#include "check.h"

using namespace arela;

static bool same(const Vec3 &a, const Vec3 &b) { return length(a - b) < 1e-12; }

int main() {
    const Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    CHECK(same(x + y, {1, 1, 0}));
    CHECK(same(x - y, {1, -1, 0}));
    CHECK(same(x * 2.0, 2.0 * x));
    CHECK(dot(x, y) == 0.0);
    CHECK(same(cross(x, y), z));
    CHECK(length({3, 4, 0}) == 5.0);
    CHECK(same(normalized({0, 0, 7}), z));
    CHECK(same(normalized({0, 0, 0}), {0, 0, 0}));
    return check_result();
}
