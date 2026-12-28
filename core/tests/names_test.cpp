#include "arela/names.h"
#include "check.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace arela;

namespace {

struct Hills : Terrain {
    double wall = 0; // m, a ridge across the north at 1000 m
    double own = 0;  // m, ground from 1900 m on
    double height(double, double y) const override {
        return std::fabs(y - 1000) < 60 ? wall : y > 1900 ? own : 0;
    }
};

// From `eye`, level, towards an azimuth in degrees.
NameView look(Vec3 eye, double azimuth) {
    const double a = azimuth * M_PI / 180;
    return {eye,       {std::sin(a), std::cos(a), 0}, {std::cos(a), -std::sin(a), 0},
            {0, 0, 1}, std::tan(40 * M_PI / 180),     16.0 / 9};
}

double width(const char *name) { return 0.55 * double(std::string(name).size()); }

const NameOnScreen *find(const PlaceNames &names, const char *name) {
    for (const NameOnScreen &n : names.shown())
        if (std::string(n.place->name) == name)
            return &n;
    return nullptr;
}

void settle(PlaceNames &names, const NameView &view, const Terrain &relief, bool on = true) {
    for (int i = 0; i < 180; ++i)
        names.update(view, relief, on, 1 / 60.0);
}

bool overlap(const NameOnScreen &a, const NameOnScreen &b) {
    return std::fabs(a.x - b.x) <
               0.5 * (width(a.place->name) * a.size + width(b.place->name) * b.size) &&
           std::fabs(a.y - b.y) < 0.5 * (a.size + b.size);
}

void test_key() {
    const std::vector<Place> list = {{"Cabo", PlaceKind::Cape, 1, {0, 2000, 0}}};
    PlaceNames names(list, width);
    const Hills flat;
    const NameView view = look({0, 0, 50}, 0);
    settle(names, view, flat, false);
    CHECK(names.shown().empty());
    names.update(view, flat, true, 1 / 60.0);
    CHECK(names.shown().empty() || names.shown()[0].ink < 0.1); // comes softly
    settle(names, view, flat);
    CHECK(names.shown().size() == 1 && names.shown()[0].ink > 0.99);
    CHECK(std::fabs(names.shown()[0].x - 8.0 / 9) < 1e-9); // in the middle, over the place
    names.update(view, flat, false, 1 / 60.0);
    CHECK(names.shown().size() == 1 && names.shown()[0].ink > 0.9); // and goes softly
    settle(names, view, flat, false);
    CHECK(names.shown().empty());
}

void test_not_over_the_caption() {
    const std::vector<Place> list = {{"Cabo", PlaceKind::Cape, 1, {0, 2000, 0}},
                                     {"Illa", PlaceKind::Cape, 1, {1200, 2000, 0}}};
    PlaceNames names(list, width);
    const Hills flat;
    NameView view = look({0, 0, 50}, 0);
    settle(names, view, flat);
    CHECK(find(names, "Cabo") && find(names, "Illa"));
    view.caption_half = 0.2;
    view.caption_high = 0.05;
    const double at = view.caption_y = find(names, "Cabo")->y;
    const double illa = find(names, "Illa")->y;
    settle(names, view, flat);
    const NameOnScreen *cabo = find(names, "Cabo");
    CHECK(cabo && cabo->y + 0.5 * cabo->size <= at - 0.05 + 1e-3); // stands aside, over it
    CHECK(cabo && cabo->foot > cabo->y && std::fabs(cabo->foot_x - 8.0 / 9) < 1e-9); // a line
    CHECK(find(names, "Illa") && find(names, "Illa")->y == illa); // only the one in its way
    view.caption_half = 0;
    settle(names, view, flat);
    CHECK(find(names, "Cabo") && std::fabs(find(names, "Cabo")->y - at) < 1e-3);
}

void test_reach_and_direction() {
    const std::vector<Place> list = {{"Grande", PlaceKind::Hill, 1, {-1500, 5000, 0}},
                                     {"Pequena", PlaceKind::Hill, 4, {1500, 5000, 0}},
                                     {"Detras", PlaceKind::Hill, 1, {0, -3000, 0}}};
    const Hills flat;
    PlaceNames far(list, width);
    settle(far, look({0, 0, 50}, 0), flat);
    CHECK(find(far, "Grande") && !find(far, "Pequena") && !find(far, "Detras"));
    PlaceNames near(list, width);
    settle(near, look({1500, 4200, 50}, 0), flat);
    CHECK(find(near, "Pequena"));
}

void test_hidden_by_a_hill_but_not_by_its_own() {
    const std::vector<Place> list = {{"Cabo", PlaceKind::Cape, 1, {0, 2000, 0}}};
    const NameView view = look({0, 0, 50}, 0);
    Hills relief;
    relief.own = 40;
    PlaceNames names(list, width);
    settle(names, view, relief);
    CHECK(find(names, "Cabo"));
    relief.wall = 200;
    names.update(view, relief, true, 1 / 60.0);
    CHECK(find(names, "Cabo")); // not at once
    settle(names, view, relief);
    CHECK(!find(names, "Cabo"));
    relief.wall = 40; // 5 m under the line of sight to its headland, but trees stand on it
    settle(names, view, relief);
    CHECK(!find(names, "Cabo"));
}

// Monte Herbeira from O Limo: its summit is far behind the rim of its own plateau.
void test_a_great_mountain_is_named_behind_its_rim() {
    struct : Terrain {
        double height(double, double y) const override { return y > 1800 ? 590 : 0; }
    } plateau;
    const NameView view = look({0, 0, 380}, 0);
    for (const int rank : {1, 2}) {
        const std::vector<Place> list = {{"Monte", PlaceKind::Hill, rank, {0, 3000, 608}}};
        PlaceNames names(list, width);
        settle(names, view, plateau);
        CHECK(bool(find(names, "Monte")) == (rank == 1));
    }
}

// As the camera goes down the peak climbs to the top edge: the name slides down and stays, until
// the peak is out of the picture. The name of a cape goes out at the edge, as always.
void test_a_mountain_keeps_its_name_at_the_top_edge() {
    const Hills flat;
    const double scale = 0.5 * 16 / 9 / std::tan(40 * M_PI / 180);
    const auto at = [&](PlaceKind kind, double peak) { // `peak`, in heights from the top
        const std::vector<Place> list = {
            {"Monte", kind, 1, {0, 3000, 50 + 3000 * (0.5 - peak) / scale}}};
        PlaceNames names(list, width);
        settle(names, look({0, 0, 50}, 0), flat);
        const NameOnScreen *n = find(names, "Monte");
        return n ? *n : NameOnScreen{};
    };
    for (const double peak : {0.3, 0.15, 0.1, 0.05, 0.01}) {
        const NameOnScreen n = at(PlaceKind::Hill, peak);
        CHECK(n.ink > 0.99);
        CHECK(n.y - 0.5 * n.size > 0.02 && std::fabs(n.y - peak) < 0.07);
    }
    CHECK(at(PlaceKind::Hill, 0.15).y < 0.15); // over the peak while there is room
    CHECK(at(PlaceKind::Hill, -0.06).ink == 0);
    CHECK(at(PlaceKind::Cape, 0.05).ink < 0.1);
}

void test_a_notch_does_not_blink() {
    const std::vector<Place> list = {{"Cabo", PlaceKind::Cape, 1, {0, 2000, 0}}};
    const NameView view = look({0, 0, 50}, 0);
    Hills relief;
    PlaceNames names(list, width);
    settle(names, view, relief);
    for (int i = 0; i < 300; ++i) {
        relief.wall = i % 20 < 10 ? 200 : 0;
        names.update(view, relief, true, 1 / 60.0);
        CHECK(find(names, "Cabo") && find(names, "Cabo")->ink > 0.99);
    }
}

// Flying towards a place it is behind the bird: its name is read over the wings.
void test_beside_the_bird() {
    const std::vector<Place> list = {{"Cabo", PlaceKind::Cape, 1, {0, 2000, 0}}};
    NameView view = look({0, 0, 50}, 0);
    view.bird_x = 8.0 / 9;
    view.bird_y = 0.5;
    view.bird_radius = 0.27;
    view.bird_high = 0.12;
    PlaceNames names(list, width);
    settle(names, view, Hills());
    const NameOnScreen *n = find(names, "Cabo");
    CHECK(n && n->ink > 0.99 && n->y + 0.5 * n->size <= 0.5 - 0.12 + 1e-3);
    CHECK(n && n->foot == 0); // no line through the bird
    // It goes there softly when the bird comes.
    PlaceNames other(list, width);
    view.bird_radius = 0;
    settle(other, view, Hills());
    double was = find(other, "Cabo")->y;
    CHECK(find(other, "Cabo")->foot == 0); // no line where none is needed
    view.bird_radius = 0.27;
    for (int i = 0; i < 180; ++i) {
        other.update(view, Hills(), true, 1 / 60.0);
        const NameOnScreen *now = find(other, "Cabo");
        CHECK(now && std::fabs(now->y - was) < 0.02 && now->ink > 0.99);
        was = now ? now->y : was;
    }
    view.bird_high = 0.4; // nowhere to go
    settle(other, view, Hills());
    CHECK(other.shown().empty());
}

// A cape is its headland, not only the stones at its foot.
void test_a_cape_is_seen_from_behind_its_brow() {
    struct : Terrain {
        double height(double, double y) const override { return y < 1500 ? 60 : 0; }
    } brow;
    for (const PlaceKind kind : {PlaceKind::Cape, PlaceKind::Beach}) {
        const std::vector<Place> list = {{"Punta", kind, 1, {0, 2000, 5}}};
        PlaceNames names(list, width);
        settle(names, look({0, 0, 150}, 0), brow);
        CHECK(bool(find(names, "Punta")) == (kind == PlaceKind::Cape));
    }
}

// Ten minutes of David's flight of 28 December 2026, from Cedeira to Santo Andre and back over the
// villages, when he missed the names of Punta Sarridal, San Antonio and Punta Candieira.
// names_route.txt: t, the camera (east, north, up, yaw, pitch, roll, field of view), the bird and
// its bank, four times a second; names_ground.u16: our relief every 50 m.
void test_the_flight_of_david() {
    struct : Terrain {
        std::vector<std::uint16_t> grid = std::vector<std::uint16_t>(216 * 192);
        double height(double x, double y) const override {
            const int c = int(std::lround((x + 14800) / 50)),
                      r = int(std::lround((-2800 - y) / 50));
            return c < 0 || c >= 216 || r < 0 || r >= 192 ? 0 : grid[r * 216 + c];
        }
    } relief;
    std::ifstream ground(ARELA_REPO "/core/tests/data/names_ground.u16", std::ios::binary);
    ground.read(reinterpret_cast<char *>(relief.grid.data()), 2 * relief.grid.size());
    CHECK(bool(ground));
    std::ifstream route(ARELA_REPO "/core/tests/data/names_route.txt");
    std::vector<std::array<double, 12>> keys;
    for (std::array<double, 12> k; route >> k[0];) {
        for (int i = 1; i < 12; ++i)
            route >> k[i];
        keys.push_back(k);
    }
    CHECK(keys.size() > 1500);

    struct Pass {
        double nearest = 1e9, seen = 0, row = 0, longest = 0;
        bool inside = false; // its place, well inside the picture
    };
    std::map<std::string, Pass> passes;
    PlaceNames names(places(), width);
    double full = 0, total = 0, clash = 0;
    int flashes = 0;
    for (std::size_t n = 0; n + 1 < keys.size(); ++n) {
        const auto &a = keys[n], &b = keys[n + 1];
        const int steps = std::max(1, int(std::lround((b[0] - a[0]) * 60)));
        for (int i = 0; i < steps; ++i) {
            const double u = double(i) / steps, dt = (b[0] - a[0]) / steps;
            const auto at = [&](int c) { return a[c] + (b[c] - a[c]) * u; };
            const auto turn = [&](int c) {
                return (a[c] + std::remainder(b[c] - a[c], 360) * u) * M_PI / 180;
            };
            const double yaw = turn(4), pitch = turn(5), roll = turn(6);
            const Vec3 forward{std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch),
                               std::sin(pitch)};
            const Vec3 level{std::cos(yaw), -std::sin(yaw), 0}, over = cross(level, forward);
            NameView view{{at(1), at(2), at(3)},
                          forward,
                          level * std::cos(roll) - over * std::sin(roll),
                          over * std::cos(roll) + level * std::sin(roll),
                          std::tan(at(7) * M_PI / 360),
                          16.0 / 9};
            const double scale = 0.5 * view.aspect / view.tan_half_width;
            const auto onScreen = [&](const Vec3 &p, double &x, double &y) {
                const Vec3 way = p - view.eye;
                const double depth = dot(way, forward);
                x = 0.5 * view.aspect + scale * dot(way, view.right) / depth;
                y = 0.5 - scale * dot(way, view.up) / depth;
                return depth > 1 ? scale / depth : 0;
            };
            // As FArelaNames::Draw.
            view.bird_radius = 1.1 * onScreen({at(8), at(9), at(10)}, view.bird_x, view.bird_y);
            view.bird_high = view.bird_radius * (0.45 + 0.55 * std::fabs(std::sin(at(11) - roll)));
            names.update(view, relief, true, dt);

            int read = 0;
            std::map<std::string, NameOnScreen> now;
            for (const NameOnScreen &m : names.shown()) {
                read += m.ink > 0.5;
                now[m.place->name] = m;
                for (const NameOnScreen &o : names.shown())
                    if (o.place != m.place && overlap(m, o) && std::min(m.ink, o.ink) > 0.3)
                        clash += dt / 2;
            }
            full += read == PlaceNames::kMost ? dt : 0;
            total += dt;
            for (const Place &p : places()) {
                Pass &s = passes[p.name];
                double x, y;
                const Vec3 way = p.pos - view.eye;
                const double far = std::hypot(way.x, way.y);
                s.nearest = std::min(s.nearest, far);
                const bool ahead = onScreen(p.pos, x, y) > 0;
                const bool reads = now.count(p.name) && now[p.name].ink > 0.5;
                flashes += !reads && s.row > 0 && s.row < 3 && s.inside;
                s.inside = ahead && x > 0.1 && x < view.aspect - 0.1 && y > 0.1 && y < 0.9;
                if (far < 1500 && onScreen(p.pos, x, y) > 0 && x > 0 && x < view.aspect && y > 0 &&
                    y < 1)
                    s.seen += dt;
                s.row = reads ? s.row + dt : 0;
                s.longest = std::max(s.longest, s.row);
            }
        }
    }
    int capes = 0, villages = 0, silent = 0;
    for (const Place &p : places()) {
        const Pass &s = passes[p.name];
        const bool cape = p.kind == PlaceKind::Cape;
        const bool village = p.kind == PlaceKind::Village || p.kind == PlaceKind::Town;
        if (s.nearest > 800 || s.seen < 8 || !(cape || village))
            continue;
        capes += cape;
        villages += village;
        if (s.longest < 3) {
            std::printf("%s: %.0f m away, %.0f s in the picture, its name %.1f s\n", p.name,
                        s.nearest, s.seen, s.longest);
            CHECK(p.rank == 4); // only the smallest, that others crowd out
            ++silent;
        }
    }
    std::printf("%d capes and %d villages passed by, %d without a name; %.2f s of overlap; %d "
                "flashes; full %.0f %%\n",
                capes, villages, silent, clash, flashes, 100 * full / total);
    CHECK(capes >= 14 && villages >= 5);
    CHECK(silent <= 4);
    for (const char *name : {"Punta Sarridal", "Punta Candieira", "San Antonio de Corveiro"})
        CHECK(passes[name].longest > 6);
    CHECK(flashes < 60); // names that go before 3 s with their place well in the picture
    CHECK(clash < 0.2);
    CHECK(full < 0.5 * total);
}

// The real list, turning round and flying along the coast.
void test_real_coast() {
    const Hills flat;
    CHECK(places().size() >= 60 && places().size() <= 200);
    std::set<std::string> once;
    for (const Place &p : places()) {
        CHECK(once.insert(p.name).second);
        CHECK(p.rank >= 1 && p.rank <= 4 && p.pos.z >= 0 && p.pos.z < 640);
    }
    for (const double turn : {0.0, 20.0, 90.0}) { // degrees a second
        PlaceNames names(places(), width);
        std::map<std::string, NameOnScreen> before;
        std::map<std::string, int> comings;
        std::map<std::string, double> left; // when it went out, far from the border
        for (int i = 0; i < 60 * 40; ++i) {
            const double t = i / 60.0;
            const NameView view = look({-12000 + 36 * t, -11300 + 20 * t, 150}, 60 + turn * t);
            names.update(view, flat, true, 1 / 60.0);
            std::map<std::string, NameOnScreen> now;
            int whole = 0;
            for (const NameOnScreen &a : names.shown()) {
                now[a.place->name] = a;
                whole += a.ink > 0.99;
                for (const NameOnScreen &b : names.shown())
                    CHECK(a.place == b.place || !overlap(a, b) || std::min(a.ink, b.ink) < 0.3);
                if (!before.count(a.place->name)) {
                    ++comings[a.place->name];
                    CHECK(!left.count(a.place->name) || t - left[a.place->name] > 1); // no blinks
                }
            }
            // Nothing jumps, except what slides out through the border.
            for (const auto &from : {before, now})
                for (const auto &[name, n] : from) {
                    const double was = before.count(name) ? before[name].ink : 0;
                    const double is = now.count(name) ? now[name].ink : 0;
                    const double half = 0.5 * width(name.c_str()) * n.size;
                    const bool inside = n.x - half > 0.15 && n.x + half < 16.0 / 9 - 0.15 &&
                                        n.y > 0.15 && n.y < 0.85;
                    if (inside && !now.count(name))
                        left[name] = t;
                    CHECK(!inside || std::fabs(is - was) < (is < was ? 0.17 : 0.05));
                }
            CHECK(whole <= PlaceNames::kMost);
            before = now;
        }
        CHECK(turn > 50 || !comings.empty()); // so fast nothing could be read
        const int turns = 1 + int(turn * 40 / 360);
        for (const auto &[name, n] : comings)
            if (turn < 50 && n > turns + 1) {
                std::printf("%s comes %d times at %.0f degrees a second\n", name.c_str(), n, turn);
                CHECK(false);
            }
    }
}

} // namespace

int main() {
    test_key();
    test_not_over_the_caption();
    test_reach_and_direction();
    test_hidden_by_a_hill_but_not_by_its_own();
    test_a_great_mountain_is_named_behind_its_rim();
    test_a_mountain_keeps_its_name_at_the_top_edge();
    test_a_notch_does_not_blink();
    test_beside_the_bird();
    test_a_cape_is_seen_from_behind_its_brow();
    test_the_flight_of_david();
    test_real_coast();
    return check_result();
}
