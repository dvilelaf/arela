#include "ArelaStill.h"

#include "ClearQuad.h"
#include "CommonRenderResources.h"
#include "FXRenderingUtils.h"
#include "OneColorShader.h"
#include "PipelineStateCache.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphUtils.h"
#include "SceneTexturesConfig.h"

BEGIN_SHADER_PARAMETER_STRUCT(FStillParameters, )
RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

void FArelaStill::SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView &,
                                                FPostProcessingPassDelegateArray &Callbacks, bool) {
    // The last place before the motion blur, which reads the motion again there because of
    // r.MotionBlur.AllowExternalVelocityFlatten=0 (DefaultEngine.ini).
    if (Pass != EPostProcessingPass::SSRInput || Reach <= 0)
        return;
    Callbacks.Add(FPostProcessingPassDelegate::CreateLambda(
        [Far = Reach.load()](FRDGBuilder &Graph, const FSceneView &View,
                             const FPostProcessMaterialInputs &Inputs) {
            const auto &Scene = Inputs.SceneTextures.SceneTextures;
            FRDGTextureRef Motion = Scene ? Scene->GetContents()->GBufferVelocityTexture : nullptr;
            FRDGTextureRef Depth = Scene ? Scene->GetContents()->SceneDepthTexture : nullptr;
            if (!Motion || !Depth ||
                !EnumHasAnyFlags(Motion->Desc.Flags, TexCreate_RenderTargetable) ||
                !EnumHasAnyFlags(Depth->Desc.Flags, TexCreate_DepthStencilTargetable))
                return FScreenPassTexture();
            const FMatrix &Lens = View.ViewMatrices.GetViewToClip();
            const float Wall = float(Lens.M[2][2] + Lens.M[3][2] / Far); // the depth of Reach
            const FIntRect Rect = UE::FXRenderingUtils::GetRawViewRectUnsafe(View);
            auto *Parameters = Graph.AllocParameters<FStillParameters>();
            Parameters->RenderTargets[0] = {Motion, ERenderTargetLoadAction::ELoad};
            Parameters->RenderTargets.DepthStencil = {Depth, ERenderTargetLoadAction::ELoad,
                                                      FExclusiveDepthStencil::DepthRead_StencilNop};
            Graph.AddPass(
                RDG_EVENT_NAME("Arela: the bird is still"), Parameters, ERDGPassFlags::Raster,
                [Rect, Wall](FRHICommandList &List) {
                    List.SetViewport(Rect.Min.X, Rect.Min.Y, 0, Rect.Max.X, Rect.Max.Y, 1);
                    FGraphicsPipelineStateInitializer State;
                    List.ApplyCachedRenderTargets(State);
                    State.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
                    State.BlendState = TStaticBlendState<>::GetRHI();
                    // A wall behind the bird, drawn where something hides it. Near is 1, far is 0.
                    State.DepthStencilState = TStaticDepthStencilState<false, CF_Less>::GetRHI();
                    auto *Map = GetGlobalShaderMap(GMaxRHIShaderPlatform);
                    const TShaderMapRef<TOneColorVS<true>> Vertices(Map);
                    TOneColorPixelShaderMRT::FPermutationDomain Kind;
                    Kind.Set<TOneColorPixelShaderMRT::TOneColorPixelShaderNumOutputs>(1);
                    const TShaderMapRef<TOneColorPixelShaderMRT> Pixels(Map, Kind);
                    State.BoundShaderState.VertexDeclarationRHI = GetVertexDeclarationFVector4();
                    State.BoundShaderState.VertexShaderRHI = Vertices.GetVertexShader();
                    State.BoundShaderState.PixelShaderRHI = Pixels.GetPixelShader();
                    State.PrimitiveType = PT_TriangleStrip;
                    SetGraphicsPipelineState(List, State, 0);
                    SetShaderParametersLegacyVS(List, Vertices, Wall);
                    // No motion, as EncodeVelocityToTexture writes it. A 0 would be that of the
                    // land.
                    constexpr float None = 32767.0f / 65535.0f;
                    const FLinearColor Still(None, None, 0, 0);
                    TOneColorPixelShaderMRT::FParameters Colour;
                    Pixels->FillParameters(Colour, &Still, 1);
                    SetShaderParameters(List, Pixels, Pixels.GetPixelShader(), Colour);
                    List.SetStreamSource(0, GClearVertexBuffer.VertexBufferRHI, 0);
                    List.DrawPrimitive(0, 2, 1);
                });
            return FScreenPassTexture(); // the picture itself does not change
        }));
}
