#pragma once

#include "arela/flight.h"
#include "arela/orbit.h"
#include "arela/solids.h"
#include "arela/terrain.h"

namespace arela {

// The light of Robaleira (tools/rock/landmarks.py), where the game begins.
constexpr Post RobaleiraLantern{-11999.8, -11482.6, 1.0};
constexpr Vec3 RobaleiraPerch{-12000.605, -11481.206, 25.53}; // perch.json

// The Garita da Herbeira (tools/rock/garita.py), the hut on the highest cliff: the middle of its
// plan and its floor. The bird stands on its ridge.
constexpr Vec3 Garita{-2091.2, -3294.1, 612.58};
constexpr Vec3 GaritaPerch{-2091.2, -3294.1, 616.6};

// The beacon of Pedras de Media Mar (tools/rock/baliza.py): the slab on its top. The bird stands
// beside the lantern.
constexpr Vec3 MediaMar{-12823.8, -10913.0, 12.9};
constexpr Vec3 MediaMarPerch{-12823.8, -10914.75, 12.9};

// The ground as the bird finds it: the land with what people have built on it. The place where the
// game begins is a place to land. Leaving it for the first time nothing is built, so that nothing
// touches that take-off.
class Built final : public Terrain {
  public:
    // solids: may be nullptr, when there are none.
    Built(const Terrain &land, const Solids *solids, const BirdState &bird)
        : under(land),
          made(bird.keepsFacing && (bird.mode == BirdMode::Perched || bird.launchLeft > 0)
                   ? nullptr
                   : solids),
          near(length(bird.pos - GaritaPerch) < 200     ? GaritaPerch
               : length(bird.pos - MediaMarPerch) < 200 ? MediaMarPerch
                                                        : RobaleiraPerch),
          up(bird.pos.z) {}
    double height(double x, double y) const override;
    double land(double x, double y) const override;
    const Solids *solids() const override { return made; }
    const Vec3 *perch() const override { return made ? &near : nullptr; }

  private:
    const Terrain &under;
    const Solids *const made;
    const Vec3 near; // the perch of the three that the bird may reach
    const double up; // of the bird
};

} // namespace arela
