#include "ArelaGannet.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "ArelaWorld.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaGannet, Log, All);

namespace {

const TCHAR *const kActions[] = {TEXT("float"), TEXT("swim")};
// The mesh looks along X with its right wing towards Y. Positive angles about X lift the right
// side, about Y lower the bill, about Z turn right.
const FVector kY(0, 1, 0), kZ(0, 0, 1);

struct FCalm final : arela::Wind {
    arela::Vec3 at(const arela::Vec3 &, double) const override { return {0, 0, 0}; }
};

// The bird of the core has its left wing towards Y.
FQuat Mirrored(const arela::Quat &Q) { return FQuat(-Q.x, Q.y, -Q.z, Q.w); }
FVector Mirrored(const arela::Vec3 &V) { return FVector(V.x, -V.y, V.z); }

arela::FlightInput HandsOf(const FGannetMotion &M) {
    arela::FlightInput Hands;
    Hands.roll = M.Roll;
    Hands.pitch = M.Pitch;
    Hands.brake = M.bBrake;
    return Hands;
}

// Generated asset of a bird, SK_Gannet or A_Gannet_float; null if it has none.
template <class T> T *Find(const TCHAR *What, const char *Model, const TCHAR *Which = nullptr) {
    FString Name = FString(What) + ANSI_TO_TCHAR(Model);
    if (Which)
        Name += FString(TEXT("_")) + Which;
    const FString Package = TEXT("/Game/Generated/") + Name;
    return FPackageName::DoesPackageExist(Package)
               ? LoadObject<T>(nullptr, *(Package + TEXT(".") + Name))
               : nullptr;
}

void Follow(double &Value, double Target, double Seconds, double Time) {
    Value += (Target - Value) * (1 - FMath::Exp(-Seconds / Time));
}

double Step(double A, double B, double V) { return FMath::SmoothStep(A, B, V); }

} // namespace

void UArelaGannet::Keep() {
    for (int32 K = 0; K < arela::Kinds; ++K)
        Kept.Add(Find<USkeletalMesh>(TEXT("SK_"), arela::species(arela::Kind(K)).model));
}

void UArelaGannet::Load(const arela::Species &Species) {
    const char *Model = Species.model;
    auto *Asset = Find<USkeletalMesh>(TEXT("SK_"), Model);
    const arela::Species &Nor = arela::species(arela::Kind::Nor);
    Own = &Species;
    Size = Species.span / Nor.span;
    Girth = FMath::Pow(Species.mass / Nor.mass, 1.0 / 3);
    Scale = Asset ? 1 : Size;
    if (!Asset)
        Asset = Find<USkeletalMesh>(TEXT("SK_"), Model = Nor.model);
    if (!Asset)
        return;
    EmptyOverrideMaterials(); // the colours of the bird before
    SetSkinnedAssetAndUpdate(Asset);
    SetRelativeScale3D(FVector(Scale));
    Rest.Reset();
    Parents.Reset();
    Core.Reset();
    Index.Reset();
    const FReferenceSkeleton &Ref = Asset->GetRefSkeleton();
    const int32 Bones = Ref.GetNum();
    TMap<FString, int32> Names;
    arela::Skeleton Known = arela::gannetBones();
    for (int32 B = 0; B < arela::bone::Count; ++B)
        Names.Add(UTF8_TO_TCHAR(Known[B].name.c_str()), B);
    int32 Found = 0;
    for (int32 B = 0; B < Bones; ++B) {
        const int32 Parent = Ref.GetParentIndex(B);
        const int32 *Same = Names.Find(Ref.GetBoneName(B).ToString());
        Parents.Add(Parent);
        Index.Add(Ref.GetBoneName(B), B);
        Core.Add(Same ? *Same : -1);
        Found += Same != nullptr;
        Rest.Add(Parent < 0 ? Ref.GetRefBonePose()[B] : Ref.GetRefBonePose()[B] * Rest[Parent]);
        if (Same) { // the core learns the lengths from the model
            const FVector At = Rest[B].GetLocation() * Scale;
            Known[*Same].head = {At.X, -At.Y, At.Z};
        }
    }
    UE_LOG(LogArelaGannet, Display, TEXT("%s: %d of %d bones moved by the core, bill %s, scale %s"),
           ANSI_TO_TCHAR(Species.name), Found, arela::bone::Count,
           *Rest[Index["head"]].GetLocation().ToString(),
           *(Scale * Rest[0].GetScale3D()).ToString());

    // Read once in the life of the game, behind the title: to do it when the bird changes stops the
    // picture for up to 50 ms.
    static TMap<FString, TArray<FPose>> Read;
    for (int32 A = 0; A < Actions; ++A) {
        TArray<FPose> &Made = Read.FindOrAdd(FString(ANSI_TO_TCHAR(Model)) + kActions[A]);
        ON_SCOPE_EXIT { Keys[A] = Made; };
        if (!Made.IsEmpty())
            continue;
        const auto *Clip = Find<UAnimSequence>(TEXT("A_"), Model, kActions[A]);
        if (!Clip) { // it never floats
            Made.SetNum(1);
            Made[0].Turn.Init(FQuat::Identity, Bones);
            continue;
        }
        const FReferenceSkeleton &InClip = Clip->GetSkeleton()->GetReferenceSkeleton();
        const int32 Count = Clip->GetNumberOfSampledKeys();
        Made.SetNum(Count);
        for (int32 K = 0; K < Count; ++K) {
            const FAnimExtractContext At(Clip->GetPlayLength() * K / FMath::Max(1, Count - 1));
            FPose &Key = Made[K];
            TArray<FTransform> Space;
            for (int32 B = 0; B < Bones; ++B) {
                FTransform Local;
                Clip->GetBoneTransform(
                    Local, FSkeletonPoseBoneIndex(InClip.FindBoneIndex(Ref.GetBoneName(B))), At,
                    WITH_EDITOR);
                Space.Add(Parents[B] < 0 ? Local : Local * Space[Parents[B]]);
                Key.Turn.Add(Space[B].GetRotation() * Rest[B].GetRotation().Inverse());
            }
            const int32 Body = Index["body"];
            Key.Shift = Space[Body].GetLocation() - Rest[Body].GetLocation();
        }
    }
    Feathers = CreateDynamicMaterialInstance(0);
    if (TActorIterator<AArelaWorld> It(GetWorld()); It)
        Land = *It;
    const auto Reach = [&](int32 Feather) {
        using namespace arela::bone;
        const double Base = Known[of(Primary + Feather, false)].head.y;
        return Base + (Known[of(Tip + Feather, false)].head.y - Base) / 0.42;
    };
    Longest = 9;
    for (int32 I = 8; I > 5; --I)
        Longest = Reach(I) > Reach(Longest) ? I : Longest;
    Life = arela::GannetPose(Species.plumage, Known);
    for (int32 I = 0; I < 40; ++I) // it comes in as if it had been there
        Life.step(Last.State, HandsOf(Last), GetAir(), Clock + I / 30.0, 1 / 30.0);
}

const arela::Wind &UArelaGannet::GetAir() const {
    static const FCalm Calm;
    return Land ? Land->GetWind() : Calm;
}

void UArelaGannet::Sample(EAction Action, double Share, FPose &Out) const {
    const TArray<FPose> &K = Keys[Action];
    const double At = FMath::Frac(Share) * (K.Num() - 1);
    const int32 I = int32(At);
    Out = K[I];
    if (I + 1 < K.Num())
        Mix(Out, K[I + 1], At - I);
}

void UArelaGannet::Mix(FPose &To, const FPose &From, double Weight) {
    if (Weight <= 0)
        return;
    for (int32 B = 0; B < To.Turn.Num(); ++B)
        To.Turn[B] = FQuat::Slerp(To.Turn[B], From.Turn[B], Weight);
    To.Shift = FMath::Lerp(To.Shift, From.Shift, Weight);
}

void UArelaGannet::LookAbout(double Dt, FPose &Pose) {
    NextGlance -= Dt;
    if (NextGlance <= 0) { // birds look in quick jumps
        NextGlance = Random.FRandRange(0.5f, 3.2f);
        GlanceTo = Random.FRand() < 0.3f ? 0 : Random.FRandRange(-65.f, 65.f);
        NodTo = Random.FRandRange(-12.f, 16.f);
    }
    Follow(Glance, GlanceTo, Dt, 0.12);
    Follow(Nod, NodTo, Dt, 0.12);
    const double Look[] = {0.2, 0.55, 1};
    const TCHAR *const Neck[] = {TEXT("neck1"), TEXT("neck2"), TEXT("head")};
    for (int32 I = 0; I < 3; ++I) {
        FQuat &Turn = Pose.Turn[Index[Neck[I]]];
        Turn = FQuat(kZ, FMath::DegreesToRadians(Look[I] * Glance)) *
               FQuat(kY, FMath::DegreesToRadians(Look[I] * Nod)) * Turn;
    }
}

FTransform UArelaGannet::GetBill() const { return Bill * GetComponentTransform(); }

FVector UArelaGannet::GetWingTip(bool bRight) const {
    using namespace arela::bone;
    // The longest feather goes on past its outer bone, which rests at 42 % of it: BEND in rig.py.
    const FVector Base = Joints[of(Primary + Longest, bRight)],
                  Bend = Joints[of(Tip + Longest, bRight)];
    return GetComponentTransform().TransformPosition(Base + (Bend - Base) / 0.42);
}

TArray<FBirdRod> UArelaGannet::GetRods() const {
    using namespace arela::bone;
    if (Rest.IsEmpty())
        return {};
    const FTransform &To = GetComponentTransform();
    const auto Place = [&](int32 Bone) { return To.TransformPosition(Joints[Bone]); };
    const auto &Pale = Own->pale;
    const FVector Body = Place(arela::bone::Body), Chest = Place(Neck1), Root = Place(Tail);
    TArray<FBirdRod> Rods;
    const auto Add = [&](const FVector &A, const FVector &B, double RadiusA, double RadiusB) {
        const auto &Tone = Pale[Rods.Num()];
        Rods.Add({A, B, RadiusA * Girth, RadiusB * Girth, Tone[0], Tone[1]});
    };
    Add(Root + 0.85 * (Root - Body), Root, 3, 5);
    Add(Root, Chest, 5, 8);
    Add(Chest, Place(Head), 7, 4.5);
    Add(Place(Head), GetBill().GetLocation(), 4, 1);
    for (const bool bRight : {false, true}) {
        if (Hidden > 0.5)
            break;
        const FVector Hand = Place(of(Wrist, bRight));
        Rods.Add(
            {Place(of(Shoulder, bRight)), Hand, 10 * Girth, 8 * Girth, Pale[4][0], Pale[4][1]});
        Rods.Add({Hand, GetWingTip(bRight), 8 * Girth, 2 * Girth, Pale[5][0], Pale[5][1]});
    }
    return Rods;
}

void UArelaGannet::Move(const FGannetMotion &M) {
    if (Rest.IsEmpty())
        return;
    const double Dt = M.Seconds;
    const bool bFloating = M.State.mode == arela::BirdMode::Floating;
    Clock += Dt;
    Follow(Afloat, bFloating ? 1 : 0, Dt, 0.35);
    Follow(Paddling, bFloating && M.bPaddle ? 1 : 0, Dt, 0.4);

    const arela::Wind &Air = GetAir();
    Last = M;
    Last.State.flapPhase = M.FlapPhase;
    const arela::BirdState &State = Last.State;
    Life.step(State, HandsOf(M), Air, Clock, Dt);

    FPose Pose;
    for (const int32 C : Core)
        Pose.Turn.Add(C < 0 ? FQuat::Identity : Mirrored(Life.turn[C]));
    Pose.Shift = Mirrored(Life.shift) / Scale;
    if (Afloat > 0.001) {
        FPose Water, Paddle;
        Sample(Float, Clock / 3.2, Water);
        Sample(Swim, Clock / 0.9, Paddle);
        Mix(Water, Paddle, Paddling);
        // The clips hang the legs down, and the water is clear: seen through it, the bird stood on
        // the sea. At rest they lie under the tail as in flight, and only paddling brings them
        // down.
        const FQuat Lying = Water.Turn[Index["body"]] * Pose.Turn[Index["body"]].Inverse();
        for (const TCHAR *Leg : {TEXT("foot_l"), TEXT("foot_r"), TEXT("web_l"), TEXT("web_r")}) {
            const int32 B = Index[Leg];
            Water.Turn[B] = FQuat::Slerp(Lying * Pose.Turn[B], Water.Turn[B], Paddling);
        }
        Water.Shift.Z -= Own->draws / Scale;
        LookAbout(Dt, Water);
        Mix(Pose, Water, Afloat);
    }
    Pose.Turn[Index["jaw"]] = Pose.Turn[Index["head"]];
    // The closed wing takes over when the open one is nearly folded.
    const double Shut = FMath::Max(Life.shut, Step(0.62, 0.9, Afloat));

    Hidden = Shut;
    TArray<FTransform> Space;
    for (int32 B = 0; B < Rest.Num(); ++B) {
        FTransform At = Rest[B];
        if (Parents[B] >= 0) {
            const FTransform Local = Rest[B].GetRelativeTransform(Rest[Parents[B]]);
            At.SetLocation((Local * Space[Parents[B]]).GetLocation());
        }
        At.SetRotation((Pose.Turn[B] * Rest[B].GetRotation()).GetNormalized());
        const int32 C = Core[B];
        if (C == arela::bone::Body)
            At.AddToTranslation(Pose.Shift);
        if (C == arela::bone::FootL || C == arela::bone::FootR)
            At.AddToTranslation(Pose.Turn[Parents[B]].RotateVector(Mirrored(Life.hips)) / Scale);
        // Either wing is hidden by shrinking it to a point inside the body.
        for (const bool bRight : {false, true})
            if (C == arela::bone::of(arela::bone::Shoulder, bRight))
                At.AddToTranslation(Shut * Size / Scale * FVector(0, bRight ? -5 : 5, -4));
        if (C >= arela::bone::ClosedL)
            At.SetScale3D(
                FVector(FMath::Max(1e-3, FMath::Sqrt(C < arela::bone::Wing ? Shut : 1 - Shut))));
        if (C == arela::bone::Head)
            Bill = FTransform(
                At.GetRotation() * Rest[B].GetRotation().Inverse(),
                At.TransformPosition(Rest[B].InverseTransformPosition(
                    Rest[Index["jaw"]].GetLocation() + FVector(7.9, 0, 0.1) * Size / Scale)));
        if (C >= 0)
            Joints[C] = At.GetLocation();
        Space.Add(At);
        BoneSpaceTransforms[B] = Parents[B] < 0 ? At : At.GetRelativeTransform(Space[Parents[B]]);
    }
    MarkRefreshTransformDirty();
    RefreshBoneTransforms();
    Ruffle(M, Air.at(State.pos, Clock));
}

// What is too small for bones: the loose edges of the feathers, and the wind in the plumage.
// Amplitudes in cm, and rhythms that rise with the speed of the air.
void UArelaGannet::Ruffle(const FGannetMotion &M, const arela::Vec3 &Wind) {
    const arela::BirdState &S = M.State;
    const double Dt = M.Seconds, Speed = S.airspeed, Blow = arela::length(Wind);
    const bool bFlying = S.mode == arela::BirdMode::Flying || S.mode == arela::BirdMode::Diving;
    const bool bUnder = S.mode == arela::BirdMode::Underwater;
    const double Rush = FMath::Pow(FMath::Clamp(Speed / 40, 0.0, 1.2), 1.5);
    const double Edges = bFlying ? 0.12 + 0.85 * Rush + 0.6 * M.Turbulence + 0.25 * S.stroke
                                 : 0.03 * FMath::Min(Blow, 10.0);
    Follow(Shiver, bUnder ? 0 : Edges * (1 - 0.5 * S.fold) * Size, Dt, 0.15);
    Wave = FMath::Fmod(Wave + Dt * UE_DOUBLE_TWO_PI * (4 + 0.22 * (bFlying ? Speed : Blow)),
                       200 * UE_DOUBLE_PI);
    // In flight the plumage is pressed flat; at rest a wind from 2 m/s lifts it.
    const double Plumage = bUnder ? 0 : bFlying ? 0.12 : 0.1 + 0.9 * Step(2, 12, Blow);
    Follow(Breeze, Plumage, Dt, 0.4);
    BreezeWave =
        FMath::Fmod(BreezeWave + Dt * (3 + 1.1 * FMath::Min(Blow, 14.0)), 200 * UE_DOUBLE_PI);
    Feathers->SetScalarParameterValue("Flutter", Shiver);
    Feathers->SetScalarParameterValue("FlutterPhase", Wave);
    Feathers->SetScalarParameterValue("Breeze", Breeze);
    Feathers->SetScalarParameterValue("BreezePhase", BreezeWave);
    Feathers->SetVectorParameterValue("Up", FLinearColor(GetUpVector()));
}
