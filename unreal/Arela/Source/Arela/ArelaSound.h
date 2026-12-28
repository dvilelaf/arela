#pragma once

#include "Async/Future.h"
#include "Components/SynthComponent.h"
#include "CoreMinimal.h"
#include "arela/music.h"
#include "arela/soundscape.h"

#include <atomic>
#include <memory>

#include "ArelaSound.generated.h"

// arela::Soundscape and the music, played by the audio thread. M turns the music off and on, and it
// is remembered.
//   -ArelaWav=<file.wav>   also renders it apart, in step with the game, to check it without a
//   sound
UCLASS()
class UArelaSound : public USynthComponent {
    GENERATED_BODY()

  public:
    void Feed(const arela::SoundInput &Input, double Seconds);
    void Hush(bool bHush) { Wanted = bHush ? 0 : 1; }
    int64 GetHeard() const { return Heard; } // frames given to the audio device
    bool HasMusic() const { return bMusic; } // what M says
    // The music of a game that begins.
    void Restart() { Director = arela::MusicDirector(uint32(FPlatformTime::Cycles())); }
    bool IsLoaded() const { return Files != nullptr; }
    const arela::MusicMix &GetMix() const { return Mix; } // what is wanted now

  protected:
    virtual bool Init(int32 &SampleRate) override;
    virtual int32 OnGenerateAudio(float *Out, int32 Samples) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

  private:
    void PlayMusic(const arela::SoundInput &Input, double Seconds);

    static constexpr int32 kRate = 48000, kBlock = 512;
    std::unique_ptr<arela::Soundscape> Live, Offline;
    std::unique_ptr<const arela::MusicFiles> Files; // whole in memory: 49 MB
    TFuture<std::unique_ptr<const arela::MusicFiles>> Loading;
    arela::MusicDirector Director{uint32(FPlatformTime::Cycles())};
    arela::MusicPlayer LiveMusic, OfflineMusic;
    arela::MusicMix Mix;
    bool bMusic = true;
    std::atomic<float> Wanted = 1; // of the volume
    float Volume = 1;              // now; only for the audio thread
    std::atomic<int64> Heard = 0;  // frames given to the audio device
    FString WavPath;
    TArray<int16> Wav;
    double Owed = 0;               // s of sound not rendered yet
    double Slowest = 0, Spent = 0; // s
    bool bAsked = false;
};
