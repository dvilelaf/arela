#pragma once
// The music of the game. MusicDirector decides when there is music and which layers sound;
// MusicPlayer plays the files at those gains. The rules are in docs/music.md.
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace arela {

struct MusicInput {
    double airspeed = 0;          // m/s
    double fold = 0;              // 0 = wings spread, 1 = tucked
    double height_over_sea = 100; // m
    double rock_distance = 1e4;   // m to the nearest rock
    bool underwater = false;
    bool floating = false; // on the water
    bool perched = false;  // resting on a rock, a roof or a lighthouse
    bool on = true;        // false: the player wants no music
    bool reveal = false;   // a great view opens: at most one per zone, chosen by the game
};

struct MusicMix {
    double calm = 0, height = 0, speed = 0, cliff = 0; // loops, 0..1
    double theme = 0;                                  // played once from its beginning, 0..1
    double position =
        0;              // s since the current music began; the loops wrap every MusicDirector::loop
    bool start = false; // true for one step: (re)start every file at position 0
};

class MusicDirector {
  public:
    static constexpr double bar = 3.2;           // s: 3/4 at 56.25 beats a minute
    static constexpr double phrase = 4 * bar;    // the layers only change between phrases
    static constexpr double loop = 16 * bar;     // length of every loop, and of the theme
    static constexpr double cutTime = 0.1;       // s: folded wings silence everything
    static constexpr double themeEvery = 180;    // s between two themes earned by diving
    static constexpr double themeTail = 2 * bar; // the last note rings after the theme

    static constexpr double firstWait = 4; // s of wind and sea after the first take-off
    static constexpr double takeOff = 3;   // s in the air after floating: some fall back

    explicit MusicDirector(uint32_t seed) : rng(seed * 2654435761u | 1u) { left = between(8, 16); }
    const MusicMix &step(double dt, const MusicInput &in);

  private:
    enum class Stage { Silence, Layers, Theme };
    void begin(Stage next);
    void rest(double seconds);
    void choose();
    double between(double lo, double hi);

    uint32_t rng;
    MusicMix out, target;
    Stage stage = Stage::Silence;
    double left = 0;                          // s of silence left
    double sinceTheme = themeEvery;           // s
    double speed = 0, height = 0, rock = 1e4; // averages over the last seconds
    int phrases = 0, played = 0;
    bool dived = false, wasOn = true;
    bool waiting = true; // nothing has sounded yet: a game that begins at rest
    double afloat = 0;   // s until a bird that floated is really flying
};

// The five files, 16-bit stereo at 48 kHz, interleaved. In the order of MusicMix.
struct MusicFiles {
    static constexpr int count = 5; // the last one, the theme, does not loop
    static constexpr const char *names[count] = {"calm", "height", "speed", "cliff", "theme"};
    std::array<std::vector<int16_t>, count> sound;
};

// Adds the music to the wind and the sea, at 48 kHz, and takes from them, while it sounds, some of
// the band of the strings. Their sum never clips. set() and load() belong to one thread (game),
// render() to another (audio): neither blocks the other, and render() does not allocate.
class MusicPlayer {
  public:
    void load(const MusicFiles *files); // once; they must outlive the player
    void set(const MusicMix &mix);      // every step of the director: `start` lasts one
    void render(float *interleaved_stereo, int frames);

  private:
    static constexpr int block = 32;    // frames between looks at what the game wants
    static constexpr int smooth = 1024; // frames to reach a new gain, about one picture

    std::atomic<const MusicFiles *> files{nullptr};
    std::atomic<float> wanted[MusicFiles::count] = {};
    std::atomic<uint32_t> starts{0};

    // Of the audio thread.
    float gain[MusicFiles::count] = {}, slope[MusicFiles::count] = {};
    float target[MusicFiles::count] = {};
    int left[MusicFiles::count] = {}; // frames until the target
    uint32_t started = 0;
    size_t at = 0;          // frames since the music began
    double wind = 0;        // mean power of what it is added to
    float level = 0;        // of the music, for that
    double dip = 0;         // what the music takes from the wind around 800 Hz, 0..1
    double room[2][2] = {}; // state of that filter, by ear
};

} // namespace arela
