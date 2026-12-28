#include "Tuning.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTuningTest, "Arela.Tuning.Reload",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

// The file is read at the start; while flying, only if it is asked for.
bool FTuningTest::RunTest(const FString &) {
    const FString Line = FCommandLine::Get();
    const FString File =
        FPaths::CreateTempFilename(FPlatformProcess::UserTempDir(), TEXT("Tuning"));
    const FDateTime Old(2026, 1, 1);
    for (const bool bLive : {false, true}) {
        FFileHelper::SaveStringToFile(TEXT("# nothing changed\n"), *File);
        IFileManager::Get().SetTimeStamp(*File, Old);
        FCommandLine::Set(*(TEXT("-ArelaTuning=") + File +
                            (bLive ? TEXT(" -ArelaTuningLive ") : TEXT(" ")) + Line));
        FTuning Tuning;
        FCommandLine::Set(*Line);
        const FString Before = Tuning.List(false);
        FString Name, Rest;
        Before.Split(TEXT(" "), &Name, &Rest);
        FFileHelper::SaveStringToFile(Name + TEXT(" 123.5\n"), *File);
        Tuning.Poll();
        TestEqual(bLive ? TEXT("asked for, it is read again") : TEXT("else it is not"),
                  Tuning.List(false) != Before, bLive);
    }
    IFileManager::Get().Delete(*File);
    return true;
}

#endif
