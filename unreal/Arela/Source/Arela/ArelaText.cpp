#include "ArelaText.h"

#include "Misc/ConfigCacheIni.h"

namespace {

const FString kWords[][int32(ELanguage::Count)] = {
#define X(Key, Galician, Spanish, English) {TEXT(Galician), TEXT(Spanish), TEXT(English)},
    ARELA_WORDS(X)
#undef X
};

const TCHAR *const kCodes[] = {TEXT("gl"), TEXT("es"), TEXT("en")};

TOptional<ELanguage> Current;

} // namespace

const FString &ArelaText::In(ELanguage Language, EWord Word) {
    return kWords[int32(Word)][int32(Language)];
}

const FString &ArelaText::Say(EWord Word) { return In(GetLanguage(), Word); }

ELanguage ArelaText::Closest(const FString &Locale) {
    for (int32 I = 0; I < int32(ELanguage::Count); ++I)
        if (Locale.Left(2).ToLower() == kCodes[I] &&
            (Locale.Len() == 2 || !FChar::IsAlpha(Locale[2])))
            return ELanguage(I);
    return ELanguage::English;
}

ELanguage ArelaText::GetLanguage() {
    if (!Current) {
        FString Code;
        if (!GConfig->GetString(TEXT("Arela"), TEXT("Language"), Code, GGameUserSettingsIni))
            Code = FPlatformMisc::GetDefaultLocale();
        Current = Closest(Code);
    }
    return *Current;
}

void ArelaText::SetLanguage(ELanguage Next) {
    Current = Next;
    GConfig->SetString(TEXT("Arela"), TEXT("Language"), kCodes[int32(Next)], GGameUserSettingsIni);
    GConfig->Flush(false, GGameUserSettingsIni);
}
