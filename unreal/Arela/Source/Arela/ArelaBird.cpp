#include "ArelaBird.h"

#include "ArelaArrival.h"
#include "ArelaFish.h"
#include "ArelaGannet.h"
#include "ArelaSea.h"
#include "ArelaSound.h"
#include "ArelaSplash.h"
#include "ArelaStill.h"
#include "ArelaText.h"
#include "ArelaWorld.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "arela/boundary.h"
#include "arela/lighthouse.h"
#include "arela/orbit.h"

namespace {

constexpr int32 kPast = 960;           // 8 s at 120 Hz
constexpr int32 kRewindSpeed = 2;      // times real time
constexpr double kCrashFade = 0.6;     // s to black, and again to come back
constexpr int32 kCrashBack = 360;      // 3 s
constexpr double kPerchDistance = 3;   // m from the camera to the standing bird
constexpr double kStartDistance = 2.2; // and where the game begins
constexpr double kLookBack = 150;      // degrees/s, looking around from a perch
constexpr double kVeil = 0.28;         // s of mist round it until another bird is there
constexpr double kChange = 1.5;        // s until it flies wholly in its own way

// Where it is going: in a figure, along its axis.
FVector CourseOf(const arela::BirdState &S) {
    return Frame::Direction(S.figure == arela::Figure::None ? S.pathForward : S.figureAxis);
}

struct FBinding {
    const TCHAR *Action;
    FKey Key;
    float Scale = 1;
};

// The controls of the plan. Stick, Look and Mouse have two axes.
const TArray<FBinding> &Bindings() {
    static const TArray<FBinding> All = {
        {TEXT("Stick"), EKeys::Gamepad_Left2D},
        {TEXT("Look"), EKeys::Gamepad_Right2D},
        {TEXT("Flap"), EKeys::Gamepad_RightTriggerAxis},
        {TEXT("Fold"), EKeys::Gamepad_LeftTriggerAxis},
        {TEXT("Acro"), EKeys::Gamepad_RightShoulder},
        {TEXT("Brake"), EKeys::Gamepad_LeftShoulder},
        {TEXT("Land"), EKeys::Gamepad_FaceButton_Bottom},
        {TEXT("Gaze"), EKeys::Gamepad_FaceButton_Top},
        {TEXT("Rewind"), EKeys::Gamepad_FaceButton_Right},
        {TEXT("Mouse"), EKeys::Mouse2D},
        {TEXT("Flap"), EKeys::W},
        {TEXT("Brake"), EKeys::S},
        {TEXT("Bank"), EKeys::A, -1},
        {TEXT("Bank"), EKeys::D},
        {TEXT("Fold"), EKeys::SpaceBar},
        {TEXT("Acro"), EKeys::LeftShift},
        {TEXT("Land"), EKeys::LeftMouseButton},
        {TEXT("Around"), EKeys::RightMouseButton},
        {TEXT("Gaze"), EKeys::C},
        {TEXT("Rewind"), EKeys::R},
    };
    return All;
}

// Those that count once for each press. The ones of the sky are read by the sky itself.
struct FTap {
    FKey Key;
    FHands::EButton Button;
};
const TArray<FTap> &Taps() {
    static const TArray<FTap> All = {{EKeys::Q, FHands::HourUp},
                                     {EKeys::Gamepad_DPad_Up, FHands::HourUp},
                                     {EKeys::Gamepad_DPad_Down, FHands::HourDown},
                                     {EKeys::E, FHands::WeatherUp},
                                     {EKeys::Gamepad_DPad_Right, FHands::WeatherUp},
                                     {EKeys::Gamepad_DPad_Left, FHands::WeatherDown},
                                     {EKeys::Escape, FHands::Pause},
                                     {EKeys::Gamepad_Special_Right, FHands::Pause},
                                     {EKeys::M, FHands::Music},
                                     {EKeys::N, FHands::Names},
                                     {EKeys::B, FHands::Change},
                                     {EKeys::Gamepad_Special_Left, FHands::Names},
                                     {EKeys::MouseScrollUp, FHands::Nearer},
                                     {EKeys::MouseScrollDown, FHands::Farther},
                                     {EKeys::Gamepad_RightThumbstick, FHands::Farther}};
    return All;
}

// Radial dead zone and a curve, keeping the direction.
FVector2D Shape(FVector2D V, double Curve) {
    const double Size = V.Size();
    if (Size < 0.12)
        return FVector2D::ZeroVector;
    return V / Size * FMath::Pow(FMath::Min((Size - 0.12) / 0.85, 1.0), Curve);
}

double Follow(double Seconds, double Time) { return 1 - FMath::Exp(-Seconds / Time); }

} // namespace

AArelaBird::AArelaBird() {
    PrimaryActorTick.bCanEverTick = true;
    AutoPossessPlayer = EAutoReceiveInput::Disabled;
    RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
    Body = CreateDefaultSubobject<UArelaGannet>("Gannet");
    Body->SetupAttachment(RootComponent);
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->BoundsScale = 1.5f; // the bounds are those of the rest pose
    Catch = CreateDefaultSubobject<UStaticMeshComponent>("Catch");
    Catch->SetupAttachment(RootComponent);
    Catch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Catch->SetUsingAbsoluteLocation(true);
    Catch->SetUsingAbsoluteRotation(true);
    Catch->SetVisibility(false);
    Sound = CreateDefaultSubobject<UArelaSound>("Sound");
    Sound->SetupAttachment(RootComponent);
    Sound->bAllowSpatialization = false;
    Sound->bAutoActivate = true;
    Sound->bIsUISound = true; // the pause does not cut it: it fades
    Camera = CreateDefaultSubobject<UCameraComponent>("Camera");
    Camera->SetupAttachment(RootComponent);
    Camera->SetUsingAbsoluteLocation(true);
    Camera->SetUsingAbsoluteRotation(true);
    Camera->PostProcessBlendWeight = 0;
}

void AArelaBird::BeginPlay() {
    Super::BeginPlay();
    World = *TActorIterator<AArelaWorld>(GetWorld());
    Body->Keep();
    FString Name;
    FParse::Value(FCommandLine::Get(), TEXT("ArelaBirdKind="), Name);
    Become(arela::kindOf(TCHAR_TO_UTF8(*Name)), true);
    Catch->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Generated/SM_Fish.SM_Fish")));
    Splash = GetWorld()->SpawnActor<AArelaSplash>();
    Water = *TActorIterator<AArelaSea>(GetWorld());
    Fish = GetWorld()->SpawnActor<AArelaFish>();
    Still = FSceneViewExtensions::NewExtension<FArelaStill>();
}

void AArelaBird::StartAt(const arela::Vec3 &Pos, double Azimuth, double Speed) {
    const arela::Vec3 Vel = Frame::ToCore(Frame::Compass(Azimuth, 0).Vector() * Speed * 100);
    Flight.reset(Pos, Vel);
    Previous = Start = Flight.state();
    Past.Reset();
    Accumulated = 0;
    AimYaw = CamYaw = Azimuth;
    AimPitch = CamPitch = 0;
    CamSpeed = Frame::Direction(Vel);
    CamRoll = 0;
}

void AArelaBird::Become(arela::Kind Bird, bool bNow) {
    if (Bird == Kind && !bNow)
        return;
    Kind = Bird;
    FlewAs = Flight.params;
    Changed = bNow ? 1e9 : 0;
    bWears = false;
    if (bNow) {
        PutOn();
        return;
    }
    const arela::BirdState &S = Flight.state();
    if (S.mode == arela::BirdMode::Underwater)
        Splash->Bubble(Frame::ToCore(DrawnAt), S.vel, 200);
    else
        Splash->Wrap(S.forward, S.right,
                     arela::species(Bird).span * (S.mode == arela::BirdMode::Perched ? 0.45 : 1));
}

void AArelaBird::PutOn() {
    bWears = true;
    Body->Load(arela::species(Kind));
    if (Changed > kVeil + 1)
        CamSize = arela::species(Kind).framing.near;
}

void AArelaBird::StartPerched(const arela::Vec3 &Feet, double Azimuth) {
    StartAt(Feet, Azimuth, 0);
    Flight.perch(Feet, Frame::ToCore(Frame::Compass(Azimuth, 0).Vector() * 100));
    Previous = Start = Flight.state();
    Perched = OnRail = 1;
    CamDistance = kStartDistance;
    Side = CamSide = -1;
}

void AArelaBird::Arrive(int32 Place) {
    const FArrival &To = Arrivals()[Place];
    // Nothing of the flight it leaves comes along: no fish, no drops, no fall, no look aside.
    CrashTimer = CatchLeft = Wet = SplashLeft = Swoop = GazeAngle = 0;
    Perched = Diving = Sunk = OnRail = Rolled = Buffet = 0;
    CamClear = Side = CamSide = 1;
    LookOffset = MouseStick = FVector2D::ZeroVector;
    bGazing = bFree = bSoaked = bRewinding = false;
    Input = {};
    if (Place == 0)
        StartPerched(To.At, To.Azimuth);
    else
        StartAt(To.At, To.Azimuth, Flight.params.cruiseSpeed);
    LastAir = arela::BoundaryWind(World->GetWind()).at(Flight.state().pos, Clock);
    Turbulence = 0;
    PoseBird(1, 0);
    MoveCamera(30); // time enough for it to settle behind the bird
    if (const auto *Player = Cast<APlayerController>(Controller))
        Player->PlayerCameraManager->SetGameCameraCutThisFrame();
}

// --- Input ------------------------------------------------------------------

void AArelaBird::MakeActions() {
    Context = NewObject<UInputMappingContext>(this);
    for (const FBinding &B : Bindings()) {
        TObjectPtr<UInputAction> &Action = Actions.FindOrAdd(B.Action);
        if (!Action) {
            Action = NewObject<UInputAction>(this, B.Action);
            Action->ValueType =
                B.Key.IsAxis2D() ? EInputActionValueType::Axis2D : EInputActionValueType::Axis1D;
            Action->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
        }
        FEnhancedActionKeyMapping &Mapping = Context->MapKey(Action, B.Key);
        if (B.Scale != 1) {
            auto *Scale = NewObject<UInputModifierScalar>(Context);
            Scale->Scalar = FVector(B.Scale);
            Mapping.Modifiers.Add(Scale);
        }
    }
}

TArray<TPair<FString, FString>> AArelaBird::Controls(bool bPad) {
    struct FDeed {
        EWord Name;
        TArray<FName> Actions;
        int32 Taps = 0;
    };
    static const TArray<FDeed> Deeds = {
        {EWord::Fly, {TEXT("Mouse"), TEXT("Stick")}},
        {EWord::Turn, {TEXT("Bank")}},
        {EWord::Flap, {TEXT("Flap")}},
        {EWord::Brake, {TEXT("Brake")}},
        {EWord::Dive, {TEXT("Fold")}},
        {EWord::Acrobatics, {TEXT("Acro")}},
        {EWord::Land, {TEXT("Land")}},
        {EWord::LookAround, {TEXT("Around"), TEXT("Look")}},
        {EWord::Zoom, {}, FHands::Nearer | FHands::Farther},
        {EWord::Gaze, {TEXT("Gaze")}},
        {EWord::Rewind, {TEXT("Rewind")}},
        {EWord::Hour, {}, FHands::HourUp | FHands::HourDown},
        {EWord::Weather, {}, FHands::WeatherUp | FHands::WeatherDown},
        {EWord::Music, {}, FHands::Music},
        {EWord::PlaceNames, {}, FHands::Names},
        {EWord::Pause, {}, FHands::Pause}};
    static const TMap<FKey, EWord> Words = {{EKeys::Mouse2D, EWord::Mouse},
                                            {EKeys::MouseScrollUp, EWord::Wheel},
                                            {EKeys::MouseScrollDown, EWord::Wheel},
                                            {EKeys::LeftMouseButton, EWord::Click},
                                            {EKeys::RightMouseButton, EWord::RightClick},
                                            {EKeys::SpaceBar, EWord::Space},
                                            {EKeys::LeftShift, EWord::Shift},
                                            {EKeys::Gamepad_Left2D, EWord::LeftStick},
                                            {EKeys::Gamepad_Right2D, EWord::RightStick},
                                            {EKeys::Gamepad_RightThumbstick, EWord::PressStick},
                                            {EKeys::Gamepad_DPad_Up, EWord::PadUpDown},
                                            {EKeys::Gamepad_DPad_Down, EWord::PadUpDown},
                                            {EKeys::Gamepad_DPad_Left, EWord::PadSides},
                                            {EKeys::Gamepad_DPad_Right, EWord::PadSides}};
    static const TMap<FKey, FString> Marks = {{EKeys::Escape, TEXT("Esc")},
                                              {EKeys::Gamepad_RightTriggerAxis, TEXT("RT")},
                                              {EKeys::Gamepad_LeftTriggerAxis, TEXT("LT")},
                                              {EKeys::Gamepad_RightShoulder, TEXT("RB")},
                                              {EKeys::Gamepad_LeftShoulder, TEXT("LB")},
                                              {EKeys::Gamepad_FaceButton_Bottom, TEXT("A")},
                                              {EKeys::Gamepad_FaceButton_Right, TEXT("B")},
                                              {EKeys::Gamepad_FaceButton_Top, TEXT("Y")},
                                              {EKeys::Gamepad_Special_Left, TEXT("View")},
                                              {EKeys::Gamepad_Special_Right, TEXT("Start")}};
    TArray<TPair<FString, FString>> All;
    for (const FDeed &Deed : Deeds) {
        TArray<FString> With;
        const auto Add = [&](const FKey &Key) {
            if (Key.IsGamepadKey() != bPad)
                return;
            const EWord *Word = Words.Find(Key);
            const FString *Mark = Marks.Find(Key);
            With.AddUnique(Word   ? ArelaText::Say(*Word)
                           : Mark ? *Mark
                                  : Key.GetDisplayName(false).ToString());
        };
        for (const FBinding &B : Bindings())
            if (Deed.Actions.Contains(B.Action))
                Add(B.Key);
        for (const FTap &K : Taps())
            if (Deed.Taps & K.Button)
                Add(K.Key);
        if (!With.IsEmpty())
            All.Emplace(ArelaText::Say(Deed.Name), FString::Join(With, TEXT("  ·  ")));
    }
    return All;
}

bool AArelaBird::Tapped(const APlayerController &Player, FHands::EButton Button) {
    if (const auto *Bird = Cast<AArelaBird>(Player.GetPawn()); Bird && Bird->IsOpening())
        return false;
    return Taps().ContainsByPredicate(
        [&](const FTap &K) { return K.Button == Button && Player.WasInputKeyJustPressed(K.Key); });
}

void AArelaBird::Hush(bool bHush) { Sound->Hush(bHush); }

void AArelaBird::SetupPlayerInputComponent(UInputComponent *Component) {
    Super::SetupPlayerInputComponent(Component);
    MakeActions();
    auto *Enhanced = CastChecked<UEnhancedInputComponent>(Component);
    for (const auto &Pair : Actions)
        Enhanced->BindActionValue(Pair.Value);
    auto *Player = CastChecked<APlayerController>(Controller);
    ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer())
        ->AddMappingContext(Context, 0);
}

FVector2D AArelaBird::Value(FName Action) const {
    const auto *Enhanced = Cast<UEnhancedInputComponent>(InputComponent);
    return Enhanced ? Enhanced->GetBoundActionValue(Actions[Action]).Get<FVector2D>()
                    : FVector2D::ZeroVector;
}

// The hands of this frame. The last device touched is the one that flies.
void AArelaBird::ReadHands() {
    const auto *Player = Cast<APlayerController>(Controller);
    if (!Player)
        return;
    // What no step has taken yet waits for the next.
    const FHands Left = Steps > 0 ? FHands() : Hands;
    Hands.Goes = Left.Goes;
    bool bPad = Hands.Has(FHands::Pad);
    for (const FBinding &B : Bindings()) {
        const bool bUsed = B.Key.IsAxis2D()
                               ? Value(B.Action).Size() > (B.Key.IsGamepadKey() ? 0.25 : 1)
                           : B.Key.IsAxis1D() ? Player->GetInputAnalogKeyState(B.Key) > 0.15f
                                              : Player->IsInputKeyDown(B.Key);
        if (bUsed)
            bPad = B.Key.IsGamepadKey();
    }
    Hands.Stick = Value("Stick");
    Hands.Look = Value("Look");
    Hands.Mouse = Left.Mouse + Value("Mouse");
    Hands.Bank = Value("Bank").X;
    Hands.Flap = Value("Flap").X;
    Hands.Fold = Value("Fold").X;
    Hands.Buttons = (Left.Buttons & FHands::Taps) | (bPad ? FHands::Pad : 0);
    const TPair<const TCHAR *, FHands::EButton> Held[] = {
        {TEXT("Acro"), FHands::Acro},     {TEXT("Brake"), FHands::Brake},
        {TEXT("Land"), FHands::Land},     {TEXT("Gaze"), FHands::Gaze},
        {TEXT("Around"), FHands::Around}, {TEXT("Rewind"), FHands::Rewind}};
    for (const auto &[Name, Button] : Held)
        if (Value(Name).X > 0.5)
            Hands.Buttons |= Button;
    for (const FTap &K : Taps())
        if (Player->WasInputKeyJustPressed(K.Key))
            Hands.Buttons |= K.Button;
}

// In a recorded flight the keys are those of the recording.
void AArelaBird::PassOpening(double Seconds) {
    const bool bRecorded = !Replay.IsEmpty();
    const FHands &H = bRecorded ? Replay[FMath::Min(Stepped, Replay.Num() - 1)] : Hands;
    if (Opening && !bWaiting) {
        const auto *Player = Cast<APlayerController>(Controller);
        if (bRecorded ? H.Press() : Player && Player->WasInputKeyJustPressed(EKeys::AnyKey))
            Opening->skip();
        Opening->step(FMath::Min(Seconds, 0.05)); // a hitch does not make it jump
        if (Opening->over())
            Opening.Reset();
    }
    bDeaf = Opening || H.Press();
}

// One fixed step of the hands: what they ask of the wings.
void AArelaBird::Steer() {
    constexpr double Seconds = arela::Flight::dt;
    static const FHands None;
    const FHands &H = Replay.IsEmpty() ? Hands
                      : bDeaf          ? None
                                       : Replay[FMath::Min(Stepped, Replay.Num()) - 1];
    if (!Replay.IsEmpty()) {
        Hands = H;
        if (H.Goes)
            Arrive(H.Goes - 1);
        if (auto *Player = Cast<APlayerController>(Controller))
            for (const FTap &K : Taps())
                if (H.Has(K.Button) && K.Button < FHands::Nearer &&
                    K.Key != EKeys::Gamepad_DPad_Up && K.Key != EKeys::Gamepad_DPad_Right)
                    for (const EInputEvent Event : {IE_Pressed, IE_Released})
                        Player->InputKey(
                            FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0),
                                               K.Key, Event, Event == IE_Pressed, false, 0));
    }
    const arela::BirdState &S = Flight.state();
    const FFeel &Feel = Tuning.Feel;
    const FRotator Course = CourseOf(S).Rotation();
    const bool bAcro = H.Has(FHands::Acro), bPad = H.Has(FHands::Pad);
    if (bPadBefore && !bPad) { // the mouse takes over from where the bird is going
        AimYaw = Course.Yaw;
        AimPitch = Course.Pitch;
    }
    bPadBefore = bPad;
    Input = {};
    FVector2D Look = FVector2D::ZeroVector;

    if (bPad) {
        const FVector2D Stick = Shape(H.Stick, Feel.stickCurve);
        Input.roll = Stick.X;
        Input.pitch = Feel.invertPitch > 0.5 ? Stick.Y : -Stick.Y;
        Look = Shape(H.Look, 1);
        AimYaw = Course.Yaw;
        AimPitch = Course.Pitch;
    } else {
        const bool bAround = H.Has(FHands::Around);
        const FVector2D Move = bAround ? FVector2D::ZeroVector : H.Mouse;
        if (bAround) {
            LookOffset += H.Mouse * Feel.mouseLook;
            LookOffset.X = FMath::Clamp(LookOffset.X, -180.0, 180.0);
            LookOffset.Y = FMath::Clamp(LookOffset.Y, -60.0, 60.0);
        }
        const double Bank = H.Bank;
        // With the key down the mouse is also a stick that comes back to the centre by itself.
        // Pulled hard, it flies the bird; if not, the aim goes on and there are barrel rolls.
        MouseStick = bAcro ? (MouseStick + Move * Feel.mouseAcro).ClampAxes(-1, 1) *
                                 (1 - Follow(Seconds, 0.35))
                           : FVector2D::ZeroVector;
        bFree =
            bAcro && (bFree || (FMath::Abs(MouseStick.Y) > 0.7 && S.figure == arela::Figure::None));
        if (bFree) {
            Input.roll = FMath::Clamp(MouseStick.X + Bank, -1.0, 1.0);
            Input.pitch = MouseStick.Y;
            AimYaw = Course.Yaw;
            AimPitch = Course.Pitch;
        } else {
            AimYaw = FRotator::NormalizeAxis(AimYaw + Move.X * Feel.mouseDegrees);
            AimPitch = FMath::Clamp(AimPitch + Move.Y * Feel.mouseDegrees, -88.0, 80.0);
            // Folding looks down where it falls; opening the wings, the look comes up level.
            const bool bFlies =
                S.mode == arela::BirdMode::Flying || S.mode == arela::BirdMode::Diving;
            bSoaked &= H.Fold > 0.3; // out of the water, folding again needs a new press
            if (bFlies && H.Fold > 0.3 && !bSoaked && !S.skims) {
                AimPitch += (-76 - AimPitch) * Follow(Seconds, 0.22);
                Swoop = 0.9;
            } else if (Swoop > 0) {
                Swoop -= Seconds;
                AimPitch += (0 - AimPitch) * Follow(Seconds, 0.25);
            }
            Input = arela::steerToward(
                S, Frame::ToCore(Frame::Compass(AimYaw, AimPitch).Vector() * 100), Flight.params);
            if (FMath::Abs(Bank) > 0.1) { // the keys turn, and the aim goes with the bird
                Input.roll = Bank;
                AimYaw = Course.Yaw;
            }
            if (bAcro)
                Input.pitch = FMath::Clamp(Input.pitch, -0.55, 0.55);
        }
    }
    Input.acro = bAcro;
    Input.flap = H.Flap;
    Input.fold = H.Fold;
    Input.brake = H.Has(FHands::Brake);
    // The same button slows down to land, on rock or on the water, and takes off from there.
    const bool bLand = H.Has(FHands::Land);
    const bool bResting = S.mode == arela::BirdMode::Floating || S.mode == arela::BirdMode::Perched;
    if (bLand && !bLandHeld)
        bLeaves = bResting;
    bLandHeld = bLand;
    if (bLand && bLeaves)
        Input.flap = 1;
    else if (bLand && !bResting)
        Input.brake = true;
    if (S.mode == arela::BirdMode::Perched && !bPad) { // the mouse only looks around
        Input.pitch = 0;
        Input.roll = H.Bank;
    }
    bRewinding = H.Has(FHands::Rewind);

    // Looking around springs back when it is let go.
    if (bPad || !H.Has(FHands::Around)) {
        const FVector2D Wanted(Look.X * 150, Look.Y * 60);
        FVector2D Turn = (Wanted - LookOffset) * Follow(Seconds, bPad ? 0.12 : 0.25);
        if (Perched > 0.1) // so near the bird it would be a jerk
            Turn = Turn.GetClampedToMaxSize(kLookBack * Seconds);
        LookOffset += Turn;
    }
    const bool bTaps = InFrame == 0 || !Replay.IsEmpty(); // once, not in each step of the frame
    if (bTaps && H.Has(FHands::Nearer))
        Zoom = FMath::Max(Zoom / 1.2, 0.55);
    if (bTaps &&
        H.Has(FHands::Farther)) // the gamepad has one button: from the farthest to the nearest
        Zoom = bPad && Zoom > 2.8 ? 0.55 : FMath::Min(Zoom * (bPad ? 1.75 : 1.2), 3.0);

    if (bTaps && H.Has(FHands::Change))
        Become(arela::Kind((int32(Kind) + 1) % arela::Kinds));
    if (bTaps && H.Has(FHands::ChangeBack))
        Become(arela::Kind((int32(Kind) + arela::Kinds - 1) % arela::Kinds));

    const bool bGaze = H.Has(FHands::Gaze);
    if (bGaze && !bGazeHeld)
        bGazing = !bGazing;
    bGazeHeld = bGaze;
    if (Input.acro || Input.fold > 0.3 || Input.flap > 0.3 || Look.Size() > 0.3)
        bGazing = false;
}

// --- Flight -----------------------------------------------------------------

void AArelaBird::Step() {
    ++Stepped;
    if (Guide) {
        Previous = Flight.state();
        Clock += arela::Flight::dt;
        arela::BirdState Next = Previous;
        Guide(Next, Clock);
        Flight.restore(Next);
        return;
    }
    if (Scripted)
        Input = *Scripted;
    else
        Steer();
    if (CrashTimer > 0) {
        const double Before = CrashTimer;
        CrashTimer -= arela::Flight::dt;
        if (Before > kCrashFade && CrashTimer <= kCrashFade)
            Return();
    }
    if (bRewinding && !Past.IsEmpty()) {
        Previous = Flight.state();
        Flight.restore(Past.Last());
        Past.SetNum(FMath::Max(0, Past.Num() - kRewindSpeed), EAllowShrinking::No);
        return;
    }
    if (bRewinding)
        return;
    Previous = Flight.state();
    if (Past.Num() == 2 * kPast) // drop the old half at once instead of shifting every step
        Past.RemoveAt(0, kPast, EAllowShrinking::No);
    Past.Add(Previous);
    Clock += arela::Flight::dt;
    Changed += arela::Flight::dt;
    const arela::FlightParams &Own = Tuning.Flight[int32(Kind)];
    Flight.params =
        Changed < kChange ? arela::FlightParams::between(FlewAs, Own, Changed / kChange) : Own;
    const arela::BoundaryWind Air(World->GetWind()); // home from beyond the coast of the game
    const arela::Vec3 Blows = Air.at(Previous.pos, Clock);
    Turbulence += (arela::length(Blows - LastAir) / arela::Flight::dt - Turbulence) * 0.02;
    LastAir = Blows;
    Flight.step(Air.turnBack(Input, Previous, Flight.params),
                arela::Built(World->GetTerrain(), &World->GetSolids(), Previous), Air,
                World->GetSea(), Clock);
    const arela::BirdState &S = Flight.state();
    if (Fish->Step(S)) {
        Flight.feed();
        CatchLeft = 7;
    }
    const double Weight = arela::species(Kind).mass / 3; // against that of Nor
    if (S.splash) {
        SplashLeft = 0.15;
        const double Hit = FMath::Min(arela::length(Previous.vel) / 32, 2.2);
        Splash->Plunge(S.pos, Previous.vel, FMath::Clamp(FMath::Pow(Hit, 1.5) * Weight, 0.02, 1.2));
        Splash->Bubble(S.pos, S.vel, 260);
    }
    const bool bOut = S.exits && !Previous.exits; // it begins to beat out of the water
    if (S.surface || bOut)
        Splash->Burst(S.pos, S.vel, Weight * FMath::Clamp(0.5 + S.airspeed / 10, 0.5, 1.2));
    if (S.surface || bOut) {
        Wet = 2.2;
        Swoop = 1.5; // the look comes up level
        bSoaked = true;
    }
    const bool bRested =
        Previous.mode == arela::BirdMode::Perched || Previous.mode == arela::BirdMode::Floating;
    if (bRested && S.mode != Previous.mode) { // off it goes, wherever the player looked
        const FRotator Course = Frame::Direction(S.pathForward).Rotation();
        AimYaw = Course.Yaw;
        AimPitch = 0;
    }
    if (Flight.state().crash && CrashTimer <= 0)
        CrashTimer = 2 * kCrashFade;
}

// No death: a short blink and the bird is where it was 3 s ago.
void AArelaBird::Return() {
    // Back to clear air, wings open and level, on the course nearest to its own that has
    // no rock ahead: the same dive would only end in the same place.
    const arela::Terrain &Relief = World->GetTerrain();
    int32 Kept = FMath::Max(0, Past.Num() - kCrashBack);
    while (Kept > 0 && Past[Kept].pos.z - Relief.height(Past[Kept].pos.x, Past[Kept].pos.y) < 25)
        --Kept;
    const arela::BirdState Then = Past.IsEmpty() ? Flight.state() : Past[Kept];
    Past.SetNum(Kept);
    const double Course = Frame::Direction(Then.pathForward).Rotation().Yaw;
    double Best = Course, Lowest = 1e9;
    for (int32 I = 0; I < 12; ++I) {
        const double Azimuth = Course + (I % 2 ? -30 : 30) * ((I + 1) / 2);
        const arela::Vec3 Way = Frame::ToCore(Frame::Compass(Azimuth, 0).Vector() * 100);
        double Top = 0;
        for (double R = 20; R <= 200; R += 20)
            Top = FMath::Max(Top, Relief.height(Then.pos.x + Way.x * R, Then.pos.y + Way.y * R));
        Top = FMath::Max(Top, Then.pos.z - 25); // low enough is enough
        if (Top < Lowest - 1) {
            Lowest = Top;
            Best = Azimuth;
        }
    }
    const TArray<arela::BirdState> Earlier = Past;
    const double Rest = Accumulated;
    StartAt(Then.pos, Best, 16);
    Accumulated = Rest;
    Past = Earlier; // rewinding still goes past the crash
    Previous = Flight.state();
}

void AArelaBird::Skip(double Seconds) {
    for (int32 I = FMath::RoundToInt32(Seconds / arela::Flight::dt); I > 0; --I)
        Step();
    CamYaw = AimYaw;
    CamPitch = AimPitch;
}

void AArelaBird::Tick(float Seconds) {
    Super::Tick(Seconds);
    Tuning.Poll();
    Flight.assist = static_cast<arela::Assist>(FMath::Clamp(int32(Tuning.Feel.assist), 0, 2));

    if (Replay.IsEmpty() && !Scripted)
        ReadHands();
    Hands.Buttons |= Changes;
    Changes = 0;
    if (Going) {
        Hands.Goes = Going;
        Going = 0;
        Arrive(Hands.Goes - 1);
    }
    if (bDeaf)
        PassOpening(Seconds);
    if (bWaiting || bDeaf) {
        // Behind the title and in the first picture the standing bird goes on living.
        const bool bLives = Flight.state().mode == arela::BirdMode::Perched && Replay.IsEmpty();
        Hands.Mouse = FVector2D::ZeroVector;
        if (bLives) {
            FHands Kept;
            Kept.Buttons = Hands.Buttons & FHands::Pad;
            Kept.Goes = Hands.Goes;
            Hands = Kept;
        } else if (bWaiting)
            Seconds = 0;
    }
    // A long hitch slows the game down instead of asking for hundreds of steps.
    Accumulated += FMath::Min(double(Seconds), 0.1);
    Steps = FMath::FloorToInt32(Accumulated / arela::Flight::dt);
    Accumulated -= Steps * arela::Flight::dt;
    if (Steps > 0)
        Hands.Mouse /= Steps;
    for (InFrame = 0; InFrame < Steps; ++InFrame)
        Step();
    if (!bWears && Changed > kVeil)
        PutOn();
    if (const auto *Player = Cast<APlayerController>(Controller))
        Player->PlayerCameraManager->SetManualCameraFade(
            FMath::Clamp(1 - FMath::Abs(CrashTimer - kCrashFade) / kCrashFade, 0.0, 1.0),
            FLinearColor::Black, false);
    PoseBird(Accumulated / arela::Flight::dt, Seconds);
    Splash->Carry(Frame::ToCore(DrawnAt));
    HoldFish();
    LeaveTrails(Seconds);
    CatchLeft -= Seconds;
    Wet -= Seconds;
    // It runs off the back, the tail and the wings, most of all in the first beats.
    for (int32 I = Wet > 0 ? int32(Seconds * 70 * Wet * Wet + FMath::FRand()) : 0; I > 0; --I) {
        const FVector Tip = Body->GetWingTip(FMath::RandBool());
        const FVector Off = FMath::Lerp(DrawnAt, Tip, 0.8 * FMath::Square(FMath::FRand()));
        Splash->Drip(Frame::ToCore(Off - Frame::Direction(Flight.state().forward) *
                                             FMath::FRandRange(0.0, 35.0)),
                     Flight.state().vel);
    }
    if (Flight.state().mode == arela::BirdMode::Underwater)
        Splash->Bubble(Frame::ToCore(DrawnAt), Flight.state().vel, 12);
    MoveCamera(Seconds);
    MakeSound(Seconds);
}

// --- Picture ----------------------------------------------------------------

void AArelaBird::PoseBird(double Alpha, float Seconds) {
    const arela::BirdState &S = Flight.state();
    DrawnAt = FMath::Lerp(Frame::ToUnreal(Previous.pos), Frame::ToUnreal(S.pos), Alpha);
    SetActorLocation(DrawnAt);
    Aside =
        FMath::Lerp(Frame::ToUnreal(Previous.figureOffset), Frame::ToUnreal(S.figureOffset), Alpha);
    // In a plunge it turns over, as gannets do, and shows its back to the camera.
    if (Rolled < 0.01)
        RollSide = CamSide < 0 ? -1 : 1;
    const double Plunge =
        S.fold > 0.7 && !Input.acro
            ? arela::species(Kind).rolls * FMath::SmoothStep(0.80, 0.95, -S.forward.z)
            : 0;
    Rolled += (Plunge - Rolled) * Follow(Seconds, 0.22);
    // Afloat it leans with the wave under it, a little late.
    FVector Lies = FVector::UpVector;
    if (S.mode == arela::BirdMode::Floating) {
        constexpr double Half = 0.4; // m: shorter waves pass under it
        const arela::Sea &Sea = World->GetSea();
        const auto At = [&](double E, double N) {
            return Sea.height(S.pos.x + E * Half, S.pos.y + N * Half, Clock);
        };
        Lies = Frame::Direction({At(-1, 0) - At(1, 0), At(0, -1) - At(0, 1), 2 * Half});
    }
    Slope = (Slope + (Lies.GetSafeNormal() - Slope) * Follow(Seconds, 0.2)).GetSafeNormal();
    Body->SetWorldRotation(FQuat::FindBetweenNormals(FVector::UpVector, Slope) *
                           FQuat::Slerp(Frame::Rotation(Previous.forward, Previous.up),
                                        Frame::Rotation(S.forward, S.up), Alpha) *
                           FQuat(FVector::ForwardVector, UE_DOUBLE_PI * Rolled * RollSide));
    FGannetMotion Motion;
    Motion.State = S;
    Motion.State.fold = FMath::Lerp(Previous.fold, S.fold, Alpha);
    Motion.State.stroke = FMath::Lerp(Previous.stroke, S.stroke, Alpha);
    Motion.FlapPhase =
        Previous.flapPhase + FMath::FindDeltaAngleRadians(Previous.flapPhase, S.flapPhase) * Alpha;
    Motion.Roll = Input.roll;
    Motion.Pitch = Input.pitch;
    Motion.bBrake = Input.brake && S.mode != arela::BirdMode::Floating;
    Motion.bPaddle = Input.flap > 0.1 || FMath::Abs(Input.roll) > 0.2;
    Motion.Turbulence =
        FMath::Clamp(Turbulence / 12 + 0.45 * FMath::SmoothStep(18.0, 45.0, S.airspeed), 0.0, 1.0);
    Motion.Seconds = Seconds;
    if (S.mode == arela::BirdMode::Perched)
        Body->StandOn(S, arela::Built(World->GetTerrain(), &World->GetSolids(), S));
    Body->Move(Motion);
}

// Crosswise in the bill, still wriggling, until it goes down.
void AArelaBird::HoldFish() {
    const bool bHeld = CatchLeft > 0 && Flight.state().fish;
    Catch->SetVisibility(bHeld);
    if (!bHeld)
        return;
    const FTransform Bill = Body->GetBill();
    const double Wriggle = 14 * FMath::Sin(Clock * 21) * FMath::SmoothStep(1.0, 5.0, CatchLeft);
    // At the end it is turned head first and slips in.
    const double Down = 1 - FMath::SmoothStep(0.0, 0.7, CatchLeft);
    const FQuat Turn = Bill.GetRotation() * FRotator(0, 90 + Wriggle + 90 * Down, 0).Quaternion();
    Catch->SetWorldLocationAndRotation(
        Bill.GetLocation() - Bill.GetRotation().GetForwardVector() * 12 * Down, Turn);
    Catch->SetWorldScale3D(FVector(1 - 0.6 * Down));
}

// On the water under it and, seldom, in the air behind its wing tips.
void AArelaBird::LeaveTrails(float Seconds) {
    arela::BirdState S = Flight.state();
    S.pos = Frame::ToCore(DrawnAt);
    if (bRewinding || CrashTimer > 0)
        S.vel = {0, 0, 0};
    const FVector Now[2] = {Body->GetWingTip(false), Body->GetWingTip(true)};
    const FVector2D Cut = Water->Follow(S, Now, Body->GetRods(), Flight.params.floats);
    const bool bFlies = S.mode == arela::BirdMode::Flying || S.mode == arela::BirdMode::Diving;
    const double Damp = bFlies && !bRewinding // a hard turn is one that is hard for this bird
                            ? arela::vapour(S.airspeed, S.loadFactor * 7 / Flight.params.maxLoad,
                                            Water->GetWeather())
                            : 0;
    Vapour += (Damp - Vapour) * Follow(Seconds, 0.12);
    const double Strength = Vapour * Tuning.Feel.airTrails;
    for (int32 I = 0; I < 2; ++I) {
        const arela::Vec3 To = Frame::ToCore(Now[I]);
        if (Cut[I] > 0)
            Splash->Skim(To, S.vel, Cut[I], Seconds);
        const double Way = FVector::Dist(Tips[I], Now[I]);
        if (Strength > 0.02 && Way > 1 && Way < 1000) // cm
            Splash->Thread(Frame::ToCore(Tips[I]), To, Strength);
        Tips[I] = Now[I];
    }
}

void AArelaBird::MoveCamera(float Seconds) {
    const arela::BirdState &S = Flight.state();
    const FFeel &Feel = Tuning.Feel;
    const arela::Framing &Own = arela::species(Kind).framing;
    const FVector Course = CourseOf(S);
    const bool bLoop = Input.acro && FMath::Abs(Input.pitch) >= 0.6;
    const bool bRound = S.figure != arela::Figure::None;
    const bool bMouseAim = !UsesGamepad() && !Scripted && !bLoop;
    const FVector Middle = DrawnAt - 0.75 * Aside; // the bird goes round it in a barrel roll

    // The camera follows the course, never the roll. When the course is close to vertical, or
    // during acrobatics, the heading hardly counts: a loop is seen from the side it began on.
    const FRotator Wanted = bMouseAim ? Frame::Compass(AimYaw, AimPitch) : Course.Rotation();
    const double Level = bMouseAim ? 1 : FMath::Square(Course.Size2D());
    const double Yield = bLoop ? 0.12 : 1;
    const double Turn = Own.turn * Feel.camTurnTime * (bMouseAim ? 0.35 : 1);
    CamYaw +=
        FMath::FindDeltaAngleDegrees(CamYaw, Wanted.Yaw) * Follow(Seconds, Turn) * Level * Yield;
    CamPitch += (FMath::Clamp(Wanted.Pitch, -80.0, 55.0) - CamPitch) *
                Follow(Seconds, Turn * (bLoop ? 2 : 1));

    const double Speed = arela::length(S.vel);
    const double Fast = FMath::SmoothStep(14.0 * Own.pace, 40.0 * Own.pace, Speed);
    GazeAngle = bGazing ? GazeAngle + 5 * Seconds : GazeAngle * (1 - Follow(Seconds, 0.5));
    CamZoom += (Zoom - CamZoom) * Follow(Seconds, 0.25);
    CamSize += (Own.near - CamSize) * Follow(Seconds, 0.3);
    // Closed wings make the bird small: the camera comes closer to keep its size on the screen.
    const double Distance =
        (bGazing ? 9 : FMath::Lerp(Feel.camDistance, Feel.camDistanceFast, Fast)) *
        FMath::Lerp(1.0, 0.5, bRound ? 0 : S.fold * (1 - Sunk));
    Sunk += ((S.mode == arela::BirdMode::Underwater ? 1.0 : 0.0) - Sunk) * Follow(Seconds, 0.35);
    const bool bPerched = S.mode == arela::BirdMode::Perched;
    Perched += ((bPerched ? 1.0 : 0.0) - Perched) * Follow(Seconds, bPerched ? 1.1 : 0.5);
    // At the start it is to the left, with the sun behind it and the lantern out of the picture.
    OnRail += ((bPerched && S.keepsFacing ? 1.0 : 0.0) - OnRail) * Follow(Seconds, 0.8);
    const bool bDives = (S.fold > 0.7 && S.airspeed > 18) || S.mode == arela::BirdMode::Underwater;
    Diving += ((bDives ? 1.0 : 0.0) - Diving) * Follow(Seconds, 0.6);
    CamDistance +=
        (FMath::Lerp(Distance, bGazing ? 6 : FMath::Lerp(kPerchDistance, kStartDistance, OnRail),
                     Perched) *
             CamZoom * CamSize -
         CamDistance) *
        Follow(Seconds, bGazing ? 1.5 : 0.4);
    CamFov += (FMath::Lerp(Feel.camFov, Feel.camFovDive + Own.fovDive, Fast) - CamFov) *
              Follow(Seconds, 0.35);

    // The horizon leans only a little, and goes back to level by itself upside down.
    double Lean = bRound ? 0 : FMath::Sin(S.bank) * (bLoop ? 0.5 : 1);
    // A storm rocks the bird, not the picture: only a real turn leans it.
    Lean *=
        FMath::Lerp(1.0, FMath::SmoothStep(0.25, 0.7, FMath::Abs(Lean)), World->GetWind().gale());
    CamRoll += (Feel.camRoll * Lean - CamRoll) * Follow(Seconds, 0.35);
    Buffet += (arela::tremble(S.airspeed, S.fold) - Buffet) * Follow(Seconds, 0.3);
    const double Shake = Feel.camShake * Buffet;
    const FVector2D Jolt(FMath::PerlinNoise1D(Clock * 9), FMath::PerlinNoise1D(Clock * 8 + 50));

    // From above and from the side that the bird shows its back to: the inside of the turn. It goes
    // over to the other side only in a clear turn, and slowly.
    if (!bRound && FMath::Abs(S.bank) > 0.45)
        Side = FMath::Sign(S.bank);
    CamSide += (Side - CamSide) * Follow(Seconds, 1.1);
    const double Open = (1 - Diving) * (1 - Perched);

    FRotator View(
        FMath::Clamp(CamPitch * FMath::GetMappedRangeValueClamped(FVector2D(-80, -20),
                                                                  FVector2D(0.95, 0.85), CamPitch) -
                         FMath::Lerp(4.0, Feel.camDown, Open),
                     -80.0, 70.0),
        CamYaw + LookOffset.X + GazeAngle, 0);
    // The fall is felt with the horizon and the cliff in the picture, not looking straight down.
    const double Under = S.pos.z - FMath::Max(0.0, World->GetTerrain().height(S.pos.x, S.pos.y));
    CamNear += (1 - FMath::SmoothStep(25.0, 120.0, Under) - CamNear) * Follow(Seconds, 0.4);
    const double Lowest =
        -FMath::Lerp(60.0, FMath::Lerp(Feel.camDive, Feel.camDiveLow, CamNear), Diving);
    constexpr double Soft = 5; // degrees over which it stops
    View.Pitch = Lowest + Soft * FMath::Loge(1 + FMath::Exp((View.Pitch - Lowest) / Soft));
    View.Pitch = FMath::Clamp(View.Pitch + LookOffset.Y, -80.0, 70.0);
    // The bird runs ahead when it speeds up and drops back when it brakes.
    const FVector Velocity = bRound ? Course * Speed : Frame::Direction(S.vel);
    CamSpeed += (Velocity - CamSpeed) * Follow(Seconds, 0.45);
    FVector Late = ((CamSpeed - Velocity) * Feel.camLag).GetClampedToMaxSize(0.6) * CamSize *
                   (1 - OnRail); // leaving the rail it would fall back beside the lantern
    if (Late.Z < 0)              // out of a stoop it would sink behind the bird, and see it edge on
        Late.Z *= Own.sinks;
    const double High =
        CamSize * FMath::Lerp(FMath::Lerp(Feel.camHeight, 0.45, Perched), 0.35, Diving);
    View.Pitch -= 7 * Perched;
    // In a dive the bird is seen from behind, above and a little to one side.
    const double Angle =
        FMath::DegreesToRadians((28 * Diving + Feel.camAside * Open) * CamSide - 34 * OnRail);
    const FVector Back = View.Vector() * FMath::Cos(Angle) -
                         FRotationMatrix(View).GetScaledAxis(EAxis::Y) * FMath::Sin(Angle);
    const FVector Arm =
        (FVector(0, 0, High * FMath::Square(FMath::Cos(FMath::DegreesToRadians(View.Pitch)))) +
         Late * (1 - 0.5 * S.fold) - Back * CamDistance) *
        100;
    // Turned back towards the bird a little, which stays off the centre and leaves the view free.
    const double Inwards = (15 * Diving + 0.6 * Feel.camAside * Open) * CamSide - 10 * OnRail;
    View =
        (View.Quaternion() * FQuat(FVector::UpVector, FMath::DegreesToRadians(-Inwards))).Rotator();
    View.Pitch += Jolt.X * Shake;
    View.Yaw += Jolt.Y * Shake;
    View.Roll += CamRoll + Jolt.X * Jolt.Y * 2 * Shake;
    // Beside a wall the camera comes closer to the bird; over a slope it only rises a little.
    const auto FloorAt = [&](const FVector &P) {
        const arela::Vec3 C = Frame::ToCore(P);
        double Floor = World->GetTerrain().height(C.x, C.y) + 0.5;
        if (S.mode != arela::BirdMode::Underwater)
            Floor = FMath::Max(Floor, World->GetSea().height(C.x, C.y, Clock) + 0.4);
        return Floor * 100;
    };
    double Clear = 1;
    while (Clear > 0.25 && FloorAt(Middle + Arm * Clear) - (Middle + Arm * Clear).Z > 100)
        Clear -= 0.05;
    CamClear += (Clear - CamClear) * Follow(Seconds, Clear < CamClear ? 0.05 : 0.6);
    const arela::Built Ground(World->GetTerrain(), &World->GetSolids(), S);
    const FVector Reach = Arm * CamClear;
    FVector At = Frame::ToUnreal(CamArm.step(Ground.solids(), Frame::ToCore(Middle),
                                             Frame::ToCore(Middle + Reach) - Frame::ToCore(Middle),
                                             Seconds));
    const double Below = (DrawnAt - At).Rotation().Pitch;
    At.Z = FMath::Max(At.Z, FMath::Min(FloorAt(At), DrawnAt.Z + 200));
    // On a slope that lifts it, it tilts down as much, or the standing bird falls out of the view.
    View.Pitch += ((DrawnAt - At).Rotation().Pitch - Below) * Perched;
    const arela::Vec3 Eye = Frame::ToCore(At);
    const arela::Sight Sight = arela::clearOf(arela::RobaleiraLantern, {Eye, View.Yaw, View.Pitch},
                                              Frame::ToCore(DrawnAt), Perched);
    At = Frame::ToUnreal(Sight.at);
    View.Yaw = Sight.yaw;
    View.Pitch = Sight.pitch;
    double Fov = CamFov;
    if (Opening) {
        const arela::Opening::Shot Shot = Opening->shot({Sight, Fov}, Frame::ToCore(DrawnAt));
        At = Frame::ToUnreal(Shot.sight.at);
        View.Yaw = Shot.sight.yaw;
        View.Pitch = Shot.sight.pitch;
        Fov = Shot.fov;
    }
    Camera->SetWorldLocationAndRotation(At, View);
    Camera->SetFieldOfView(Fov);
    Still->Reach = float(FVector::Dist(At, DrawnAt) + 120); // as far as its farther wingtip
    const arela::Vec3 Lens = Frame::ToCore(At);
    Splash->Look(*Camera, World->GetSea().height(Lens.x, Lens.y, Clock));
}

// --- Sound ------------------------------------------------------------------

void AArelaBird::MakeSound(float Seconds) {
    const arela::BirdState &S = Flight.state();
    // Where the rock is: ten times a second is enough.
    NextLook -= Seconds;
    if (NextLook <= 0) {
        NextLook = 0.1;
        RockDistance = arela::wallDistance(World->GetTerrain(), S.pos);
        const FVector Right = Camera->GetRightVector();
        double Pull = 0, Total = 1e-6;
        for (int32 A = 0; A < 16; ++A) {
            const double Angle = A * UE_DOUBLE_TWO_PI / 16;
            const double E = FMath::Sin(Angle), N = FMath::Cos(Angle);
            for (const double R : {0.0, 4.0, 10.0, 25.0, 60.0, 150.0, 400.0}) {
                const double Ground = World->GetTerrain().height(S.pos.x + E * R, S.pos.y + N * R);
                if (Ground < 0)
                    continue;
                const double Away =
                    FMath::Sqrt(R * R + FMath::Square(FMath::Max(0.0, S.pos.z - Ground)));
                const double Weight = 1 / (20 + Away);
                Pull += Weight * (N * Right.X + E * Right.Y);
                Total += Weight;
            }
        }
        CoastPan = FMath::Clamp(1.5 * Pull / Total, -1.0, 1.0);
    }
    SplashLeft -= Seconds;
    const arela::Weather Weather = AArelaSea::StartWeather();
    arela::SoundInput In;
    In.airspeed = S.airspeed;
    In.fold = S.fold;
    In.load_factor = S.loadFactor;
    In.stroke = S.stroke * FMath::Cos(S.flapPhase);
    In.bank = S.bank;
    In.height_over_sea = S.pos.z - World->GetSea().height(S.pos.x, S.pos.y, Clock);
    In.rock_distance = RockDistance;
    In.sea_hs =
        FMath::Sqrt(FMath::Square(Weather.swell_hs_m) + FMath::Square(Weather.windsea_hs_m));
    In.wind_mps = arela::length(LastAir);
    In.rain = Weather.rain;
    In.coast_pan = CoastPan;
    In.underwater = S.mode == arela::BirdMode::Underwater;
    In.floating = S.mode == arela::BirdMode::Floating;
    In.perched = S.mode == arela::BirdMode::Perched;
    In.splash = SplashLeft > 0;
    In.voice = arela::species(Kind).voice;
    Sound->Feed(In, Seconds);
}
