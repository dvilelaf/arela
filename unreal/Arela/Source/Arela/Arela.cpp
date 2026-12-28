#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS
#include <clocale>
#endif

class FArelaModule : public FDefaultGameModuleImpl {
#if PLATFORM_WINDOWS
    // The core opens its files with fopen, that takes the path in the code page of the system: with
    // an accent in the name of the user it would find nothing. This makes it UTF-8.
    virtual void StartupModule() override { std::setlocale(LC_CTYPE, ".UTF8"); }
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FArelaModule, Arela, "Arela");
