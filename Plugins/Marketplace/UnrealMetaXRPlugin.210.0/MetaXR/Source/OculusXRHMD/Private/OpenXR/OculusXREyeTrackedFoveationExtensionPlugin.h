// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once
#include "CoreMinimal.h"
#include "OculusXRHMDTypes.h"
#include "OpenXR/IOculusXRExtensionPlugin.h"

#include <atomic>

// GetCustomFoveationProfile only exists on the Meta engine fork, so this is fork only until it is upstreamed.
#ifdef WITH_OCULUS_BRANCH

DECLARE_LOG_CATEGORY_EXTERN(LogOculusEyeTrackedFoveationExtensionPlugin, Log, All);

namespace OculusXR
{
	class FEyeTrackedFoveationExtensionPlugin : public IOculusXRExtensionPlugin
	{
	public:
		FEyeTrackedFoveationExtensionPlugin();

		// IOpenXRExtensionPlugin
		virtual bool GetOptionalExtensions(TArray<const ANSICHAR*>& OutExtensions) override;
		virtual const void* OnCreateInstance(class IOpenXRHMDModule* InModule, const void* InNext) override;
		virtual void PostGetSystem(XrInstance InInstance, XrSystemId InSystem) override;
		virtual void PostCreateSession(XrSession InSession) override;
		virtual void OnDestroySession(XrSession InSession) override;
		virtual void PostRenderBasePassMobile_RenderThread(FRHICommandList& RHICmdList, FSceneView& InView) override;
		virtual XrFoveationProfileFB GetCustomFoveationProfile(XrSession InSession) override;

		bool IsEyeTrackedFoveationSupported() const;
		EOculusXRFoveatedRenderingMethod GetFoveatedRenderingMethod() const;
		void SetFoveatedRenderingMethod(EOculusXRFoveatedRenderingMethod Method);

	private:
		bool IsEyeTrackedFoveationActive() const;
		bool RequestEyeTrackingPermission();
		void FallBackToFixedFoveation();
		void DestroyProfile();
		void UpdateGazeOffsets_RHIThread(bool bUseGaze, FIntPoint FramebufferSize);

		std::atomic<XrSession> Session;
		std::atomic<EOculusXRFoveatedRenderingMethod> FoveatedRenderingMethod;
		// What the app last asked for, which is not yet in effect while a permission dialog is up.
		std::atomic<EOculusXRFoveatedRenderingMethod> RequestedFoveatedRenderingMethod;
		bool bExtensionEnabled;
		bool bSystemSupportsEyeTrackedFoveation;

		// Game thread only, which is also where the permission proxy broadcasts its result.
		bool bPermissionRequestPending;
		FDelegateHandle PermissionDelegateHandle;

		// Render thread, plus OnDestroySession on the game thread, which FlushRenderingCommands has drained.
		bool bProfileEyeTracked;
		bool bGazeOffsetsApplied;
		XrFoveationProfileFB Profile;
		XrSession ProfileSession;
		XrFoveationLevelFB ProfileLevel;
		XrFoveationDynamicFB ProfileDynamic;
		float ProfileVerticalOffset;

		bool bGazeValid_RHIThread;
	};

} // namespace OculusXR

#endif // WITH_OCULUS_BRANCH
