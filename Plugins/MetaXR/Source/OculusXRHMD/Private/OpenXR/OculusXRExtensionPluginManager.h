// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once
#include "CoreMinimal.h"
#include "OculusXREnvironmentDepthExtensionPlugin.h"
#include "OculusXRTilePropertiesHintExtensionPlugin.h"
#include "OculusXRCoreExtensionPlugin.h"
#include "OculusXRDebugUtilsExtensionPlugin.h"
#include "OculusXREyeTrackedFoveationExtensionPlugin.h"
#include "OculusXRGuardianExtensionPlugin.h"
#include "OculusXRLayerExtensionPlugin.h"
#include "OculusXRPerformanceExtensionPlugin.h"
#include "OculusXRSimulatorExtensionPlugin.h"
#include "OculusXRSpaceWarp.h"
#include "OculusXRTemporalAntiAliasing.h"
#include "OculusXRSystemInfoExtensionPlugin.h"
#include "OculusXRMultiPlayerStateExtensionPlugin.h"

namespace OculusXR
{

	class FExtensionPluginManager
	{
	public:
		FExtensionPluginManager();
		virtual ~FExtensionPluginManager();

		void StartupOpenXRPlugins();

		FPerformanceExtensionPlugin& GetPerformanceExtensionPlugin();
#ifdef WITH_OCULUS_BRANCH
		FEyeTrackedFoveationExtensionPlugin& GetEyeTrackedFoveationExtensionPlugin();
#endif
		FSystemInfoExtensionPlugin& GetSystemInfoExtensionPlugin();
		FGuardianExtensionPlugin& GetGuardianExtensionPlugin();
		FLayerExtensionPlugin& GetLayerExtensionPlugin();
		FDebugUtilsExtensionPlugin& GetDebugUtilsExtensionPlugin();
#ifdef WITH_OCULUS_BRANCH
		FEnvironmentDepthExtensionPlugin& GetEnvironmentDepthExtensionPlugin();
#endif
		FMultiPlayerStateExtensionPlugin& GetMultiPlayerStateExtensionPlugin();

	private:
		FCoreExtensionPlugin CoreExtensionPlugin;
		FPerformanceExtensionPlugin PerformanceExtensionPlugin;
#ifdef WITH_OCULUS_BRANCH
		FEyeTrackedFoveationExtensionPlugin EyeTrackedFoveationExtensionPlugin;
#endif
		FXRSimulatorExtensionPlugin XRSimulatorExtensionPlugin;
		FGuardianExtensionPlugin GuardianExtensionPlugin;
		FLayerExtensionPlugin LayerExtensionPlugin;
		FDebugUtilsExtensionPlugin DebugUtilsExtensionPlugin;
#ifdef WITH_OCULUS_BRANCH
		FEnvironmentDepthExtensionPlugin EnvironmentDepthExtensionPlugin;
		FTilePropertiesHintExtensionPlugin TilePropertiesHintExtensionPlugin;
#endif
#if (defined(WITH_OCULUS_BRANCH) || defined(WITH_OPENXR_BRANCH)) && UE_VERSION_OLDER_THAN(5, 7, 0)
		FSpaceWarpExtensionPlugin SpaceWarpExtensionPlugin;
#endif // defined(WITH_OCULUS_BRANCH)
		FMultiPlayerStateExtensionPlugin MultiPlayerStateExtensionPlugin;
#if !UE_VERSION_OLDER_THAN(5, 7, 0) && defined(WITH_OCULUS_BRANCH)
		FTemporalAntiAliasingExtensionPlugin TemporalAntiAliasingExtensionPlugin;
#endif

		FSystemInfoExtensionPlugin SystemInfoExtensionPlugin;
	};

} // namespace OculusXR
