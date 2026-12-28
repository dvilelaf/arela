#include "ArelaSound.h"

#include "ArelaBird.h"
#include "Async/Async.h"
#include "Derived.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaSound, Log, All);

namespace {

// What tools/music/make.py files has written. Without a file its layer is silent.
std::unique_ptr<const arela::MusicFiles> LoadMusic(const FString &Dir) {
    auto Files = std::make_unique<arela::MusicFiles>();
    for (int32 I = 0; I < arela::MusicFiles::count; ++I) {
        const FString Path = Dir / ANSI_TO_TCHAR(arela::MusicFiles::names[I]) + TEXT(".s16");
        const TUniquePtr<IFileHandle> File(
            FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Path));
        std::vector<int16_t> &Sound = Files->sound[I];
        if (File)
            Sound.resize(File->Size() / sizeof(int16_t));
        if (!File ||
            !File->Read(reinterpret_cast<uint8 *>(Sound.data()), Sound.size() * sizeof(int16_t))) {
            Sound.clear();
            UE_LOG(LogArelaSound, Warning, TEXT("No music in %s"), *Path);
        }
    }
    return Files;
}

} // namespace

bool UArelaSound::Init(int32 &SampleRate) {
    SampleRate = kRate;
    NumChannels = 2;
    if (!Live)
        Live = std::make_unique<arela::Soundscape>(kRate, 1);
    return true;
}

int32 UArelaSound::OnGenerateAudio(float *Out, int32 Samples) {
    Live->render(Out, Samples / 2);
    // Behind the pause the flight stops deciding, so the music waits where it was.
    if (Wanted > 0 || Volume > 0.001f)
        LiveMusic.render(Out, Samples / 2);
    for (int32 I = 0; I < Samples; I += 2) {
        Volume += (Wanted - Volume) / (0.25f * kRate);
        Out[I] *= Volume;
        Out[I + 1] *= Volume;
    }
    Heard += Samples / 2;
    return Samples;
}

void UArelaSound::Feed(const arela::SoundInput &Input, double Seconds) {
    if (Live)
        Live->set(Input);
    if (!bAsked) {
        bAsked = true;
        if (FParse::Value(FCommandLine::Get(), TEXT("ArelaWav="), WavPath))
            Offline = std::make_unique<arela::Soundscape>(kRate, 1);
        GConfig->GetBool(TEXT("Arela"), TEXT("Music"), bMusic, GGameUserSettingsIni);
        if (Live || Offline)
            Loading = Async(EAsyncExecution::ThreadPool,
                            [Dir = DerivedDir() / TEXT("music")] { return LoadMusic(Dir); });
    }
    PlayMusic(Input, Seconds);
    if (!Offline)
        return;
    Offline->set(Input);
    float Block[2 * kBlock];
    for (Owed += Seconds; Owed * kRate >= kBlock; Owed -= double(kBlock) / kRate) {
        const double Began = FPlatformTime::Seconds();
        Offline->render(Block, kBlock);
        OfflineMusic.render(Block, kBlock);
        const double Took = FPlatformTime::Seconds() - Began;
        Spent += Took;
        Slowest = FMath::Max(Slowest, Took);
        for (const float V : Block)
            Wav.Add(int16(FMath::Clamp(V, -1.f, 1.f) * 32767));
    }
}

void UArelaSound::PlayMusic(const arela::SoundInput &Input, double Seconds) {
    if (Loading.IsValid() && Loading.IsReady()) {
        Files = Loading.Consume();
        LiveMusic.load(Files.get());
        OfflineMusic.load(Files.get());
    }
    const APlayerController *Player = GetWorld()->GetFirstPlayerController();
    if (Player && AArelaBird::Tapped(*Player, FHands::Music)) {
        bMusic = !bMusic;
        GConfig->SetBool(TEXT("Arela"), TEXT("Music"), bMusic, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
    arela::MusicInput In;
    In.airspeed = Input.airspeed;
    In.fold = Input.fold;
    In.height_over_sea = Input.height_over_sea;
    In.rock_distance = Input.rock_distance;
    In.underwater = Input.underwater;
    In.floating = Input.floating;
    In.perched = Input.perched;
    In.on = bMusic;
    Mix = Director.step(Seconds, In);
    LiveMusic.set(Mix);
    OfflineMusic.set(Mix);
}

void UArelaSound::EndPlay(const EEndPlayReason::Type Reason) {
    Super::EndPlay(Reason);
    if (Live)
        UE_LOG(LogArelaSound, Display, TEXT("%.1f s sent to the audio device"),
               double(Heard) / kRate);
    if (Wav.IsEmpty())
        return;
    const uint32 Bytes = Wav.Num() * sizeof(int16);
    TArray<uint8> File;
    const auto Text = [&File](const char *T) {
        File.Append(reinterpret_cast<const uint8 *>(T), 4);
    };
    const auto Number = [&File](uint32 V, int32 Size) {
        File.Append(reinterpret_cast<const uint8 *>(&V), Size);
    };
    Text("RIFF");
    Number(36 + Bytes, 4);
    Text("WAVE");
    Text("fmt ");
    Number(16, 4);
    Number(1, 2); // PCM
    Number(2, 2);
    Number(kRate, 4);
    Number(kRate * 4, 4);
    Number(4, 2);
    Number(16, 2);
    Text("data");
    Number(Bytes, 4);
    File.Append(reinterpret_cast<const uint8 *>(Wav.GetData()), Bytes);
    FFileHelper::SaveArrayToFile(File, *WavPath);
    const double Length = double(Wav.Num()) / 2 / kRate, Real = double(kBlock) / kRate;
    UE_LOG(LogArelaSound, Display,
           TEXT("%.1f s of sound: %.2f %% of real time, slowest block %.1f %%"), Length,
           100 * Spent / Length, 100 * Slowest / Real);
}
