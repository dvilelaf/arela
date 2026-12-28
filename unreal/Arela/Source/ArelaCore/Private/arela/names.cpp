#include "arela/names.h"
#include <algorithm>
#include <cmath>

namespace arela {
namespace {

// By rank, 1 to 4.
constexpr double kReach[] = {16000, 7000, 3000, 2500};      // m
constexpr double kSize[] = {0.027, 0.0245, 0.0225, 0.0215}; // heights of the picture
constexpr double kNear[] = {60, 60, 60, 40};                // m: closer, the name is not needed
constexpr double kTrees = 10;      // m over dry land, which the relief does not have
constexpr double kFade = 0.6;      // s
constexpr double kSightTime = 0.5; // s for a hill to hide a name, so that a notch does not blink
constexpr double kEdge = 0.05;     // heights of the picture where a name goes out at the border
constexpr double kMargin = 0.03;   // from the sides: a long name slides in and stays
constexpr double kLift = 0.3;      // heights of the picture that a name may stand aside, at most
constexpr double kLiftTime = 0.25; // s
constexpr double kStay = 5;        // s that a name keeps its place against better ones
constexpr double kReady = 0.5;     // s that a name deserves its place before it comes
constexpr double kSoon = 3.5;      // s: a name whose place leaves the picture before does not come
constexpr double kSettle = 1.5;    // s that a lower height is free before a name goes down
constexpr double kLeave = 1.2;     // s
constexpr double kPassing = 1500;  // m: nearer, a name goes before the great ones far away
constexpr double kTop = 0.03;      // heights of the picture over the name of a mountain, at least
constexpr double kGone = 0.05;     // over the picture, where a peak takes its name with it
constexpr double kRest = 2;    // s out for a name that loses its place, so that it does not blink
constexpr double kKeep = 0.25; // how much better a newcomer must be to take a place
constexpr int kLooks = 6;      // lines of sight worked out in one frame

double smooth(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// m around a place that do not hide it: its own hill, or the houses of the town.
double ownGround(const Place &place) {
    switch (place.kind) {
    case PlaceKind::Hill:
        // Herbeira is a plateau: its rim is far from the top.
        return place.rank == 1 ? 1400 : 700;
    case PlaceKind::Town:
        return 700;
    case PlaceKind::Cape:
    case PlaceKind::Village:
        return 400;
    case PlaceKind::Water:
        return 500;
    default:
        return 250;
    }
}

// A cape is its whole headland, and its place is at the foot; a village has roofs.
double tall(const Place &place) {
    return place.kind == PlaceKind::Cape ? 40 : place.kind == PlaceKind::Village ? 15 : 0;
}

bool inSight(const Vec3 &eye, const Place &place, const Terrain &relief) {
    const Vec3 way = place.pos + Vec3{0, 0, tall(place)} - eye;
    const double flat = std::hypot(way.x, way.y);
    const double end = flat - std::max(ownGround(place), 0.04 * flat);
    for (double d = 20; d < end; d += std::max(20.0, d * 0.02)) {
        const Vec3 p = eye + way * (d / flat);
        const double ground = relief.height(p.x, p.y);
        if (ground > 3 && ground + kTrees > p.z)
            return false;
    }
    return true;
}

} // namespace

PlaceNames::PlaceNames(const std::vector<Place> &list,
                       const std::function<double(const char *)> &width)
    : list_(list), state_(list.size()) {
    for (std::size_t i = 0; i < list.size(); ++i)
        state_[i].width = width(list[i].name);
}

void PlaceNames::update(const NameView &view, const Terrain &relief, bool on, double seconds) {
    shown_.clear();
    order_.clear();
    if (!on &&
        std::none_of(state_.begin(), state_.end(), [](const State &s) { return s.ink > 0; })) {
        for (State &s : state_)
            s.sight = -1;
        return;
    }

    const std::size_t count = list_.size();
    const double scale = 0.5 * view.aspect / view.tan_half_width;
    for (std::size_t i = 0; i < count; ++i) {
        const Place &place = list_[i];
        State &s = state_[i];
        const Vec3 way = place.pos - view.eye;
        const double far = length(way), depth = dot(way, view.forward);
        const double reach = kReach[place.rank - 1], size = kSize[place.rank - 1];
        // Capes and villages go first, but for the smallest hamlets.
        const bool wanted =
            place.kind == PlaceKind::Cape || (place.kind == PlaceKind::Village && place.rank < 4);
        s.edge = 0;
        s.score = far / reach + 0.1 * place.rank - 1.2 * std::max(0.0, 1 - far / kPassing) -
                  (wanted ? 0.15 : 0) - (s.chosen ? kKeep : 0) -
                  (s.chosen && s.age < kStay ? 1 : 0);
        const bool ahead = s.ahead;
        const double from_x = s.place_x, from_y = s.place_y;
        s.ahead = depth >= 1;
        if (!s.ahead)
            continue; // behind: nowhere on the screen
        s.place_x = 0.5 * view.aspect + scale * dot(way, view.right) / depth;
        s.place_y = 0.5 - scale * dot(way, view.up) / depth;
        if (ahead && seconds > 0) {
            const double part = 1 - std::exp(-seconds / 0.3);
            s.run_x += ((s.place_x - from_x) / seconds - s.run_x) * part;
            s.run_y += ((s.place_y - from_y) / seconds - s.run_y) * part;
        } else {
            s.run_x = s.run_y = 0;
        }
        // The line stands over the place, except on the water.
        const double over = place.kind == PlaceKind::Water ? 0 : 1.4 * size;
        s.y = s.place_y - over;
        const double half = std::min(0.5 * s.width * size + kMargin, 0.5 * view.aspect);
        s.x = std::clamp(s.place_x, half, view.aspect - half);
        double border = std::min({s.place_x, view.aspect - s.place_x, 1 - s.y - 0.5 * size});
        if (place.kind == PlaceKind::Hill) {
            // A mountain fills the picture: its name slides down and stays while the peak is seen.
            s.y = std::max(s.y, kTop + 0.5 * size);
            s.edge = smooth(border / kEdge) * smooth(1 + s.place_y / kGone);
        } else {
            border = std::min(border, s.y - 0.5 * size);
            s.edge = smooth(border / kEdge);
        }
        const double room = s.chosen ? 1.08 : 1;
        if (on && s.edge > 0 && far < reach * room && far > kNear[place.rank - 1] / room)
            order_.push_back(i);
    }

    // Lines of sight: every name that has none yet, and a few of the others in turn.
    for (std::size_t i : order_) {
        State &s = state_[i];
        if (s.sight < 0) {
            s.clear = inSight(view.eye, list_[i], relief);
            s.sight = s.clear;
        }
    }
    int looks = 0;
    for (std::size_t n = 0; n < count && looks < kLooks; ++n) {
        next_ = (next_ + 1) % count;
        if (std::find(order_.begin(), order_.end(), next_) != order_.end()) {
            state_[next_].clear = inSight(view.eye, list_[next_], relief);
            ++looks;
        }
    }
    for (std::size_t i : order_) {
        State &s = state_[i];
        s.sight = std::clamp(s.sight + (s.clear ? 1 : -1) * seconds / kSightTime, 0.0, 1.0);
    }

    // The best first; each takes its place on the screen if nothing better has it.
    std::sort(order_.begin(), order_.end(),
              [this](std::size_t a, std::size_t b) { return state_[a].score < state_[b].score; });
    const auto letter = [this](std::size_t i) { return kSize[list_[i].rank - 1]; };
    // Whether two lines touch, with some air around the first, in sizes of its letter.
    const auto beside = [&](std::size_t a, std::size_t b, double air) {
        const State &s = state_[a], &o = state_[b];
        return std::fabs(s.x - o.x) < (0.5 * s.width + air) * letter(a) + 0.5 * o.width * letter(b);
    };
    const auto touch = [&](std::size_t a, std::size_t b, double air) {
        const State &s = state_[a], &o = state_[b];
        return beside(a, b, air) && std::fabs(s.y - s.lift - o.y + o.lift) <
                                        (0.5 + 0.5 * air) * letter(a) + 0.5 * letter(b);
    };
    std::vector<std::size_t> taken, deserve;
    int far = 0;
    for (std::size_t i : order_) {
        State &s = state_[i];
        const double size = letter(i), half = 0.5 * s.width * size;
        if (int(taken.size()) == kMost || s.rest > 0 || s.sight < (s.chosen ? 0.01 : 0.99))
            continue;
        // It stands over its place, or higher up: over the bird, the caption and better names.
        const double air = s.chosen ? 1 : 1.8;
        double y = 0;
        bool stacked = false; // over another name
        const auto over = [&](double x, double wide, double middle, double high) {
            if (std::fabs(s.x - x) >= half + wide || y + 0.5 * size <= middle - high ||
                y - 0.5 * size >= middle + high)
                return false;
            y = middle - high - 0.5 * size - 1e-9;
            return true;
        };
        const auto clear = [&](double start) { // how far over its place it is free, from there up
            y = s.y - start;
            for (bool moved = true; moved && y > s.y - kLift;) {
                moved = view.bird_radius > 0 &&
                        over(view.bird_x, view.bird_radius * (s.chosen ? 1 : 1.1), view.bird_y,
                             view.bird_high);
                moved |= view.caption_half > 0 && over(0.5 * view.aspect, view.caption_half,
                                                       view.caption_y, view.caption_high);
                for (std::size_t j : taken) {
                    const State &o = state_[j];
                    const bool in = over(o.x, 0.5 * o.width * letter(j) + air * size, o.y - o.to,
                                         0.5 * letter(j) + 0.5 * size);
                    stacked |= in;
                    moved |= in;
                }
            }
            return s.y - y;
        };
        double to = clear(0);
        // It does not go down at once, or the wings would play with it.
        s.free = s.chosen && to < s.to - 1e-6 ? s.free + seconds : 0;
        if (s.free > 0 && s.free < kSettle)
            to = clear(s.to) > s.to + 1e-6 ? to : s.to;
        y = s.y - to;
        if (to > kLift || (to > 0 && y - 0.5 * size < kTop))
            continue;
        // While it is on its way it may not cross another either.
        s.to = to;
        if (s.ink == 0)
            s.lift = to;
        if (s.chosen && std::any_of(taken.begin(), taken.end(),
                                    [&](std::size_t j) { return touch(i, j, 0.8); }))
            continue;
        const bool away = length(list_[i].pos - view.eye) > 2 * kPassing;
        if (away && far == kMostFar)
            continue;
        if (!s.chosen) {
            const double x = s.place_x + kSoon * s.run_x, down = s.place_y + kSoon * s.run_y;
            if (x < 0 || x > view.aspect || down < 0 || down > 1)
                continue;
            if (stacked && list_[i].rank > 1) // piled up, names cross when the bird turns
                continue;
            deserve.push_back(i);
            if (s.ready < kReady)
                continue;
        }
        far += away;
        taken.push_back(i);
    }

    for (std::size_t i = 0; i < count; ++i) {
        State &s = state_[i];
        const bool stays = std::find(taken.begin(), taken.end(), i) != taken.end();
        s.rest = !on ? 0 : s.chosen && !stays && s.edge > 0 ? kRest : s.rest - seconds;
        s.age = s.chosen && stays ? s.age + seconds : 0;
        s.ready = std::find(deserve.begin(), deserve.end(), i) != deserve.end() && !stays
                      ? s.ready + seconds
                      : 0;
        s.chosen = stays;
        if (!stays)
            continue;
        // It moves to its height, but not into another name.
        const auto crowded = [&] {
            for (std::size_t j = 0; j < count; ++j)
                if (j != i && state_[j].ink > 0 && state_[j].edge > 0 && touch(i, j, 0.4))
                    return true;
            return false;
        };
        const double before = s.lift;
        const bool was = s.ink > 0 && crowded();
        s.lift += (s.to - s.lift) * (1 - std::exp(-seconds / kLiftTime));
        if (s.ink > 0 && !was && crowded())
            s.lift = before;
    }
    for (std::size_t i = 0; i < count; ++i) {
        State &s = state_[i];
        if (std::find(order_.begin(), order_.end(), i) == order_.end())
            s.sight = -1;
        // A newcomer waits until the name that was there has gone, and that one hurries.
        bool wait = false, hurry = false;
        for (std::size_t j = 0; !s.chosen && s.ink > 0 && j < count; ++j)
            hurry |= j != i && state_[j].edge > 0 && touch(i, j, 0.8) &&
                     (state_[j].chosen || state_[j].ink > s.ink);
        for (std::size_t j = 0; s.chosen && s.ink == 0 && j < count; ++j)
            wait |= j != i && state_[j].ink > 0 && state_[j].edge > 0 && touch(i, j, 0.4);
        if (!wait)
            s.ink = std::clamp(s.ink + (s.chosen ? 1 / kFade
                                        : hurry  ? -4 / kFade
                                                 : -1 / kLeave) *
                                           seconds,
                               0.0, 1.0);
        const double ink = smooth(s.ink) * s.edge;
        if (ink <= 0)
            continue;
        const double size = letter(i), y = s.y - s.lift;
        // The line, if it is long enough to be needed and crosses nothing.
        const double from = y + 0.8 * size;
        double foot = s.place_y - 0.3 * size;
        if (view.bird_radius > 0 && std::fabs(s.place_x - view.bird_x) < view.bird_radius &&
            foot > view.bird_y - view.bird_high)
            foot = std::min(foot, view.bird_y - view.bird_high);
        bool line = s.lift > 1.2 * size && foot - from > 0.5 * size;
        for (std::size_t j = 0; line && j < count; ++j) {
            const State &o = state_[j];
            line = j == i || o.ink == 0 || o.edge == 0 ||
                   std::fabs(o.x - s.place_x) > (0.5 * o.width + 0.3) * letter(j) ||
                   o.y - o.lift < from || o.y - o.lift - 0.6 * letter(j) > foot;
        }
        shown_.push_back(
            {&list_[i], s.x, y, size, ink, s.width, line ? s.place_x : 0, line ? foot : 0});
    }
}

} // namespace arela
