#include "ArelaBatch.h"

#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaBatch, Log, All);

namespace {
TArray<FString> Jobs;
int32 Job = 0;
FString Base;
} // namespace

void ArelaBatch::Begin() {
    FString Text;
    if (Jobs.IsEmpty() && FParse::Value(FCommandLine::Get(), TEXT("ArelaBatch="), Text)) {
        Base = FCommandLine::Get();
        FFileHelper::LoadFileToStringArray(Jobs, *Text);
    }
    if (!Jobs.IsValidIndex(Job))
        return;
    const TCHAR *Line = *Jobs[Job];
    FCommandLine::Set(*(Base + TEXT(" ") + Line));
    UE_LOG(LogArelaBatch, Display, TEXT("batch: job %d begins"), Job);
    FApp::SetUseFixedTimeStep(false); // a film leaves it on
    int32 Width = 0, Height = 0;
    if (FParse::Value(Line, TEXT("ResX="), Width) && FParse::Value(Line, TEXT("ResY="), Height))
        FSystemResolution::RequestResolutionChange(Width, Height, EWindowMode::Windowed);
    if (FParse::Value(Line, TEXT("ArelaCmds="), Text, false)) {
        TArray<FString> Commands;
        Text.ParseIntoArray(Commands, TEXT(";"));
        for (const FString &Command : Commands)
            GEngine->Exec(nullptr, *Command);
    }
}

bool ArelaBatch::Next(UWorld &World) {
    if (Jobs.IsEmpty())
        return false;
    UE_LOG(LogArelaBatch, Display, TEXT("batch: job %d ends"), Job);
    if (++Job >= Jobs.Num())
        return false;
    // What this job loaded stays for the next one: bringing it back takes over a minute.
    for (TObjectIterator<UObject> It; It; ++It)
        if ((It->IsA<UStaticMesh>() || It->IsA<UMaterialInterface>()) &&
            It->GetPathName().StartsWith(TEXT("/Game/")))
            It->AddToRoot();
    UGameplayStatics::OpenLevel(&World, TEXT("/Engine/Maps/Entry"));
    return true;
}
