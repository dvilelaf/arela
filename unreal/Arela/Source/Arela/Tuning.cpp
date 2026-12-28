#include "Tuning.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaTuning, Log, All);

FTuning::FTuning() {
    Reset();
    Path = FPaths::ProjectDir() / TEXT("Tuning.txt");
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTuning="), Path);
    Read();
    bLive = FParse::Param(FCommandLine::Get(), TEXT("ArelaTuningLive"));
}

void FTuning::Reset() {
    for (int32 I = 0; I < arela::Kinds; ++I)
        Flight[I] = arela::species(arela::Kind(I)).flight;
    Feel = {};
}

void FTuning::Poll() {
    if (!bLive)
        return;
    const double Now = FPlatformTime::Seconds();
    if (Now < NextCheck)
        return;
    NextCheck = Now + 0.5;
    Read();
}

void FTuning::Read() {
    const FDateTime Latest = IFileManager::Get().GetTimeStamp(*Path);
    if (Latest == Stamp)
        return;
    Stamp = Latest;
    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
        return;
    Reset(); // a line taken out of the file goes back to its default
    for (const FString &Line : Lines) {
        FString Name, Value;
        if (Line.StartsWith("#") || !Line.TrimStartAndEnd().Split(TEXT(" "), &Name, &Value))
            continue;
        if (!Value.TrimStart().IsNumeric() || !Set(Name, FCString::Atod(*Value)))
            UE_LOG(LogArelaTuning, Warning, TEXT("not understood: %s"), *Line);
    }
    UE_LOG(LogArelaTuning, Display, TEXT("read %s"), *Path);
}

bool FTuning::Set(const FString &Name, double Value) {
#define X(Field, Default)                                                                          \
    if (Name.Equals(TEXT(#Field), ESearchCase::IgnoreCase)) {                                      \
        Feel.Field = Value;                                                                        \
        return true;                                                                               \
    }
    ARELA_FEEL_PARAMS(X)
#undef X
    FString Of, Field;
    if (!Name.Split(TEXT("."), &Of, &Field))
        Field = Name;
    const int32 Kind = int32(arela::kindOf(TCHAR_TO_UTF8(*Of)));
    if (Kind == 0 && !Of.IsEmpty() && Of != TEXT("Nor"))
        return false;
#define X(Known, Default)                                                                          \
    if (Field.Equals(TEXT(#Known), ESearchCase::IgnoreCase))                                       \
        return Flight[Kind].set(#Known, Value);
    ARELA_FLIGHT_PARAMS(X)
#undef X
    return false;
}

FString FTuning::List(bool bChangedOnly) const {
    FString Out;
    FString Of;
    const auto Add = [&](const TCHAR *Name, double Value, double Default) {
        if (!bChangedOnly || Value != Default)
            Out += FString::Printf(TEXT("%s%s %g\n"), *Of, Name, Value);
    };
#define X(Field, Default) Add(TEXT(#Field), Feel.Field, Default);
    ARELA_FEEL_PARAMS(X)
#undef X
#define X(Field, Default) Add(TEXT(#Field), Flight[I].Field, Own.flight.Field);
    for (int32 I = 0; I < arela::Kinds; ++I) {
        const arela::Species &Own = arela::species(arela::Kind(I));
        Of = I == 0 ? FString() : FString(UTF8_TO_TCHAR(Own.name)) + TEXT(".");
        ARELA_FLIGHT_PARAMS(X)
    }
#undef X
    return Out;
}

void FTuning::Save() const {
    const FString Text =
        TEXT("# name value; only what differs from the defaults. See arela.list\n") + List(true);
    if (!FFileHelper::SaveStringToFile(Text, *Path))
        UE_LOG(LogArelaTuning, Error, TEXT("cannot write %s"), *Path);
}
