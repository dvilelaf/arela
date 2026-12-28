#include "DataDrivenShaderPlatformInfo.h"
#include "DynamicRHI.h"
#include "HAL/PlatformMisc.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"

namespace {

// The engine's own message talks of command line arguments, and there is no Galician in it.
const TCHAR *Sorry() {
    FString Code; // the language chosen in the pause, or that of the system, as in ArelaText.cpp
    if (!GConfig->GetString(TEXT("Arela"), TEXT("Language"), Code, GGameUserSettingsIni))
        Code = FPlatformMisc::GetDefaultLocale();
    if (Code.StartsWith(TEXT("gl")))
        return TEXT("Arela non pode abrirse neste ordenador: precisa unha tarxeta gráfica con "
                    "DirectX 12 e Shader Model 6.6.\n\nSe a túa é posterior a 2016, actualiza "
                    "Windows e o controlador da tarxeta e volve probar.");
    if (Code.StartsWith(TEXT("es")))
        return TEXT("Arela no puede abrirse en este ordenador: necesita una tarjeta gráfica con "
                    "DirectX 12 y Shader Model 6.6.\n\nSi la tuya es posterior a 2016, actualiza "
                    "Windows y el controlador de la tarjeta y vuelve a probar.");
    return TEXT("Arela cannot start on this computer: it needs a graphics card with DirectX 12 and "
                "Shader Model 6.6.\n\nIf yours is from after 2016, update Windows and the driver "
                "of the card and try again.");
}

class FArelaCardModule : public IModuleInterface {
    virtual void StartupModule() override {
        if (!FApp::CanEverRender())
            return;
        for (const TCHAR *Other : {TEXT("vulkan"), TEXT("d3d11"), TEXT("dx11"), TEXT("opengl")})
            if (FParse::Param(FCommandLine::Get(), Other))
                return;
        // The same question that the engine asks a moment later, and the same answer.
        FGenericDataDrivenShaderPlatformInfo::Initialize();
        auto *Direct3D = FModuleManager::LoadModulePtr<IDynamicRHIModule>("D3D12RHI");
        if (Direct3D && Direct3D->IsSupported(ERHIFeatureLevel::SM6))
            return;
        FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, Sorry(), TEXT("Arela"));
        FPlatformMisc::RequestExit(true);
    }
};

} // namespace

IMPLEMENT_MODULE(FArelaCardModule, ArelaCard);
