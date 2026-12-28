#include "ArelaWarmUp.h"

#include "ArelaFish.h"
#include "ArelaGannet.h"
#include "ArelaSplash.h"
#include "ArelaWorld.h"
#include "Camera/CameraActor.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "PipelineStateCache.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaWarmUp, Log, All);

namespace {

constexpr double kAfterSplash = 2.1; // s of the game that AArelaSplash takes for itself
constexpr int32 kEach = 6;           // pictures: clouds and light are made over several
constexpr double kPatience = 8;      // s, for what is being prepared in the background

struct FLook {
    arela::Weather (*Weather)();
    double Hour;
    enum { Light, Limo, School } Where;
};
const FLook kLooks[] = {
    {arela::weather::clearing, 21.3, FLook::Light}, // sun and moon together
    {arela::weather::clearing, 23.5, FLook::Light}, {arela::weather::storm, 23.5, FLook::Limo},
    {arela::weather::storm, 17, FLook::Limo},       {arela::weather::fog, 17, FLook::Limo},
    {arela::weather::nordes, 17, FLook::Limo},      {arela::weather::calm, 17, FLook::School},
    {arela::weather::fog, 23.5, FLook::Light},
};

} // namespace

AArelaWarmUp::AArelaWarmUp() { PrimaryActorTick.bCanEverTick = true; }

bool AArelaWarmUp::IsAtWork(const UWorld &World) {
    return bool(TActorIterator<AArelaWarmUp>(&World));
}

void AArelaWarmUp::Show(int32 Look) {
    const FLook &L = kLooks[Look];
    arela::Vec3 At{-12000, -11470, 45};
    FRotator View = Frame::Compass(20, -5);
    if (L.Where == FLook::Limo) {
        At = {968, 541, 0};
        At.z = (*TActorIterator<AArelaWorld>(GetWorld()))->GetTerrain().height(At.x, At.y) + 4;
        View = Frame::Compass(200, -12);
    } else if (L.Where == FLook::School) {
        At = (*TActorIterator<AArelaFish>(GetWorld()))->GetSchool();
        At.y -= 60;
        At.z = 45;
        View = Frame::Compass(0, -35);
    }
    Sky->Show(L.Weather(), L.Hour);
    Eye->SetActorLocationAndRotation(Frame::ToUnreal(At), View);
    (*TActorIterator<AArelaSplash>(GetWorld()))
        ->Rehearse(Frame::ToCore(Frame::ToUnreal(At) + View.Vector() * 500));
}

void AArelaWarmUp::Tick(float Seconds) {
    Super::Tick(Seconds);
    auto *Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !Player->GetPawn() || GetWorld()->GetTimeSeconds() < kAfterSplash)
        return;
    const double Now = FPlatformTime::Seconds();
    if (Pictures == 0) {
        Started = Now;
        Sky = *TActorIterator<AArelaSky>(GetWorld());
        Weather = Sky->GetWeather();
        Hour = Sky->GetHour();
        Eye = GetWorld()->SpawnActor<ACameraActor>();
        Player->SetViewTarget(Eye);
        // The bodies that Nor can change to, side by side before the camera.
        for (int32 K = 0; K < arela::Kinds; ++K) {
            auto *Body = NewObject<UArelaGannet>(Eye);
            Body->SetupAttachment(Eye->GetRootComponent());
            Body->SetRelativeLocation(FVector(800, 250 * (K - 1), 0));
            Body->RegisterComponent();
            Body->Load(arela::species(arela::Kind(K)));
        }
    }
    if (Pictures < UE_ARRAY_COUNT(kLooks) * kEach) {
        if (Pictures % kEach == 0)
            Show(Pictures / kEach);
        ++Pictures;
        return;
    }
    if (Ended == 0) {
        Ended = Now;
        Sky->Show(Weather, Hour);
        Player->SetViewTarget(Player->GetPawn());
    }
    const uint32 Left = PipelineStateCache::NumActivePrecacheRequests();
    if (Left > 0 && Now - Ended < kPatience)
        return;
    UE_LOG(LogArelaWarmUp, Display, TEXT("warm: %.1f s of pictures, %.1f s of waiting, %u left"),
           Ended - Started, Now - Ended, Left);
    Eye->Destroy();
    Destroy();
}
