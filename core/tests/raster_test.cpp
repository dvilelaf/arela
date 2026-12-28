#include "arela/raster.h"
#include "check.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static void write(const std::string &base, const std::vector<float> &data, const char *json) {
    std::FILE *f = std::fopen((base + ".f32").c_str(), "wb");
    std::fwrite(data.data(), sizeof(float), data.size(), f);
    std::fclose(f);
    f = std::fopen((base + ".json").c_str(), "wb");
    std::fputs(json, f);
    std::fclose(f);
}

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
    const std::string base = "raster_test_tmp";
    // 3 x 2, 10 m cells, first pixel centre at east 100, north 200.
    const std::vector<float> data = {1, 2, 3, 4, -9999, 6};
    const char *json =
        R"({"width": 3, "height": 2, "cell_m": 10, "east0_m": 100, "north0_m": 200})";
    write(base, data, json);
    arela::RasterTerrain r;
    CHECK(near(r.height(100, 200), -30)); // nothing loaded yet
    CHECK(r.load(base + ".f32"));
    CHECK(near(r.height(100, 200), 1));
    CHECK(near(r.height(120, 200), 3));
    CHECK(near(r.height(100, 190), 4)); // rows go south
    CHECK(near(r.height(120, 190), 6));
    CHECK(near(r.height(105, 200), 1.5));
    CHECK(near(r.height(100, 195), 2.5));
    CHECK(near(r.height(110, 190), -30)); // no-data
    CHECK(near(r.height(95, 205), 1));    // outer half pixel still belongs to the raster
    CHECK(near(r.height(94.9, 200), -30));
    CHECK(near(r.height(125.1, 200), -30));
    CHECK(near(r.height(100, 205.1), -30));
    CHECK(near(r.height(100, 184.9), -30));
    CHECK(near(r.height(std::nan(""), 0), -30));

    CHECK(!r.load("does_not_exist.f32"));
    write(base, {1, 2}, json); // truncated data
    CHECK(!r.load(base + ".f32"));
    write(base, data, R"({"width": 3})"); // incomplete header
    CHECK(!r.load(base + ".f32"));
    CHECK(near(r.height(100, 200), 1)); // previous contents kept

    std::remove((base + ".f32").c_str());
    std::remove((base + ".json").c_str());
    return check_result();
}
