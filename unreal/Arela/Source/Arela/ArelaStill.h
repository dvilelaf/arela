#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"

#include <atomic>

// Motion blur for the land and not for the bird: its thin black wingtips cross the picture at 60
// pixels a frame and melted into the ground. Between the upscaler, which needs the true motion, and
// the motion blur, whatever is as near the camera as the bird is said to be still.
class FArelaStill final : public FSceneViewExtensionBase {
  public:
    FArelaStill(const FAutoRegister &Auto) : FSceneViewExtensionBase(Auto) {}

    std::atomic<float> Reach = 0; // cm from the camera; 0: everything is blurred

    void SetupViewFamily(FSceneViewFamily &) override {}
    void SetupView(FSceneViewFamily &, FSceneView &) override {}
    void BeginRenderViewFamily(FSceneViewFamily &) override {}
    void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView &View,
                                       FPostProcessingPassDelegateArray &Callbacks,
                                       bool bEnabled) override;
};
