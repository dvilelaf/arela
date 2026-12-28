#include "ArelaGannet.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGannetTest, "Arela.Gannet",
                                 EAutomationTestFlags_ApplicationContextMask |
                                     EAutomationTestFlags::ProductFilter)

namespace {

// Component space, from the pose just made.
TArray<FTransform> Bones(const UArelaGannet &Bird) {
    const FReferenceSkeleton &Ref = Bird.GetSkinnedAsset()->GetRefSkeleton();
    TArray<FTransform> Space;
    for (int32 B = 0; B < Ref.GetNum(); ++B) {
        const int32 Parent = Ref.GetParentIndex(B);
        const FTransform &Local = Bird.BoneSpaceTransforms[B];
        Space.Add(Parent < 0 ? Local : Local * Space[Parent]);
    }
    return Space;
}

} // namespace

bool FGannetTest::RunTest(const FString &) {
    UWorld *World = GEngine->GetWorldContexts()[0].World();
    auto *Owner = World->SpawnActor<AActor>();
    auto *Bird = NewObject<UArelaGannet>(Owner);
    Bird->RegisterComponent();
    Bird->Load(arela::species(arela::Kind::Nor));
    if (!TestNotNull("the gannet is there", Bird->GetSkinnedAsset()))
        return false;
    const FReferenceSkeleton &Ref = Bird->GetSkinnedAsset()->GetRefSkeleton();
    const int32 Tip = Ref.FindBoneIndex("t9_r"), Shoulder = Ref.FindBoneIndex("shoulder_r");
    const auto Height = [&] {
        const TArray<FTransform> Now = Bones(*Bird);
        return Now[Tip].GetLocation().Z - Now[Shoulder].GetLocation().Z;
    };
    const auto Span = [&] { return Bones(*Bird)[Tip].GetLocation().Y; };

    FGannetMotion M;
    M.Seconds = 1.0 / 60;
    M.State.airspeed = 13;
    const auto Fly = [&](double Seconds) {
        for (double T = 0; T < Seconds; T += M.Seconds)
            Bird->Move(M);
    };

    Fly(2);
    const double Level = Height(), Open = Span();
    M.State.loadFactor = 4;
    Fly(1);
    TestTrue("load bends the wings up", Height() > Level + 2);
    M.State.loadFactor = 1;
    M.State.stroke = 1;
    M.FlapPhase = 0;
    Fly(1);
    TestTrue("the beat begins above", Height() > Level + 10);
    M.FlapPhase = UE_DOUBLE_PI;
    Fly(1);
    TestTrue("and is down in the middle", Height() < Level - 10);
    M.State.stroke = 0;
    M.State.fold = 1;
    M.State.airspeed = 40;
    Fly(2);
    TestTrue("the dive closes the wings", Span() < 0.6 * Open);
    const int32 Closed = Ref.FindBoneIndex("closed_r"), Web = Ref.FindBoneIndex("web_r");
    const auto Shown = [&](int32 Bone) { return Bones(*Bird)[Bone].GetScale3D().X; };
    TestTrue("and they are the same wings", Shown(Closed) < 0.01 && Shown(Shoulder) > 0.99);
    M.State.fold = 0;
    M.State.airspeed = 0;
    M.State.mode = arela::BirdMode::Perched;
    Fly(2);
    TestTrue("perched, it shows the closed wing alone",
             Shown(Closed) > 0.99 && Shown(Shoulder) < 0.01);
    TestEqual("and its feet are on the ground", Bones(*Bird)[Web].GetLocation().Z,
              -100 * arela::Flight::footHeight, 2.0);
    M.State.mode = arela::BirdMode::Flying;
    M.State.airspeed = 40;
    M.State.fold = 1;
    Fly(2);

    // From one state into another at the rate of the flight model: no bone jumps.
    TArray<FTransform> Before = Bones(*Bird);
    double Stroke = 0;
    const auto Go = [&](const TCHAR *Change, double Seconds) {
        double Worst = 0;
        for (double T = 0; T < Seconds; T += M.Seconds) {
            M.State.fold +=
                (M.State.airspeed > 25 ? 1 - M.State.fold : -M.State.fold) * M.Seconds / 0.12;
            M.State.stroke += (Stroke - M.State.stroke) * M.Seconds / 0.1;
            M.FlapPhase = FMath::Fmod(M.FlapPhase + 20 * M.Seconds, UE_DOUBLE_TWO_PI);
            Bird->Move(M);
            const TArray<FTransform> Now = Bones(*Bird);
            for (int32 B = 0; B < Now.Num(); ++B)
                Worst =
                    FMath::Max(Worst, FMath::RadiansToDegrees(Now[B].GetRotation().AngularDistance(
                                          Before[B].GetRotation())));
            Before = Now;
        }
        AddInfo(FString::Printf(TEXT("%s: fastest bone, %.1f degrees in a frame"), Change, Worst));
        TestTrue(FString(Change) + TEXT(" without pops"), Worst < 30); // a full beat reaches 25
    };
    M.State.airspeed = 14;
    Go(TEXT("wings open"), 1);
    Stroke = 1;
    Go(TEXT("flapping"), 1);
    M.bBrake = true;
    Stroke = 0;
    M.Roll = 1;
    M.State.bank = 1.1;
    Go(TEXT("brake and turn"), 1);
    M.State.mode = arela::BirdMode::Floating;
    Go(TEXT("on the water"), 2);
    M.State.mode = arela::BirdMode::Underwater;
    Go(TEXT("under water"), 1);
    M.State.mode = arela::BirdMode::Flying;
    Go(TEXT("out of the water"), 1);
    M.State.mode = arela::BirdMode::Perched;
    Go(TEXT("onto the rock"), 2);
    M.State.mode = arela::BirdMode::Flying;
    Go(TEXT("off the rock"), 1);

    // The others, with their model or with that of the gannet, have their size and stand on their
    // feet.
    for (const arela::Kind Kind : {arela::Kind::Rai, arela::Kind::Bris}) {
        const arela::Species &Own = arela::species(Kind);
        const FString Name = ANSI_TO_TCHAR(Own.name);
        M = {};
        M.Seconds = 1.0 / 60;
        M.State.airspeed = 13;
        Bird->Load(Own);
        const FReferenceSkeleton &Its = Bird->GetSkinnedAsset()->GetRefSkeleton();
        const double Scale = Bird->GetRelativeScale3D().X;
        const auto At = [&](const TCHAR *Bone) {
            return Scale * Bones(*Bird)[Its.FindBoneIndex(Bone)].GetLocation();
        };
        Fly(2);
        // The last bone ends short of the tip of its feather.
        const double Wide = 2 * At(TEXT("t9_r")).Y / (100 * Own.span);
        AddInfo(FString::Printf(TEXT("%s: scale %.2f, last bones %.2f of its span apart"), *Name,
                                Scale, Wide));
        TestTrue(Name + TEXT(" is of its size"), Wide > 0.6 && Wide < 1.02);
        M.State.airspeed = 0;
        M.State.mode = arela::BirdMode::Perched;
        Fly(2);
        TestEqual(Name + TEXT(" has its feet on the ground"), At(TEXT("web_r")).Z,
                  -100 * arela::Flight::footHeight, 2.0);
    }

    // Whatever it was doing, and there and back, each one wears its own feathers.
    for (const auto Mode :
         {arela::BirdMode::Flying, arela::BirdMode::Perched, arela::BirdMode::Floating})
        for (const arela::Kind Kind : {arela::Kind::Rai, arela::Kind::Bris, arela::Kind::Rai,
                                       arela::Kind::Nor, arela::Kind::Bris, arela::Kind::Nor}) {
            M.State.mode = Mode;
            Fly(0.1);
            Bird->Load(arela::species(Kind));
            const auto *Worn = Cast<UMaterialInstanceDynamic>(Bird->GetMaterial(0));
            const auto *Mesh = Cast<USkeletalMesh>(Bird->GetSkinnedAsset());
            TestTrue(FString(ANSI_TO_TCHAR(arela::species(Kind).name)) + TEXT(" in its colours"),
                     Worn && Worn->Parent == Mesh->GetMaterials()[0].MaterialInterface);
        }
    Owner->Destroy();
    return true;
}

#endif
