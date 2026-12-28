#include "ArelaArrival.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "arela/lighthouse.h"

namespace {

// Found by numbers over the relief, not flown yet: the way ahead is clear for 380 m, 70 m or more
// over everything within 60 m, and nothing hides the place. Each goes to the list once it is seen
// in the game; -ArelaMoreArrivals brings them all, to try them.
const FArrival kMore[] = {
    {TEXT("Praia da Madalena"), {-11445, -11066, 90}, 90, {-10595, -11066, 2}},
    {TEXT("San Antonio de Corveiro"), {-12835, -10010, 220}, 90, {-11985, -10010, 130}},
    {TEXT("Punta Chirlateira"), {-14518, -9747, 85}, 90, {-13868, -9747, 15}},
    {TEXT("Garita de Eixil"), {-12267, -8460, 405}, 100, {-11430, -8608, 315}},
    {TEXT("Monte Tarroiba"), {-9908, -4692, 470}, 120, {-9172, -5117, 380}},
    {TEXT("A Gabeira"), {-5447, -3686, 110}, 90, {-4597, -3686, 20}},
    {TEXT("O Cadro"), {-3367, -1328, 125}, 90, {-2517, -1328, 36}},
    {TEXT("Punta do Limo"), {211, 1722, 110}, 90, {1061, 1722, 20}},
    {TEXT("Illa Malveira"), {4220, 2095, 110}, 130, {4871, 1549, 20}},
    {TEXT("Cariño"), {3281, -1491, 95}, 80, {4118, -1343, 8}},
};

} // namespace

// Out over the water and looking at the land, with the sun of the afternoon behind or to one side.
const TArray<FArrival> &Arrivals() {
    static const TArray<FArrival> All = [] {
        TArray<FArrival> Now = {
            {TEXT("Faro de Robaleira"), arela::RobaleiraPerch, 20, {-11999.8, -11482.6, 26}},
            {TEXT("Praia de Vilarrube"), {-11953, -11341, 135}, 204, {-12380, -12300, 5}},
            {TEXT("Cedeira"), {-12134, -11182, 150}, 57, {-10960, -10420, 20}},
            {TEXT("Punta Candieira"), {-10825, -4463, 150}, 120, {-10236, -4803, 84}},
            {TEXT("Santo André de Teixido"), {-5619, -4257, 265}, 145, {-5114, -4978, 150}},
            {TEXT("Praia de Teixidelo"), {-3919, -3085, 130}, 120, {-3330, -3425, 4}},
            {TEXT("Garita da Herbeira"), {-2488, -2821, 680}, 140, {-2089, -3296, 613}},
            {TEXT("O Limo"), {50, 1396, 280}, 150, {750, 184, 250}},
            {TEXT("Cabo Ortegal"), {3535, 2809, 180}, 150, {3960, 2073, 110}},
            {TEXT("Os Aguillóns"), {3770, 3487, 75}, 150, {4080, 2950, 30}},
        };
        if (FParse::Param(FCommandLine::Get(), TEXT("ArelaMoreArrivals")))
            Now.Append(kMore, UE_ARRAY_COUNT(kMore));
        return Now;
    }();
    return All;
}
