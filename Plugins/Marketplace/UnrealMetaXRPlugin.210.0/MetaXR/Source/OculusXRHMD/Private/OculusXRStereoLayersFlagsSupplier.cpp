// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#include "OculusXRStereoLayersFlagsSupplier.h"
#include "IStereoLayers.h"

namespace
{
	// `GetOvrpFlag()` is exported, so these must keep the exact values callers already receive.
	constexpr uint32 kLayerFlagBicubicFiltering = 1u << 14;
	constexpr uint32 kLayerSubmitFlagExpensiveSuperSample = 1u << 8;
	constexpr uint32 kLayerSubmitFlagEfficientSuperSample = 1u << 12;
	constexpr uint32 kLayerSubmitFlagEfficientSharpen = 1u << 13;
	constexpr uint32 kLayerSubmitFlagQualitySharpen = 1u << 16;
	constexpr uint32 kLayerSubmitFlagAutoLayerFilter = 1u << 18;
} // namespace

TSharedPtr<FOculusXRStereoLayersFlagsSupplier> FOculusXRStereoLayersFlagsSupplier::Instance = NULL;

TSharedPtr<FOculusXRStereoLayersFlagsSupplier> FOculusXRStereoLayersFlagsSupplier::Get()
{
	if (!Instance.IsValid())
	{
		Instance = MakeShared<FOculusXRStereoLayersFlagsSupplier>();
	}

	return Instance;
}

FOculusXRStereoLayersFlagsSupplier::FOculusXRStereoLayersFlagsSupplier()
{
#if !UE_VERSION_OLDER_THAN(5, 4, 0)
	uint32 Value = IStereoLayers::ELayerFlags::LAYER_FLAG_MAX_VALUE << 1;
	UnrealFlagValOvrpFlagValMap.Add(Value, kLayerFlagBicubicFiltering);
	SupportedFilters.Add(FName("Bicubic Filtering"));

	Value = Value << 1;
	UnrealFlagValOvrpFlagValMap.Add(Value, kLayerSubmitFlagAutoLayerFilter);
	SupportedFilters.Add(FName("Auto Filtering"));

	Value = Value << 1;
	UnrealFlagValOvrpFlagValMap.Add(Value, kLayerSubmitFlagEfficientSuperSample);
	SupportedFilters.Add(FName("Normal SuperSampling"));

	Value = Value << 1;
	UnrealFlagValOvrpFlagValMap.Add(Value, kLayerSubmitFlagExpensiveSuperSample);
	SupportedFilters.Add(FName("Quality SuperSampling"));

	Value = Value << 1;
	UnrealFlagValOvrpFlagValMap.Add(Value, kLayerSubmitFlagEfficientSharpen);
	SupportedFilters.Add(FName("Normal Sharpening"));

	Value = Value << 1;
	UnrealFlagValOvrpFlagValMap.Add(Value, kLayerSubmitFlagQualitySharpen);
	SupportedFilters.Add(FName("Quality Sharpening"));
#endif // !UE_VERSION_OLDER_THAN(5, 4, 0)
}

int FOculusXRStereoLayersFlagsSupplier::GetOvrpFlag(uint32 DescFlags, bool bMQSR)
{
	int LayerSubmitFlags = 0;
#if !UE_VERSION_OLDER_THAN(5, 4, 0)
	for (auto& FlagPair : UnrealFlagValOvrpFlagValMap)
	{
		if (bMQSR && FlagPair.Value == kLayerFlagBicubicFiltering)
		{
			continue;
		}
		else if (!bMQSR && FlagPair.Value != kLayerFlagBicubicFiltering)
		{
			continue;
		}

		if (DescFlags & FlagPair.Key)
		{
			LayerSubmitFlags |= FlagPair.Value;
		}
	}

	if (bMQSR)
	{ // validate if autofilter conflicts with supersampling and sharpening
		bool bAutoFiltering = LayerSubmitFlags & kLayerSubmitFlagAutoLayerFilter;
		bool bSuperSamplingType = ((LayerSubmitFlags & kLayerSubmitFlagEfficientSuperSample) || (LayerSubmitFlags & kLayerSubmitFlagExpensiveSuperSample));
		bool bSSharpenType = ((LayerSubmitFlags & kLayerSubmitFlagEfficientSharpen) || (LayerSubmitFlags & kLayerSubmitFlagQualitySharpen));

		if (!bAutoFiltering && bSuperSamplingType && bSSharpenType)
		{
			UE_LOG(LogTemp, Error, TEXT("XR sharpening and supersampling cannot be enabled simultaneously.\n Either enable autofiltering or disable one of the options."));
			return 0;
		}
	}
#endif // !UE_VERSION_OLDER_THAN(5, 4, 0)

	return LayerSubmitFlags;
}
