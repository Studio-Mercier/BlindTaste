// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "MobileSubpassBloom.h"
#ifdef WITH_OCULUS_BRANCH

#include "GlobalShader.h"
#include "CommonRenderResources.h"
#include "LightShaftRendering.h"
#include "PostProcess/PostProcessing.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderTargetPool.h"
#include "ScenePrivate.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogMobileSubpassBloom, Log, All);

// Quest eyes have asymmetric projections, so history rotation must use the actual
// instanced view. Family->Views exposes only the primary view under mobile multiview
// and previously left right-eye bloom history built from a garbage matrix.
static const FSceneView* GetEyeSceneView(const FSceneView& View, int32 EyeIndex)
{
	if (EyeIndex <= 0)
	{
		return &View;
	}
	// Mobile renderer provider callbacks always receive FViewInfo. Its private
	// instanced-view pointer remains available when Family->Views has only eye 0.
	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(View);
	return ViewInfo.GetInstancedView();
}

DECLARE_GPU_STAT_NAMED(MobileSubpassBloom, TEXT("MobileSubpassBloom"));

namespace OculusXR
{
	// Renderer CVars may register after the plugin's first lookup; retry misses
	// instead of caching a nullptr.
	static IConsoleVariable* FindEngineCVarLazy(const TCHAR* Name, IConsoleVariable*& Cached)
	{
		if (Cached == nullptr)
		{
			Cached = IConsoleManager::Get().FindConsoleVariable(Name);
		}
		return Cached;
	}

	static constexpr float BloomSoftKneeWidth = 0.5f;

	// Bloom threshold resolution used by both history and current-frame extraction.
	// UE uses a negative threshold for pass-through.
	static float ResolveBloomThreshold(const FSceneView& View)
	{
		return FMath::Max(0.0f, View.FinalPostProcessSettings.BloomThreshold);
	}

	struct FResolvedBloomCompositeMetadata
	{
		float Intensity = 0.0f;
		FVector4f Tint = FVector4f::Zero();
		FRDGTextureRef DirtMaskTexture = nullptr;
		FVector4f DirtMaskTint = FVector4f::Zero();
	};

	static bool IsBloomDirtMaskActive(const FPostProcessSettings& Settings)
	{
		return Settings.BloomDirtMask
			&& Settings.BloomDirtMask->GetResource()
			&& Settings.BloomDirtMask->GetResource()->TextureRHI.IsValid()
			&& Settings.BloomDirtMaskIntensity > 0.0f
			&& Settings.BloomIntensity > 0.0f;
	}

	static FResolvedBloomCompositeMetadata ResolveBloomCompositeMetadata(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		const FMobileSubpassBloomRenderSettings& RenderSettings,
		bool bResolveDirtMask)
	{
		FResolvedBloomCompositeMetadata Metadata;
		const FPostProcessSettings& PPS = View.FinalPostProcessSettings;
		Metadata.Intensity = FMath::Max(0.0f, PPS.BloomIntensity) * RenderSettings.IntensityScale;
		Metadata.Tint = FVector4f(
			RenderSettings.TintScale.R,
			RenderSettings.TintScale.G,
			RenderSettings.TintScale.B,
			1.0f);

		if (bResolveDirtMask && IsBloomDirtMaskActive(PPS))
		{
			Metadata.DirtMaskTexture = RegisterExternalTexture(
				GraphBuilder,
				PPS.BloomDirtMask->GetResource()->TextureRHI,
				TEXT("MobileSubpassBloom.DirtMask"));
			const float Scale = PPS.BloomDirtMaskIntensity / PPS.BloomIntensity;
			Metadata.DirtMaskTint = FVector4f(
				PPS.BloomDirtMaskTint.R * Scale,
				PPS.BloomDirtMaskTint.G * Scale,
				PPS.BloomDirtMaskTint.B * Scale,
				1.0f);
		}

		return Metadata;
	}

	static bool IsUsableCurrentFrameTexture(
		const FScreenPassTexture& Texture,
		ETextureDimension ExpectedDimension,
		int32 RequiredArraySlices)
	{
		return Texture.Texture != nullptr
			&& Texture.Texture->Desc.Format != PF_Unknown
			&& Texture.Texture->Desc.Dimension == ExpectedDimension
			&& Texture.Texture->Desc.NumSamples == 1
			&& (ExpectedDimension != ETextureDimension::Texture2DArray
				|| Texture.Texture->Desc.ArraySize >= RequiredArraySlices)
			&& EnumHasAnyFlags(Texture.Texture->Desc.Flags, TexCreate_ShaderResource)
			&& !EnumHasAnyFlags(Texture.Texture->Desc.Flags, TexCreate_Memoryless)
			&& HasBeenProduced(Texture.Texture)
			&& Texture.ViewRect.Width() > 0
			&& Texture.ViewRect.Height() > 0
			&& Texture.ViewRect.Min.X >= 0
			&& Texture.ViewRect.Min.Y >= 0
			&& Texture.ViewRect.Max.X <= Texture.Texture->Desc.Extent.X
			&& Texture.ViewRect.Max.Y <= Texture.Texture->Desc.Extent.Y;
	}

	static FVector4f MakeViewportUVScaleBias(const FScreenPassTexture& Texture)
	{
		const FVector2f Extent(
			static_cast<float>(Texture.Texture->Desc.Extent.X),
			static_cast<float>(Texture.Texture->Desc.Extent.Y));
		return FVector4f(
			static_cast<float>(Texture.ViewRect.Width()) / Extent.X,
			static_cast<float>(Texture.ViewRect.Height()) / Extent.Y,
			static_cast<float>(Texture.ViewRect.Min.X) / Extent.X,
			static_cast<float>(Texture.ViewRect.Min.Y) / Extent.Y);
	}

	static IConsoleVariable* GetBloomQualityCVar()
	{
		static IConsoleVariable* CVar = nullptr;
		return FindEngineCVarLazy(TEXT("r.BloomQuality"), CVar);
	}

	static IConsoleVariable* GetFastBloomPyramidDepthCVar()
	{
		static IConsoleVariable* CVar = nullptr;
		return FindEngineCVarLazy(TEXT("r.Mobile.FastBloom.PyramidDepth"), CVar);
	}

	static int32 ResolveFastBloomPyramidDepth()
	{
		IConsoleVariable* PyramidDepthCVar = GetFastBloomPyramidDepthCVar();
		const int32 ConfiguredDepth = PyramidDepthCVar != nullptr
			? PyramidDepthCVar->GetInt()
			: 0;
		if (ConfiguredDepth > 0)
		{
			return FMath::Clamp(ConfiguredDepth, 1, 6);
		}

		IConsoleVariable* BloomQualityCVar = GetBloomQualityCVar();
		const int32 BloomQuality = BloomQualityCVar != nullptr
			? BloomQualityCVar->GetInt()
			: 3;
		return BloomQuality <= 1 ? 4 : BloomQuality == 2 ? 5
														 : 6;
	}

	static IConsoleVariable* GetFastBloomExtractDownsampleCVar()
	{
		static IConsoleVariable* CVar = nullptr;
		return FindEngineCVarLazy(TEXT("r.Mobile.FastBloom.ExtractDownsample"), CVar);
	}

	// History extraction paths must derive the same total downsample.
	struct FExtractDownsampleTarget
	{
		int32 TotalDownsample;
		FIntPoint DstSize;
	};

	static int32 ResolveFastBloomTotalDownsample(int32 BaseDownsample)
	{
		IConsoleVariable* ExtractDownCVar = GetFastBloomExtractDownsampleCVar();
		const int32 ExtraDown = ExtractDownCVar != nullptr ? FMath::Clamp(ExtractDownCVar->GetInt(), 1, 4) : 1;
		return BaseDownsample * ExtraDown;
	}

	static FExtractDownsampleTarget ComputeExtractDownsampleTarget(int32 BaseDownsample, FIntPoint SrcSize)
	{
		const int32 TotalDownsample = ResolveFastBloomTotalDownsample(BaseDownsample);
		return FExtractDownsampleTarget{
			TotalDownsample,
			FIntPoint(FMath::Max(1, SrcSize.X / TotalDownsample), FMath::Max(1, SrcSize.Y / TotalDownsample))
		};
	}

	static IConsoleVariable* GetFastBloomFastDownsampleCVar()
	{
		static IConsoleVariable* CVar = nullptr;
		return FindEngineCVarLazy(TEXT("r.Mobile.FastBloom.FastDownsample"), CVar);
	}

#if !UE_BUILD_SHIPPING
	static TAutoConsoleVariable<float> CVarFastBloomSunCenterX(
		TEXT("r.Mobile.FastBloom.SunCenterX"), -1.0f,
		TEXT("Override sun-shaft screen X in UV (0..1). <0 = use light shaft."),
		ECVF_Cheat | ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> CVarFastBloomSunCenterY(
		TEXT("r.Mobile.FastBloom.SunCenterY"), 0.3f,
		TEXT("Override sun-shaft screen Y in UV (0..1). Paired with SunCenterX."),
		ECVF_Cheat | ECVF_RenderThreadSafe);
#endif

	static TAutoConsoleVariable<int32> CVarFastBloomBaseDownsample(
		TEXT("r.Mobile.FastBloom.BaseDownsample"), 6,
		TEXT("Base pyramid downsample factor (eye-buffer / N). 6 = 1/6-res (default), 4 = 1/4-res, 8 = 1/8-res."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarFastBloomSunInPyramid(
		TEXT("r.Mobile.FastBloom.SunInPyramid"), 1,
		TEXT("Controls pre-pyramid sun injection. 1=inject a tight depth-occluded sun disc "
			 "before the dual-filter pyramid (default), 0=disable the sun contribution. Tune "
			 "brightness with r.Mobile.FastBloom.SunInPyramid.Gain and tightness with SunCoreTightness."),
		ECVF_RenderThreadSafe);

	// The pyramid spreads the injected disc across the whole bloom kernel, so the
	// sun needs a large gain (~10-40x SunIntensity) to rebuild a bright core
	// comparable to the direct sun merge. Only affects the SunInPyramid=1 path.
	static TAutoConsoleVariable<float> CVarFastBloomSunInPyramidGain(
		TEXT("r.Mobile.FastBloom.SunInPyramid.Gain"), 30.0f,
		TEXT("Intensity multiplier for the pre-pyramid sun injection, on top of SunIntensity. "
			 "Compensates for the pyramid spreading the sun energy across the full bloom kernel. Default 30."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarFastBloomSunMarchTaps(
		TEXT("r.Mobile.FastBloom.SunMarchTaps"), 6,
		TEXT("Radial occlusion taps for the pre-pyramid sun-shaft march. Higher merges the discrete "
			 "tap 'ghosts' along the shaft at higher GPU cost. Default 6."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarFastBloomSunMarchMode(
		TEXT("r.Mobile.FastBloom.SunMarchMode"), 2,
		TEXT("Pre-pyramid sun-shaft occlusion sampling: 0 = point taps, 1 = textureGather-filtered "
			 "taps (smooths low-res depth blocks), 2 = mip-cone (samples a sky-mask mip pyramid so "
			 "each tap is a pre-averaged ray segment; fixes both block steps and tap 'ghosts' cheaply). "
			 "Default 2."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarFastBloomWeightMode(
		TEXT("r.Mobile.FastBloom.WeightMode"), 1,
		TEXT("Bloom up-combine octave-weight profile: 0=legacy Bloom1..6Tint reuse "
			 "with its original higher gain, 1=analytic broad production fit (default), "
			 "2=equal-weight (classic dual-filter), 3=analytic stock deferred-Gaussian fit. "
			 "Modes 1/2/3 share the calibrated total luma; BloomIntensity still scales all modes."),
		ECVF_RenderThreadSafe);

#if !UE_BUILD_SHIPPING
	static TAutoConsoleVariable<int32> CVarFastBloomDebugTarget(
		TEXT("r.Mobile.FastBloom.DebugTarget"),
		0,
		TEXT("Development-only analytic target override: 0=target selected by WeightMode, "
			 "1=stock mobile ring-filter chain."),
		ECVF_RenderThreadSafe);
#endif

	int32 FMobileSubpassBloom::GetPyramidDownsampleFactor()
	{
		IConsoleVariable* CVar = GetBloomQualityCVar();
		const int32 Quality = CVar != nullptr ? CVar->GetInt() : 1;
		if (Quality <= 0)
		{
			return 0;
		}
		return FMath::Clamp(CVarFastBloomBaseDownsample.GetValueOnRenderThread(), 1, 16);
	}

	class FCurrentFrameBloomExtractCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FCurrentFrameBloomExtractCS);
		SHADER_USE_PARAMETER_STRUCT(FCurrentFrameBloomExtractCS, FGlobalShader);

		class FWriteSkyMaskDim : SHADER_PERMUTATION_BOOL("WRITE_SKY_MASK");
		using FPermutationDomain = TShaderPermutationDomain<FWriteSkyMaskDim>;

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DMultiView, CurrentFrameSceneColorTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, CurrentFrameSceneColorSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, CurrentFrameBrightnessOut)
		SHADER_PARAMETER_ARRAY(FVector4f, CurrentFrameSceneColorUVRects, [2])
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DMultiView, CurrentFrameSceneDepthTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, CurrentFrameSceneDepthSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float>, CurrentFrameSkyMaskOut)
		SHADER_PARAMETER_ARRAY(FVector4f, CurrentFrameSceneDepthUVRects, [2])
		SHADER_PARAMETER(FVector4f, CurrentFrameSkyInvDeviceZToWorldZTransform)
		SHADER_PARAMETER(FVector2f, CurrentFrameSkyScaleBias)
		SHADER_PARAMETER(FVector4f, CurrentFrameOutputRect)
		SHADER_PARAMETER(FVector2f, CurrentFrameOutputExtent)
		SHADER_PARAMETER(float, CurrentFrameBloomThreshold)
		SHADER_PARAMETER(float, CurrentFrameBloomSoftness)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}

		static void ModifyCompilationEnvironment(
			const FGlobalShaderPermutationParameters& Parameters,
			FShaderCompilerEnvironment& OutEnvironment)
		{
			FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
			OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), 8);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(
		FCurrentFrameBloomExtractCS,
		"/Plugin/OculusXR/Private/MobileSubpassBloom.usf",
		"CurrentFrameBloomExtractCS",
		SF_Compute);

	class FDualFilterDownCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FDualFilterDownCS);
		SHADER_USE_PARAMETER_STRUCT(FDualFilterDownCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, SrcTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SrcSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, DstTexture)
		SHADER_PARAMETER(FVector2f, SrcSizeInverse)
		SHADER_PARAMETER(FVector2f, DstSize)
		SHADER_PARAMETER(uint32, bFastDownsample)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), 8);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FDualFilterDownCS, "/Plugin/OculusXR/Private/MobileSubpassBloom.usf", "DualFilterDownCS", SF_Compute);

	class FDualFilterUpCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FDualFilterUpCS);
		SHADER_USE_PARAMETER_STRUCT(FDualFilterUpCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, SrcLowTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, SrcHighTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SrcSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, DstTexture)
		SHADER_PARAMETER(FVector2f, DstSize)
		SHADER_PARAMETER(FVector3f, HighTint)
		SHADER_PARAMETER(FVector3f, LowTint)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), 8);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FDualFilterUpCS, "/Plugin/OculusXR/Private/MobileSubpassBloom.usf", "DualFilterUpCS", SF_Compute);

	class FSunInjectCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FSunInjectCS);
		SHADER_USE_PARAMETER_STRUCT(FSunInjectCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, SunInjectBrightnessTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, SkyMaskTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SkyMaskSampler)
		SHADER_PARAMETER_SAMPLER(SamplerState, SkyMaskPointSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, DstTexture)
		SHADER_PARAMETER(FVector2f, DstSize)
		SHADER_PARAMETER(FVector2f, DstSizeInverse)
		SHADER_PARAMETER(FVector4f, SunCenterUVLeftRight)
		SHADER_PARAMETER(FVector4f, SunColor)
		SHADER_PARAMETER(FVector4f, SunProfileParams)
		SHADER_PARAMETER(int32, SunMarchTaps)
		SHADER_PARAMETER(int32, SunMarchMode)
		SHADER_PARAMETER(float, SunMarchMaxLOD)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), 8);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FSunInjectCS, "/Plugin/OculusXR/Private/MobileSubpassBloom.usf", "SunInjectCS", SF_Compute);

	// Coarse sky-mask pyramid for the mip-cone sun march (SunMarchMode 2). Mip 0
	// is generated by a raster pass; this shader only box-averages scalar masks.
	class FSkyMaskPyramidCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FSkyMaskPyramidCS);
		SHADER_USE_PARAMETER_STRUCT(FSkyMaskPyramidCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2DArray, SkySrcTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SkySrcSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float>, SkyDstTexture)
		SHADER_PARAMETER(FVector2f, SkyDstSize)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), 8);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FSkyMaskPyramidCS, "/Plugin/OculusXR/Private/MobileSubpassBloom.usf", "SkyMaskPyramidCS", SF_Compute);

	BEGIN_SHADER_PARAMETER_STRUCT(FHistoryRotationParameters, )
	SHADER_PARAMETER_ARRAY(FMatrix44f, HistoryRotationClipToPreviousClip, [2])
	SHADER_PARAMETER(FUintVector4, HistoryRotationValid)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, HistoryRotationBrightnessTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, HistoryRotationBrightnessSampler)
	SHADER_PARAMETER(float, HistoryRotationThreshold)
	SHADER_PARAMETER(float, HistoryRotationSoftness)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2DMultiView, HistoryRotationDepthTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, HistoryRotationDepthSampler)
	SHADER_PARAMETER(FVector4f, HistoryRotationSkyInvDeviceZToWorldZTransform)
	SHADER_PARAMETER(FVector2f, HistoryRotationSkyScaleBias)
	RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	class FHistoryRotationVS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FHistoryRotationVS);
		SHADER_USE_PARAMETER_STRUCT(FHistoryRotationVS, FGlobalShader);
		using FParameters = FHistoryRotationParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(
		FHistoryRotationVS,
		"/Plugin/OculusXR/Private/MobileSubpassBloom.usf",
		"HistoryRotationVS",
		SF_Vertex);

	class FHistoryRotationPS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FHistoryRotationPS);
		SHADER_USE_PARAMETER_STRUCT(FHistoryRotationPS, FGlobalShader);
		using FParameters = FHistoryRotationParameters;

		class FWriteSkyMaskDim : SHADER_PERMUTATION_BOOL("WRITE_SKY_MASK");
		using FPermutationDomain = TShaderPermutationDomain<FWriteSkyMaskDim>;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsMobilePlatform(Parameters.Platform);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(
		FHistoryRotationPS,
		"/Plugin/OculusXR/Private/MobileSubpassBloom.usf",
		"HistoryRotationPS",
		SF_Pixel);

	FMobileSubpassBloom::FMobileSubpassBloom() = default;
	FMobileSubpassBloom::~FMobileSubpassBloom() = default;

	bool FMobileSubpassBloom::IsExecutionEnabled() const
	{
		return IsMobileFastBloomEnabledAtInit();
	}

	bool FMobileSubpassBloom::RequiresSceneDepth_RenderThread(const FSceneView& View) const
	{
		check(IsInRenderingThread());
		if (!IsExecutionEnabled()
			|| GetPyramidDownsampleFactor() <= 0
			|| !RenderSettings.bSunMerge
			|| RenderSettings.SunIntensity == 0.0f
			|| CVarFastBloomSunInPyramid.GetValueOnRenderThread() == 0
			|| CVarFastBloomSunInPyramidGain.GetValueOnRenderThread() == 0.0f)
		{
			return false;
		}

		const int32 NumViews = View.UsesMobileMultiViewShaders() ? 2 : 1;
		return ComputeSunCenter(View, NumViews).bEnabled;
	}

	void FMobileSubpassBloom::SetRenderSettings_RenderThread(
		const FMobileSubpassBloomRenderSettings& InSettings)
	{
		check(IsInRenderingThread());
		RenderSettings = InSettings;
	}

	int32 FMobileSubpassBloom::GetViewStateIndex(const FSceneView& View) const
	{
		// Instanced stereo would put both eyes in one view sharing slot 0; that
		// config is not exercised on this path.
		const int32 Idx = View.StereoViewIndex;
		return FMath::Clamp(Idx, 0, 1);
	}

	void FMobileSubpassBloom::ExtractBrightnessForNextFrame_RenderThread(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		FRDGTextureRef PowerMapTexture,
		FRDGTextureRef SceneDepthTexture)
	{
		const int32 ViewIdx = GetViewStateIndex(View);
		FPerViewState& State = ViewStates[ViewIdx];
		if (!IsExecutionEnabled()
			|| PowerMapTexture == nullptr
			|| GetPyramidDownsampleFactor() == 0)
		{
			State.PrevFrameBrightness.SafeRelease();
			State.PrevFrameDepth.SafeRelease();
			State.CurrentBloom = nullptr;
			return;
		}

		if (!HasBeenProduced(PowerMapTexture)
			|| EnumHasAnyFlags(PowerMapTexture->Desc.Flags, TexCreate_Memoryless))
		{
			State.PrevFrameBrightness.SafeRelease();
			State.PrevFrameDepth.SafeRelease();
			State.CurrentBloom = nullptr;
			return;
		}

		// Hold the full-resolution HDR power map as the persistent brightness source.
		// ConvertToExternalTexture extends its lifetime out of RDG at zero pass cost;
		// reduction and thresholding happen next frame in the fullscreen history pass.
		State.PrevFrameBrightness = GraphBuilder.ConvertToExternalTexture(PowerMapTexture);

		// Clearing this hold disables only the next frame's sun mask; history bloom
		// does not depend on depth.
		if (
			SceneDepthTexture != nullptr && HasBeenProduced(SceneDepthTexture) && !EnumHasAnyFlags(SceneDepthTexture->Desc.Flags, TexCreate_Memoryless))
		{
			State.PrevFrameDepth = GraphBuilder.ConvertToExternalTexture(SceneDepthTexture);
			State.PrevFrameDepthInvDeviceZToWorldZTransform = FVector4f(View.InvDeviceZToWorldZTransform);
		}
		else
		{
			State.PrevFrameDepth.SafeRelease();
		}
	}

	FRDGTextureRef FMobileSubpassBloom::BuildDualFilterPyramid_RenderThread(
		FRDGBuilder& GraphBuilder,
		ERHIFeatureLevel::Type FeatureLevel,
		FRDGTextureRef Source,
		FIntPoint ReferenceExtent,
		FIntPoint TargetExtent,
		int32 NumLevels,
		const FFinalPostProcessSettings& PPS,
		const FVector3f& FinalCompositeScale)
	{
		check(NumLevels >= 1 && NumLevels <= 6);

		// Up-loop level L merges mip L+1, matching stock Bloom(N)Tint semantics.
		auto TintForLevel = [&PPS](int32 Level) -> FVector3f {
			const FLinearColor& C = (Level <= 0) ? PPS.Bloom1Tint
				: (Level == 1)					 ? PPS.Bloom2Tint
				: (Level == 2)					 ? PPS.Bloom3Tint
				: (Level == 3)					 ? PPS.Bloom4Tint
				: (Level == 4)					 ? PPS.Bloom5Tint
												 : PPS.Bloom6Tint;
			return FVector3f(C.R, C.G, C.B);
		};
		IConsoleVariable* FastDownCVar = GetFastBloomFastDownsampleCVar();
		const bool bFastDown = FastDownCVar != nullptr && FastDownCVar->GetInt() != 0;

		const FIntPoint SrcSize = Source->Desc.Extent;
		const int32 NumViews = FMath::Max<int32>(1, Source->Desc.ArraySize);
		TArray<FRDGTextureRef, TInlineAllocator<7>> DownLevels;
		DownLevels.Add(Source);

		FRDGTextureRef Cur = Source;
		FIntPoint CurSize = SrcSize;
		for (int32 Level = 0; Level < NumLevels; ++Level)
		{
			const FIntPoint NextSize(FMath::Max(1, CurSize.X / 2), FMath::Max(1, CurSize.Y / 2));
			FRDGTextureDesc Desc = FRDGTextureDesc::Create2DArray(
				NextSize,
				PF_FloatR11G11B10,
				FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_UAV,
				NumViews);
			FRDGTextureRef Down = GraphBuilder.CreateTexture(Desc, TEXT("MobileSubpassBloom.Down"));

			FDualFilterDownCS::FParameters* Params = GraphBuilder.AllocParameters<FDualFilterDownCS::FParameters>();
			Params->SrcTexture = Cur;
			Params->SrcSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			Params->DstTexture = GraphBuilder.CreateUAV(Down);
			Params->SrcSizeInverse = FVector2f(1.0f / CurSize.X, 1.0f / CurSize.Y);
			Params->DstSize = FVector2f(NextSize.X, NextSize.Y);
			Params->bFastDownsample = bFastDown ? 1u : 0u;

			TShaderMapRef<FDualFilterDownCS> ComputeShader(GetGlobalShaderMap(FeatureLevel));
			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("MobileSubpassBloom.DownLevel%d", Level),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(NextSize.X, NextSize.Y, NumViews), FIntVector(8, 8, 1)));

			DownLevels.Add(Down);
			Cur = Down;
			CurSize = NextSize;
		}

		// Mode 0 intentionally preserves the higher legacy gain. Modes 1/2/3 share the
		// ship-profile calibration, so comparisons with mode 0 change gain and falloff.
		const int32 WeightMode = FMath::Clamp(CVarFastBloomWeightMode.GetValueOnRenderThread(), 0, 3);
		TArray<FVector3f, TInlineAllocator<8>> LevelTints;
		LevelTints.SetNumUninitialized(NumLevels + 1);
		if (WeightMode == 0)
		{
			for (int32 L = 0; L <= NumLevels; ++L)
			{
				LevelTints[L] = TintForLevel(L);
			}
		}
		else
		{
			float W[FastBloomWeights::MaxOctaveWeights] = {};
			if (WeightMode == 2)
			{
				for (int32 L = 0; L <= NumLevels; ++L)
				{
					W[L] = 1.0f;
				}
			}
			else
			{
				FastBloomWeights::ETarget Target = WeightMode == 1
					? FastBloomWeights::ETarget::BroadProduction
					: FastBloomWeights::ETarget::DeferredGaussian;
#if !UE_BUILD_SHIPPING
				if (CVarFastBloomDebugTarget.GetValueOnRenderThread() != 0)
				{
					Target = FastBloomWeights::ETarget::StockMobile;
				}
#endif
				const FastBloomWeights::FFitKey FitKey{
					NumLevels,
					SrcSize,
					ReferenceExtent,
					TargetExtent,
					bFastDown
						? FastBloomWeights::EKernel::FastBox
						: FastBloomWeights::EKernel::CanonicalDualFilter,
					Target
				};
				if (!AnalyticWeightCache.bInitialized || !(AnalyticWeightCache.Key == FitKey))
				{
					AnalyticWeightCache.Key = FitKey;
					AnalyticWeightCache.Result = FastBloomWeights::ComputeAnalyticFit(FitKey);
					AnalyticWeightCache.bInitialized = true;
					if (!AnalyticWeightCache.Result.bValid)
					{
						UE_LOG(
							LogMobileSubpassBloom,
							Warning,
							TEXT("Analytic bloom weight fit rejected for source=%dx%d reference=%dx%d target-extent=%dx%d depth=%d kernel=%d target-kind=%d; using equal-weight fallback"),
							SrcSize.X,
							SrcSize.Y,
							ReferenceExtent.X,
							ReferenceExtent.Y,
							TargetExtent.X,
							TargetExtent.Y,
							NumLevels,
							static_cast<int32>(FitKey.Kernel),
							static_cast<int32>(FitKey.Target));
					}
				}

				if (AnalyticWeightCache.Result.bValid)
				{
					for (int32 L = 0; L <= NumLevels; ++L)
					{
						W[L] = AnalyticWeightCache.Result.Weights[L];
					}
				}
				else
				{
					// Keep the frame usable when geometry is invalid or the target fit is too weak,
					// without silently substituting an obsolete 1/8 profile.
					for (int32 L = 0; L <= NumLevels; ++L)
					{
						W[L] = 1.0f;
					}
				}
			}

			// Preserve the luma of the six fixed authored stock stages. This is
			// independent of pyramid depth and never duplicates the saturated Bloom6 tint.
			float RefLuma = 0.0f;
			for (int32 L = 0; L < FastBloomWeights::MaxPyramidLevels; ++L)
			{
				const FVector3f T = TintForLevel(L);
				RefLuma += 0.2126f * T.X + 0.7152f * T.Y + 0.0722f * T.Z;
			}
			float ModeSum = 0.0f;
			for (int32 L = 0; L <= NumLevels; ++L)
			{
				ModeSum += W[L];
			}
			const float Scale = (ModeSum > 0.0f) ? (RefLuma / ModeSum) : 0.0f;
			for (int32 L = 0; L <= NumLevels; ++L)
			{
				LevelTints[L] = FVector3f(W[L] * Scale);
			}
		}

		for (int32 Level = NumLevels - 1; Level >= 0; --Level)
		{
			FRDGTextureRef Lower = Cur;
			FRDGTextureRef Higher = DownLevels[Level];
			const FIntPoint UpSize = Higher->Desc.Extent;
			FRDGTextureDesc Desc = FRDGTextureDesc::Create2DArray(
				UpSize,
				PF_FloatR11G11B10,
				FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_UAV,
				NumViews);
			FRDGTextureRef Up = GraphBuilder.CreateTexture(Desc, TEXT("MobileSubpassBloom.Up"));

			FDualFilterUpCS::FParameters* Params = GraphBuilder.AllocParameters<FDualFilterUpCS::FParameters>();
			Params->SrcLowTexture = Lower;
			Params->SrcHighTexture = Higher;
			Params->SrcSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			Params->DstTexture = GraphBuilder.CreateUAV(Up);
			Params->DstSize = FVector2f(UpSize.X, UpSize.Y);
			Params->HighTint = LevelTints[Level];
			// Legacy mode passed the deepest octave through unweighted. The fitted and
			// equal-weight modes apply its explicit weight on the first up-step.
			Params->LowTint = (WeightMode != 0 && Level == NumLevels - 1)
				? LevelTints[NumLevels]
				: FVector3f(1.0f);
			if (Level == 0)
			{
				Params->HighTint *= FinalCompositeScale;
				Params->LowTint *= FinalCompositeScale;
			}

			TShaderMapRef<FDualFilterUpCS> ComputeShader(GetGlobalShaderMap(FeatureLevel));
			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("MobileSubpassBloom.UpLevel%d", Level),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(UpSize.X, UpSize.Y, NumViews), FIntVector(8, 8, 1)));

			Cur = Up;
		}
		return Cur;
	}

	FMobileSubpassBloom::FSunCenterInfo FMobileSubpassBloom::ComputeSunCenter(
		const FSceneView& View,
		int32 NumEyesToFill) const
	{
		FSunCenterInfo Info;
		if (!RenderSettings.bSunMerge)
		{
			return Info;
		}

		// MobileLightShaft is FViewInfo-private; render-thread family views are FViewInfo.
		FVector2f SunUV[2] = { FVector2f::ZeroVector, FVector2f::ZeroVector };
		bool bEyeSet[2] = { false, false };
		FLinearColor SunColor = FLinearColor::Transparent;
		bool bAnyEye = false;
		int32 FirstSetEye = 0;
		for (int32 EyeIdx = 0; EyeIdx < NumEyesToFill; ++EyeIdx)
		{
			const FSceneView* SV = GetEyeSceneView(View, EyeIdx);
			if (SV == nullptr)
			{
				continue;
			}
			const FViewInfo* VI = static_cast<const FViewInfo*>(SV);
			if (VI->MobileLightShaft.IsSet())
			{
				const FVector2D NDC = VI->MobileLightShaft->Center;
				SunUV[EyeIdx] = FVector2f(static_cast<float>((NDC.X + 1.0) * 0.5), static_cast<float>((1.0 - NDC.Y) * 0.5));
				bEyeSet[EyeIdx] = true;
				if (!bAnyEye)
				{
					SunColor = VI->MobileLightShaft->ColorMask;
					FirstSetEye = EyeIdx;
				}
				bAnyEye = true;
			}
		}
		if (bAnyEye)
		{
			// Mirror a missing eye so it cannot paint a shaft from UV (0,0).
			for (int32 EyeIdx = 0; EyeIdx < NumEyesToFill; ++EyeIdx)
			{
				if (!bEyeSet[EyeIdx])
				{
					SunUV[EyeIdx] = SunUV[FirstSetEye];
				}
			}
			Info.bEnabled = true;
			Info.CenterUVLeftRight = FVector4f(SunUV[0].X, SunUV[0].Y, SunUV[1].X, SunUV[1].Y);
			// Normalize to hue because ColorMask can be nearly black.
			const float MaxC = FMath::Max3(SunColor.R, SunColor.G, SunColor.B);
			const FLinearColor SunHue = (MaxC > 1e-4f) ? (SunColor * (1.0f / MaxC)) : FLinearColor(1.0f, 0.85f, 0.6f);
			Info.Color = FVector4f(SunHue.R, SunHue.G, SunHue.B, 0.0f);
		}

#if !UE_BUILD_SHIPPING
		const float OverrideX = CVarFastBloomSunCenterX.GetValueOnRenderThread();
		if (OverrideX >= 0.0f)
		{
			const float OverrideY = CVarFastBloomSunCenterY.GetValueOnRenderThread();
			Info.bEnabled = true;
			Info.CenterUVLeftRight = FVector4f(OverrideX, OverrideY, OverrideX, OverrideY);
			if (Info.Color.X + Info.Color.Y + Info.Color.Z < 1e-4f)
			{
				Info.Color = FVector4f(1.0f, 0.85f, 0.6f, 0.0f);
			}
		}
#endif
		return Info;
	}

	void FMobileSubpassBloom::GenerateSkyMaskMips_RenderThread(
		FRDGBuilder& GraphBuilder,
		ERHIFeatureLevel::Type FeatureLevel,
		FRDGTextureRef SkyMask)
	{
		const int32 NumMips = SkyMask->Desc.NumMips;
		if (NumMips <= 1)
		{
			return;
		}
		const FIntPoint BaseSize = SkyMask->Desc.Extent;
		const int32 NumViews = FMath::Max<int32>(1, SkyMask->Desc.ArraySize);
		for (int32 Mip = 1; Mip < NumMips; ++Mip)
		{
			const FIntPoint MipSize(FMath::Max(1, BaseSize.X >> Mip), FMath::Max(1, BaseSize.Y >> Mip));
			FSkyMaskPyramidCS::FParameters* Params = GraphBuilder.AllocParameters<FSkyMaskPyramidCS::FParameters>();
			Params->SkySrcTexture = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(SkyMask, Mip - 1));
			Params->SkySrcSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			Params->SkyDstTexture = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(SkyMask, Mip));
			Params->SkyDstSize = FVector2f(MipSize.X, MipSize.Y);
			TShaderMapRef<FSkyMaskPyramidCS> ComputeShader(GetGlobalShaderMap(FeatureLevel));
			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("MobileSubpassBloom.SkyMaskPyramid(mip=%d)", Mip),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(MipSize.X, MipSize.Y, NumViews), FIntVector(8, 8, 1)));
		}
	}

	FRDGTextureRef FMobileSubpassBloom::InjectSun_RenderThread(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		FRDGTextureRef BrightnessRDG,
		FRDGTextureRef SkyMaskPyramid,
		const FSunCenterInfo& Sun,
		int32 SunMarchMode,
		float SunExposureScale)
	{
		const int32 NumViews = FMath::Max<int32>(1, BrightnessRDG->Desc.ArraySize);
		const FIntPoint Size = BrightnessRDG->Desc.Extent;

		FRDGTextureDesc Desc = FRDGTextureDesc::Create2DArray(
			Size,
			PF_FloatR11G11B10,
			FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_UAV,
			NumViews);
		FRDGTextureRef Injected = GraphBuilder.CreateTexture(Desc, TEXT("MobileSubpassBloom.BrightnessWithSun"));

		FSunInjectCS::FParameters* Params = GraphBuilder.AllocParameters<FSunInjectCS::FParameters>();
		Params->SunInjectBrightnessTexture = BrightnessRDG;
		Params->SkyMaskTexture = SkyMaskPyramid;
		Params->SkyMaskSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Params->SkyMaskPointSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Params->DstTexture = GraphBuilder.CreateUAV(Injected);
		Params->DstSize = FVector2f(Size.X, Size.Y);
		Params->DstSizeInverse = FVector2f(1.0f / Size.X, 1.0f / Size.Y);
		Params->SunCenterUVLeftRight = Sun.CenterUVLeftRight;
		Params->SunColor = Sun.Color;
		// SunProfileParams.x carries the injected intensity: base intensity boosted by
		// the pyramid gain, since the up-chain blur spreads (and dims) the disc.
		const float Gain = CVarFastBloomSunInPyramidGain.GetValueOnRenderThread();
		Params->SunProfileParams = FVector4f(
			RenderSettings.SunIntensity * Gain * SunExposureScale,
			FMath::Max(UE_KINDA_SMALL_NUMBER, RenderSettings.SunCoreTightness),
			FMath::Max(UE_KINDA_SMALL_NUMBER, RenderSettings.SunHaloFalloff),
			RenderSettings.SunHaloWeight);
		Params->SunMarchTaps = FMath::Max(1, CVarFastBloomSunMarchTaps.GetValueOnRenderThread());
		Params->SunMarchMode = SunMarchMode;
		Params->SunMarchMaxLOD = static_cast<float>(SkyMaskPyramid->Desc.NumMips - 1);

		TShaderMapRef<FSunInjectCS> ComputeShader(GetGlobalShaderMap(View.GetFeatureLevel()));
		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("MobileSubpassBloom.SunInject"),
			ComputeShader,
			Params,
			FComputeShaderUtils::GetGroupCount(FIntVector(Size.X, Size.Y, NumViews), FIntVector(8, 8, 1)));

		return Injected;
	}

	FMobileSubpassBloom::FHistoryRotationOutputs FMobileSubpassBloom::RenderHistoryRotation_RenderThread(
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
		bool bWriteSkyMask)
	{
		FHistoryRotationOutputs Out;
		check(PrevBrightness != nullptr);
		check(!bWriteSkyMask || PrevDepth != nullptr);

		// FastBloom stores one matrix and one view state per stereo eye.
		const int32 NumViews = FMath::Clamp<int32>(PrevBrightness->Desc.ArraySize, 1, 2);
		const FIntPoint FullSize = PrevBrightness->Desc.Extent;
		const FIntPoint Size = ComputeExtractDownsampleTarget(GetPyramidDownsampleFactor(), FullSize).DstSize;

		FRDGTextureDesc BrightnessDesc = FRDGTextureDesc::Create2DArray(
			Size,
			PF_FloatR11G11B10,
			FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable,
			NumViews);
		FRDGTextureRef ReprojectedBrightness = GraphBuilder.CreateTexture(
			BrightnessDesc,
			TEXT("MobileFastBloom.HistoryBrightness"));

		FRDGTextureRef SkyMask = nullptr;
		if (bWriteSkyMask)
		{
			const int32 MaxMips = FMath::FloorLog2(static_cast<uint32>(FMath::Max(Size.X, Size.Y))) + 1;
			const uint8 NumMips = SunMarchMode == 2
				? static_cast<uint8>(FMath::Clamp(MaxMips, 1, 5))
				: 1;
			ETextureCreateFlags Flags = TexCreate_ShaderResource | TexCreate_RenderTargetable;
			if (NumMips > 1)
			{
				Flags |= TexCreate_UAV;
			}
			FRDGTextureDesc SkyDesc = FRDGTextureDesc::Create2DArray(
				Size, PF_R16F, FClearValueBinding::Black, Flags, NumViews, NumMips);
			SkyMask = GraphBuilder.CreateTexture(SkyDesc, TEXT("MobileFastBloom.SkyMaskPyramid"));
		}

		FMatrix44f ClipToPreviousClip[2] = { FMatrix44f::Identity, FMatrix44f::Identity };
		bool bHistoryRotationValid[2] = { false, false };
		for (int32 EyeIdx = 0; EyeIdx < 2; ++EyeIdx)
		{
			const FSceneView* EyeView = GetEyeSceneView(View, EyeIdx);
			if (EyeView == nullptr || !bPrevRotationViewProjValid[EyeIdx])
			{
				// Keep unavailable eye history neutral instead of applying another
				// eye's asymmetric projection or an invalid prior matrix.
				continue;
			}
			const FMatrix44f CurrentRotationViewProj = FMatrix44f(
				EyeView->ViewMatrices.GetViewMatrix().RemoveTranslation()
				* EyeView->ViewMatrices.GetProjectionMatrix());
			ClipToPreviousClip[EyeIdx] = CurrentRotationViewProj.Inverse() * PrevRotationViewProj[EyeIdx];
			bHistoryRotationValid[EyeIdx] = true;
		}

		const float SkyStart = RenderSettings.SunSkyStartCm;
		const float SkyEnd = FMath::Max(RenderSettings.SunSkyEndCm, SkyStart + 1.0f);
		const float SkyScale = 1.0f / (SkyEnd - SkyStart);

		FHistoryRotationParameters* Parameters = GraphBuilder.AllocParameters<FHistoryRotationParameters>();
		Parameters->HistoryRotationClipToPreviousClip[0] = ClipToPreviousClip[0];
		Parameters->HistoryRotationClipToPreviousClip[1] = ClipToPreviousClip[1];
		Parameters->HistoryRotationValid = FUintVector4(
			bHistoryRotationValid[0] ? 1u : 0u,
			bHistoryRotationValid[1] ? 1u : 0u,
			0u,
			0u);
		Parameters->HistoryRotationBrightnessTexture = PrevBrightness;
		Parameters->HistoryRotationBrightnessSampler =
			TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Parameters->HistoryRotationThreshold = Threshold;
		Parameters->HistoryRotationSoftness = Softness;
		Parameters->RenderTargets[0] = FRenderTargetBinding(
			ReprojectedBrightness,
			ERenderTargetLoadAction::ENoAction);
		if (bWriteSkyMask)
		{
			Parameters->HistoryRotationDepthTexture = PrevDepth;
			Parameters->HistoryRotationDepthSampler =
				TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			Parameters->HistoryRotationSkyInvDeviceZToWorldZTransform =
				PrevDepthInvDeviceZToWorldZTransform;
			Parameters->HistoryRotationSkyScaleBias = FVector2f(SkyScale, -SkyStart * SkyScale);
			Parameters->RenderTargets[1] = FRenderTargetBinding(
				SkyMask,
				ERenderTargetLoadAction::ENoAction,
				0);
		}

		FHistoryRotationPS::FPermutationDomain PixelPermutation;
		PixelPermutation.Set<FHistoryRotationPS::FWriteSkyMaskDim>(bWriteSkyMask);
		const ERHIFeatureLevel::Type FeatureLevel = View.GetFeatureLevel();
		GraphBuilder.AddPass(
			RDG_EVENT_NAME("MobileFastBloom.HistoryRotation%s", bWriteSkyMask ? ".SkyMask" : ""),
			Parameters,
			ERDGPassFlags::Raster,
			[Parameters, Size, NumViews, FeatureLevel, PixelPermutation](FRHICommandList& RHICmdList) {
				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
				GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
				GraphicsPSOInit.PrimitiveType = PT_TriangleList;

				const auto GlobalShaderMap = GetGlobalShaderMap(FeatureLevel);
				TShaderMapRef<FHistoryRotationVS> VertexShader(GlobalShaderMap);
				TShaderMapRef<FHistoryRotationPS> PixelShader(GlobalShaderMap, PixelPermutation);
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI =
					GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *Parameters);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *Parameters);
				RHICmdList.SetViewport(
					0.0f,
					0.0f,
					0.0f,
					static_cast<float>(Size.X),
					static_cast<float>(Size.Y),
					1.0f);
				RHICmdList.DrawPrimitive(0, 1, NumViews);
			});

		Out.Brightness = ReprojectedBrightness;
		Out.SkyMask = SkyMask;
		return Out;
	}

	void FMobileSubpassBloom::BuildPyramidAndReproject_RenderThread(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View)
	{
		if (!IsExecutionEnabled())
		{
			return;
		}
		const int32 ViewIdx = GetViewStateIndex(View);
		FPerViewState& State = ViewStates[ViewIdx];

		// Clear history when bloom is disabled, or stale inputs would be reused later.
		if (GetPyramidDownsampleFactor() <= 0)
		{
			State.PrevFrameBrightness.SafeRelease();
			State.PrevFrameDepth.SafeRelease();
			State.CurrentBloom = nullptr;
			return;
		}

		// Freeze the N-1 rotations before advancing both eyes to this frame. This is
		// defensive for any future multi-pass path that invokes this callback per eye.
		const uint32 FrameNum = (View.Family != nullptr) ? View.Family->FrameNumber : GFrameNumberRenderThread;
		if (FrameNum != FrozenPrevFrameNumber)
		{
			FrozenPrevRotationViewProj[0] = ViewStates[0].PrevRotationViewProjMatrix;
			FrozenPrevRotationViewProj[1] = ViewStates[1].PrevRotationViewProjMatrix;
			bFrozenPrevRotationViewProjValid[0] = ViewStates[0].bPrevRotationViewProjValid;
			bFrozenPrevRotationViewProjValid[1] = ViewStates[1].bPrevRotationViewProjValid;
			FrozenPrevFrameNumber = FrameNum;

			for (int32 EyeIdx = 0; EyeIdx < 2; ++EyeIdx)
			{
				const FSceneView* EyeView = GetEyeSceneView(View, EyeIdx);
				if (EyeView == nullptr)
				{
					ViewStates[EyeIdx].bPrevRotationViewProjValid = false;
					continue;
				}
				const FMatrix EyeRotationViewProj = EyeView->ViewMatrices.GetViewMatrix().RemoveTranslation()
					* EyeView->ViewMatrices.GetProjectionMatrix();
				ViewStates[EyeIdx].PrevRotationViewProjMatrix = FMatrix44f(EyeRotationViewProj);
				ViewStates[EyeIdx].bPrevRotationViewProjValid = true;
			}
		}

		if (!State.PrevFrameBrightness.IsValid())
		{
			State.CurrentBloom = nullptr;
			return;
		}

		RDG_EVENT_SCOPE_STAT(
			GraphBuilder,
			MobileSubpassBloom,
			"MobileFastBloom.PreBasepassPyramid");

		FRDGTextureRef BrightnessRDG = GraphBuilder.RegisterExternalTexture(
			State.PrevFrameBrightness,
			TEXT("MobileFastBloom.PrevBrightness"));
		const float Threshold = ResolveBloomThreshold(View);

		FSunCenterInfo SunForInject;
		FRDGTextureRef PrevDepthRDG = nullptr;
		if (CVarFastBloomSunInPyramid.GetValueOnRenderThread() != 0
			&& RenderSettings.bSunMerge
			&& State.PrevFrameDepth.IsValid())
		{
			const int32 NumSunEyesToFill = FMath::Min(
				FMath::Max<int32>(1, static_cast<int32>(BrightnessRDG->Desc.ArraySize)),
				2);
			SunForInject = ComputeSunCenter(View, NumSunEyesToFill);
			if (SunForInject.bEnabled)
			{
				PrevDepthRDG = GraphBuilder.RegisterExternalTexture(
					State.PrevFrameDepth,
					TEXT("MobileFastBloom.PrevDepth"));
			}
		}
		const bool bWriteSkyMask = PrevDepthRDG != nullptr;
		const int32 SunMarchMode = FMath::Clamp(
			CVarFastBloomSunMarchMode.GetValueOnRenderThread(), 0, 2);

		FHistoryRotationOutputs History = RenderHistoryRotation_RenderThread(
			GraphBuilder,
			View,
			BrightnessRDG,
			PrevDepthRDG,
			State.PrevFrameDepthInvDeviceZToWorldZTransform,
			FrozenPrevRotationViewProj,
			bFrozenPrevRotationViewProjValid,
			Threshold,
			BloomSoftKneeWidth,
			SunMarchMode,
			bWriteSkyMask);
		FRDGTextureRef PyramidSource = History.Brightness;
		if (History.SkyMask != nullptr)
		{
			GenerateSkyMaskMips_RenderThread(GraphBuilder, View.GetFeatureLevel(), History.SkyMask);
			// The tonemap power map is stored after inverse-pre-exposure normalization,
			// so history is scene-referred; only current-frame HDR needs PreExposure.
			PyramidSource = InjectSun_RenderThread(
				GraphBuilder,
				View,
				History.Brightness,
				History.SkyMask,
				SunForInject,
				SunMarchMode,
				1.0f);
		}

		const FIntPoint TargetExtent = static_cast<const FViewInfo&>(View).ViewRect.Size();

		FRDGTextureRef Blurred = BuildDualFilterPyramid_RenderThread(
			GraphBuilder,
			View.GetFeatureLevel(),
			PyramidSource,
			BrightnessRDG->Desc.Extent,
			TargetExtent,
			ResolveFastBloomPyramidDepth(),
			View.FinalPostProcessSettings,
			FVector3f(1.0f));

		State.CurrentBloom = Blurred;
	}

	bool FMobileSubpassBloom::ProvideMobileCurrentFrameBloom(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		const FMobileCurrentFrameBloomInputs& Inputs,
		FMobileCurrentFrameBloomOutput& OutBloom)
	{
		check(IsInRenderingThread());
		OutBloom = FMobileCurrentFrameBloomOutput();

		const int32 BaseDownsample = GetPyramidDownsampleFactor();
		if (!IsExecutionEnabled() || BaseDownsample <= 0 || View.Family == nullptr)
		{
			return false;
		}

		const int32 NumFamilyViews = View.Family->Views.Num();
		if (NumFamilyViews < 1 || NumFamilyViews > 2)
		{
			return false;
		}

		const bool bMobileMultiView = View.UsesMobileMultiViewShaders();
		if (NumFamilyViews > 1 && !bMobileMultiView)
		{
			return false;
		}
		const ETextureDimension ExpectedDimension = bMobileMultiView
			? ETextureDimension::Texture2DArray
			: ETextureDimension::Texture2D;
		const int32 MinimumArraySlices = bMobileMultiView ? 2 : 1;
		if (!IsUsableCurrentFrameTexture(Inputs.SceneColor, ExpectedDimension, MinimumArraySlices))
		{
			return false;
		}

		const int32 NumViews = bMobileMultiView
			? Inputs.SceneColor.Texture->Desc.ArraySize
			: 1;
		if (bMobileMultiView && NumViews != 2)
		{
			return false;
		}

		const FFinalPostProcessSettings& PostProcessSettings = View.FinalPostProcessSettings;
		const FResolvedBloomCompositeMetadata Metadata = ResolveBloomCompositeMetadata(
			GraphBuilder,
			View,
			RenderSettings,
			/* bResolveDirtMask = */ false);
		const float CompositeIntensity = Metadata.Intensity
			* PostProcessSettings.BloomGaussianIntensity
			* 0.5f;
		const FVector3f FinalCompositeScale(
			Metadata.Tint.X * CompositeIntensity,
			Metadata.Tint.Y * CompositeIntensity,
			Metadata.Tint.Z * CompositeIntensity);

		const FExtractDownsampleTarget ExtractTarget = ComputeExtractDownsampleTarget(
			BaseDownsample,
			Inputs.SceneColor.Texture->Desc.Extent);
		const FScreenPassTextureViewport OutputViewport = GetDownscaledViewport(
			FScreenPassTextureViewport(Inputs.SceneColor),
			FIntPoint(ExtractTarget.TotalDownsample));
		if (OutputViewport.IsEmpty())
		{
			return false;
		}

		RDG_EVENT_SCOPE(
			GraphBuilder,
			"MobileSubpassBloom.CurrentFrame %dx%d in %dx%d",
			OutputViewport.Rect.Width(),
			OutputViewport.Rect.Height(),
			OutputViewport.Extent.X,
			OutputViewport.Extent.Y);

		FRDGTextureDesc BrightnessDesc = FRDGTextureDesc::Create2DArray(
			OutputViewport.Extent,
			PF_FloatR11G11B10,
			FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_UAV,
			NumViews);
		FRDGTextureRef Brightness = GraphBuilder.CreateTexture(
			BrightnessDesc,
			TEXT("MobileSubpassBloom.CurrentFrameBrightness"));

		const bool bUsableDepth = IsUsableCurrentFrameTexture(
			Inputs.SceneDepth,
			ExpectedDimension,
			NumViews);
		FSunCenterInfo Sun;
		int32 SunMarchMode = 0;
		FRDGTextureRef SkyMask = nullptr;
		if (bUsableDepth
			&& CVarFastBloomSunInPyramid.GetValueOnRenderThread() != 0
			&& RenderSettings.bSunMerge)
		{
			Sun = ComputeSunCenter(View, NumViews);
			if (Sun.bEnabled)
			{
				const int32 MaxMips = FMath::FloorLog2(
										  static_cast<uint32>(FMath::Max(OutputViewport.Extent.X, OutputViewport.Extent.Y)))
					+ 1;
				SunMarchMode = FMath::Clamp(
					CVarFastBloomSunMarchMode.GetValueOnRenderThread(), 0, 2);
				const uint8 NumMips = SunMarchMode == 2
					? static_cast<uint8>(FMath::Clamp(MaxMips, 1, 5))
					: 1;
				FRDGTextureDesc SkyMaskDesc = FRDGTextureDesc::Create2DArray(
					OutputViewport.Extent,
					PF_R16F,
					FClearValueBinding::Black,
					TexCreate_ShaderResource | TexCreate_UAV,
					NumViews,
					NumMips);
				SkyMask = GraphBuilder.CreateTexture(
					SkyMaskDesc,
					TEXT("MobileSubpassBloom.CurrentFrameSkyMaskPyramid"));
			}
		}

		FCurrentFrameBloomExtractCS::FParameters* ExtractParameters =
			GraphBuilder.AllocParameters<FCurrentFrameBloomExtractCS::FParameters>();
		ExtractParameters->CurrentFrameSceneColorTexture = Inputs.SceneColor.Texture;
		ExtractParameters->CurrentFrameSceneColorSampler =
			TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		ExtractParameters->CurrentFrameBrightnessOut = GraphBuilder.CreateUAV(Brightness);
		const FVector4f SceneColorUVScaleBias = MakeViewportUVScaleBias(Inputs.SceneColor);
		ExtractParameters->CurrentFrameSceneColorUVRects[0] = SceneColorUVScaleBias;
		ExtractParameters->CurrentFrameSceneColorUVRects[1] = SceneColorUVScaleBias;
		ExtractParameters->CurrentFrameOutputRect = FVector4f(
			static_cast<float>(OutputViewport.Rect.Min.X),
			static_cast<float>(OutputViewport.Rect.Min.Y),
			static_cast<float>(OutputViewport.Rect.Max.X),
			static_cast<float>(OutputViewport.Rect.Max.Y));
		ExtractParameters->CurrentFrameOutputExtent = FVector2f(
			static_cast<float>(OutputViewport.Extent.X),
			static_cast<float>(OutputViewport.Extent.Y));
		// Current-frame scene color is pre-exposed; scale the scene-referred
		// threshold into the same domain while keeping softness dimensionless.
		ExtractParameters->CurrentFrameBloomThreshold =
			ResolveBloomThreshold(View) * Inputs.PreExposure;
		ExtractParameters->CurrentFrameBloomSoftness = BloomSoftKneeWidth;
		if (SkyMask != nullptr)
		{
			ExtractParameters->CurrentFrameSceneDepthTexture = Inputs.SceneDepth.Texture;
			ExtractParameters->CurrentFrameSceneDepthSampler =
				TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			ExtractParameters->CurrentFrameSkyMaskOut = GraphBuilder.CreateUAV(
				FRDGTextureUAVDesc(SkyMask, 0));
			const FVector4f SceneDepthUVScaleBias = MakeViewportUVScaleBias(Inputs.SceneDepth);
			ExtractParameters->CurrentFrameSceneDepthUVRects[0] = SceneDepthUVScaleBias;
			ExtractParameters->CurrentFrameSceneDepthUVRects[1] = SceneDepthUVScaleBias;
			ExtractParameters->CurrentFrameSkyInvDeviceZToWorldZTransform =
				FVector4f(View.InvDeviceZToWorldZTransform);
			const float SkyStart = RenderSettings.SunSkyStartCm;
			const float SkyEnd = FMath::Max(RenderSettings.SunSkyEndCm, SkyStart + 1.0f);
			const float SkyScale = 1.0f / (SkyEnd - SkyStart);
			ExtractParameters->CurrentFrameSkyScaleBias = FVector2f(SkyScale, -SkyStart * SkyScale);
		}

		FCurrentFrameBloomExtractCS::FPermutationDomain ExtractPermutation;
		ExtractPermutation.Set<FCurrentFrameBloomExtractCS::FWriteSkyMaskDim>(SkyMask != nullptr);
		TShaderMapRef<FCurrentFrameBloomExtractCS> ExtractShader(
			GetGlobalShaderMap(View.GetFeatureLevel()),
			ExtractPermutation);
		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("MobileSubpassBloom.CurrentFrameExtract"),
			ExtractShader,
			ExtractParameters,
			FComputeShaderUtils::GetGroupCount(
				FIntVector(OutputViewport.Extent.X, OutputViewport.Extent.Y, NumViews),
				FIntVector(8, 8, 1)));

		FRDGTextureRef PyramidSource = Brightness;
		if (SkyMask != nullptr)
		{
			GenerateSkyMaskMips_RenderThread(GraphBuilder, View.GetFeatureLevel(), SkyMask);
			PyramidSource = InjectSun_RenderThread(
				GraphBuilder,
				View,
				Brightness,
				SkyMask,
				Sun,
				SunMarchMode,
				Inputs.PreExposure);
		}

		FRDGTextureRef Blurred = BuildDualFilterPyramid_RenderThread(
			GraphBuilder,
			View.GetFeatureLevel(),
			PyramidSource,
			Inputs.SceneColor.Texture->Desc.Extent,
			Inputs.SceneColor.ViewRect.Size(),
			ResolveFastBloomPyramidDepth(),
			PostProcessSettings,
			FinalCompositeScale);
		FRDGTextureRef BloomOutputTexture = Blurred;
		if (!bMobileMultiView)
		{
			FRDGTextureDesc MonoDesc = FRDGTextureDesc::Create2D(
				OutputViewport.Extent,
				PF_FloatR11G11B10,
				FClearValueBinding::Black,
				TexCreate_ShaderResource);
			BloomOutputTexture = GraphBuilder.CreateTexture(
				MonoDesc,
				TEXT("MobileSubpassBloom.CurrentFrameMono"));

			// Vulkan represents both resources as 2D images; copy layer 0 from the
			// working array into the mono tonemapper input without a shader dispatch.
			FRHICopyTextureInfo CopyInfo;
			CopyInfo.SourceSliceIndex = 0;
			CopyInfo.DestSliceIndex = 0;
			CopyInfo.NumSlices = 1;
			AddCopyTexturePass(GraphBuilder, Blurred, BloomOutputTexture, CopyInfo);
		}

		OutBloom.Bloom = FScreenPassTexture(BloomOutputTexture, OutputViewport.Rect);
		return true;
	}

	void FMobileSubpassBloom::ProvideMobileSubpassPostProcessInputs(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		EMobileSubpassPostProcessSlot Slot,
		FMobileSubpassPostProcessInputs& Inout)
	{
		if (Slot != EMobileSubpassPostProcessSlot::Bloom
			|| !IsExecutionEnabled()
			|| GetPyramidDownsampleFactor() == 0)
		{
			return;
		}
		// Ask the renderer to preserve scene depth only for the next frame's optional
		// inline sun mask. Rotation-only history bloom never requires this texture.
		Inout.bNeedsSceneDepthHistory |= RequiresSceneDepth_RenderThread(View);

		const int32 ViewIdx = GetViewStateIndex(View);
		FPerViewState& State = ViewStates[ViewIdx];
		if (State.CurrentBloom == nullptr)
		{
			return;
		}

		Inout.BloomTexture = State.CurrentBloom;
		const FResolvedBloomCompositeMetadata Metadata = ResolveBloomCompositeMetadata(
			GraphBuilder,
			View,
			RenderSettings,
			/* bResolveDirtMask = */ true);
		Inout.BloomIntensity = Metadata.Intensity;
		// Per-mip bloom tint is already applied in the up chain; applying it here would double-tint.
		Inout.BloomTint = Metadata.Tint;
		Inout.DirtMaskTexture = Metadata.DirtMaskTexture;
		Inout.DirtMaskTint = Metadata.DirtMaskTint;
	}
} // namespace OculusXR

#endif // WITH_OCULUS_BRANCH
