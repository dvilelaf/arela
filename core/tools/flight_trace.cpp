// Prints a flight as CSV: flight_trace glide|dive|loop|loop20|turn|sea
#include <cstdio>
#include <string>

#include "arela/flight.h"
using namespace arela;

struct Flat : Terrain {
    double height(double, double) const override { return -9999; }
};
struct Calm : Wind {
    Vec3 at(const Vec3 &, double) const override { return {0, 0, 0}; }
};
struct Still : Sea {
    double height(double, double, double) const override { return 0; }
};

int main(int argc, char **argv) {
    const std::string what = argc > 1 ? argv[1] : "glide";
    Flight bird;
    bird.reset({0, 0, what == "sea" ? 30.0 : 200.0}, {0,
                                                      what == "loop"     ? 26.0
                                                      : what == "loop20" ? 20.0
                                                                         : 15.0,
                                                      0});
    std::puts("t,x,y,z,vx,vy,vz,airspeed,bank_deg,load,lift,fold,mode");
    for (int i = 0; i < 1440; ++i) {
        const double t = i * Flight::dt;
        FlightInput in;
        if (what == "dive")
            in.fold = t < 2.5;
        if (what == "sea") {
            in.fold = t < 3;
            in.flap = t > 3;
        }
        if (what == "turn")
            in.roll = t < 6;
        if (what.rfind("loop", 0) == 0 && t < 5) {
            in.acro = true;
            in.pitch = 1;
        }
        bird.step(in, Flat{}, Calm{}, Still{}, t);
        const BirdState &s = bird.state();
        if (i % 24 == 0)
            std::printf("%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%.2f,%.2f,%.2f,%d\n", t,
                        s.pos.x, s.pos.y, s.pos.z, s.vel.x, s.vel.y, s.vel.z, s.airspeed,
                        s.bank * 57.29578, s.loadFactor, s.lift, s.fold, int(s.mode));
    }
}
