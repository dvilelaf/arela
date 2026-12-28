#pragma once

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

// Folder of the relief and other data of tools/geo: inside the packaged game, or in our cache.
inline FString DerivedDir() {
    FString Dir = FPaths::ProjectContentDir() / TEXT("Derived");
    if (!IFileManager::Get().DirectoryExists(*Dir))
        Dir = FPaths::Combine(FPlatformProcess::UserHomeDir(), TEXT(".cache/arela/derived"));
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTerrain="), Dir);
    return FPaths::ConvertRelativePathToFull(Dir);
}
