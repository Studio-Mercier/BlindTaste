// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "CoreMinimal.h"

// MobileSubpassPostProcess.h and the provider interface it declares exist only in
// the Meta engine fork, so the whole render path is gated. Keep CoreMinimal.h above
// this line -- it is what defines WITH_OCULUS_BRANCH.
#ifdef WITH_OCULUS_BRANCH

#include "MobileSubpassPostProcess.h"
#include "MobileSubpassBloomWeights.h"
#include "RenderGraphResources.h"
#include "RendererInterface.h"

class FFinalPostProcessSettings;
class FRDGBuilder;
class FSceneView;
class UWorld;

namespace OculusXR
{
	void InitializeMobileSubpassBloomComponentRegistry_GameThread();
	void ShutdownMobileSubpassBloomComponentRegistry_GameThread();

	void SetMobileSubpassBloomComponentOwner_GameThread(
		const UWorld* World,
		uint64 OwnerId,
		bool bActive);

	bool IsMobileSubpassBloomComponentOwner_RenderThread(
		const FSceneView& View,
		uint64 OwnerId);

	struct FMobileSubpassBloomRenderSettings
	{
		float IntensityScale = 1.0f;
		FLinearColor TintScale = FLinearColor::White;
		bool bSunMerge = true;
		float SunSkyStartCm = 3000.0f;
		float SunSkyEndCm = 8000.0f;
		float SunIntensity = 4.0f;
		float SunHaloWeight = 0.5f;
		float SunCoreTightness = 350.0f;
		float SunHaloFalloff = 6.0f;
	};

	class FMobileSubpassBloom : public IMobileSubpassPostProcessProvider, public IMobileCurrentFrameBloomProvider
	{
	public:
		FMobileSubpassBloom();
		virtual ~FMobileSubpassBloom();

		void SetRenderSettings_RenderThread(
			const FMobileSubpassBloomRenderSettings& InSettings);

		static int32 GetPyramidDownsampleFactor();
		bool RequiresSceneDepth_RenderThread(const FSceneView& View) const;

		// Consumes the retained HDR power map and builds a rotation-only,
		// infinite-depth history bloom pyramid before the base pass.
		void BuildPyramidAndReproject_RenderThread(
			FRDGBuilder& GraphBuilder,
			const FSceneView& View);

		// Holds the renderer-owned full-resolution HDR power map for next frame.
		// Threshold and soft-knee are applied when history is consumed. When the
		// renderer supplies stored scene depth, retain it for the next frame's optional
		// inline sun mask; missing, unproduced, or memoryless depth clears that history.
		void ExtractBrightnessForNextFrame_RenderThread(
			FRDGBuilder& GraphBuilder,
			const FSceneView& View,
			FRDGTextureRef PowerMapTexture,
			FRDGTextureRef SceneDepthTexture);

		virtual void ProvideMobileSubpassPostProcessInputs(
			FRDGBuilder& GraphBuilder,
			const FSceneView& View,
			EMobileSubpassPostProcessSlot Slot,
			FMobileSubpassPostProcessInputs& Inout) override;

		virtual bool ProvideMobileCurrentFrameBloom(
			FRDGBuilder& GraphBuilder,
			const FSceneView& View,
			const FMobileCurrentFrameBloomInputs& Inputs,
			FMobileCurrentFrameBloomOutput& OutBloom) override;

	private:
		bool IsExecutionEnabled() const;

		// Result of resolving the sun-shaft screen position and color for both eyes.
		// Consumed by the pre-pyramid injection pass.
		struct FSunCenterInfo
		{
			bool bEnabled = false;
			FVector4f CenterUVLeftRight = FVector4f(0.f, 0.f, 0.f, 0.f);
			FVector4f Color = FVector4f(0.f, 0.f, 0.f, 0.f);
		};

		struct FPerViewState
		{
			// Full-resolution HDR power map held across the frame and reduced on consume.
			TRefCountPtr<IPooledRenderTarget> PrevFrameBrightness;
			// Renderer-owned scene-depth history used only by the optional inline sun mask.
			TRefCountPtr<IPooledRenderTarget> PrevFrameDepth;
			FVector4f PrevFrameDepthInvDeviceZToWorldZTransform = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
			FRDGTextureRef CurrentBloom = nullptr;
			FMatrix44f PrevRotationViewProjMatrix = FMatrix44f::Identity;
			bool bPrevRotationViewProjValid = false;
		};

		FPerViewState ViewStates[2];
		FMobileSubpassBloomRenderSettings RenderSettings;

		struct FAnalyticWeightCache
		{
			FastBloomWeights::FFitKey Key;
			FastBloomWeights::FFitResult Result;
			bool bInitialized = false;
		};
		FAnalyticWeightCache AnalyticWeightCache;

		int32 GetViewStateIndex(const FSceneView& View) const;

		FMatrix44f FrozenPrevRotationViewProj[2] = { FMatrix44f::Identity, FMatrix44f::Identity };
		bool bFrozenPrevRotationViewProjValid[2] = { false, false };
		uint32 FrozenPrevFrameNumber = MAX_uint32;

		FRDGTextureRef BuildDualFilterPyramid_RenderThread(
			FRDGBuilder& GraphBuilder,
			ERHIFeatureLevel::Type FeatureLevel,
			FRDGTextureRef Source,
			FIntPoint ReferenceExtent,
			FIntPoint TargetExtent,
			int32 NumLevels,
			const FFinalPostProcessSettings& PPS,
			const FVector3f& FinalCompositeScale);

		FSunCenterInfo ComputeSunCenter(const FSceneView& View, int32 NumEyesToFill) const;

		void GenerateSkyMaskMips_RenderThread(
			FRDGBuilder& GraphBuilder,
			ERHIFeatureLevel::Type FeatureLevel,
			FRDGTextureRef SkyMask);

		struct FHistoryRotationOutputs
		{
			FRDGTextureRef Brightness = nullptr;
			FRDGTextureRef SkyMask = nullptr;
		};

		// Reprojects retained brightness with rotation only. When requested, the same
		// fullscreen pass samples retained depth at the identical previous-frame UV and
		// co-emits sky-mask mip 0 for sun injection.
		FHistoryRotationOutputs RenderHistoryRotation_RenderThread(
			FRDGBuilder& GraphBuilder,
			const FSceneView& View,
			FRDGTextureRef PrevBrightness,
			FRDGTextureRef PrevDepth,
			const FVector4f& PrevDepthInvDeviceZToWorldZTransform,
			const FMatrix44f (&PrevRotationViewProj)[2],
			const bool (&bPrevRotationViewProjValid)[2],
			float Threshold,
			float Softness,
			int32 SunMarchMode,
			bool bWriteSkyMask);

		// SunExposureScale converts the synthetic sun into the source texture's domain.
		FRDGTextureRef InjectSun_RenderThread(
			FRDGBuilder& GraphBuilder,
			const FSceneView& View,
			FRDGTextureRef BrightnessRDG,
			FRDGTextureRef SkyMaskPyramid,
			const FSunCenterInfo& Sun,
			int32 SunMarchMode,
			float SunExposureScale);
	};

} // namespace OculusXR

#endif // WITH_OCULUS_BRANCH
