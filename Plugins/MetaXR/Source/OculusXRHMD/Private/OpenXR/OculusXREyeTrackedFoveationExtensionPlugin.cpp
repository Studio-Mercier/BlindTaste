// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "OculusXREyeTrackedFoveationExtensionPlugin.h"

#include "Async/Async.h"
#include "IOpenXRHMDModule.h"
#include "OculusXRDelegates.h"
#include "OculusXRFunctionLibrary.h"
#include "OculusXRHMDRuntimeSettings.h"
#include "OculusXROpenXRUtilities.h"
#include "OculusXRXRFunctions.h"
#include "DynamicRHI.h"
#include "RHICommandList.h"
#include "SceneView.h"
#include "StereoRendering.h"
#include "UnrealClient.h"

#ifdef WITH_OCULUS_BRANCH

#include "IVulkanDynamicRHI.h"

#if PLATFORM_ANDROID
#include "AndroidPermissionCallbackProxy.h"
#include "AndroidPermissionFunctionLibrary.h"
#endif // PLATFORM_ANDROID

DEFINE_LOG_CATEGORY(LogOculusEyeTrackedFoveationExtensionPlugin);

namespace OculusXR
{
	namespace // anonymous
	{
		// When the runtime is not in tile offset mode for ETFR, it zeroes the offsets and modifies
		// the FDM pattern directly.
		bool IsFDMOffsetSupported()
		{
			return GRHISupportsVariableRateShadingImageOffsets && RHIGetInterfaceType() == ERHIInterfaceType::Vulkan;
		}

		void SetFDMOffsets(const FVector2f GazePoint[XR_FOVEATION_CENTER_SIZE_META], FIntPoint FramebufferSize)
		{
			GetIVulkanDynamicRHI()->RHISetFDMOffsets(GazePoint, FramebufferSize);
		}
	} // namespace

	FEyeTrackedFoveationExtensionPlugin::FEyeTrackedFoveationExtensionPlugin()
		: Session(XR_NULL_HANDLE)
		, FoveatedRenderingMethod(EOculusXRFoveatedRenderingMethod::FixedFoveatedRendering)
		, RequestedFoveatedRenderingMethod(EOculusXRFoveatedRenderingMethod::FixedFoveatedRendering)
		, bExtensionEnabled(false)
		, bSystemSupportsEyeTrackedFoveation(false)
		, bPermissionRequestPending(false)
		, bProfileEyeTracked(false)
		, bGazeOffsetsApplied(false)
		, Profile(XR_NULL_HANDLE)
		, ProfileSession(XR_NULL_HANDLE)
		, ProfileLevel(XR_FOVEATION_LEVEL_NONE_FB)
		, ProfileDynamic(XR_FOVEATION_DYNAMIC_DISABLED_FB)
		, ProfileVerticalOffset(0.0f)
		, bGazeValid_RHIThread(false)
	{
	}

	bool FEyeTrackedFoveationExtensionPlugin::GetOptionalExtensions(TArray<const ANSICHAR*>& OutExtensions)
	{
		// UOculusXRHMDRuntimeSettings is not available yet when the instance is created.
		bool bSupportEyeTrackedFoveatedRendering = false;
		GConfig->GetBool(TEXT("/Script/OculusXRHMD.OculusXRHMDRuntimeSettings"), TEXT("bSupportEyeTrackedFoveatedRendering"), bSupportEyeTrackedFoveatedRendering, GEngineIni);

		if (bSupportEyeTrackedFoveatedRendering)
		{
			OutExtensions.Add(XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME);
		}
		return true;
	}

	const void* FEyeTrackedFoveationExtensionPlugin::OnCreateInstance(IOpenXRHMDModule* InModule, const void* InNext)
	{
		bExtensionEnabled = InModule != nullptr && InModule->IsExtensionEnabled(XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME);
		return InNext;
	}

	void FEyeTrackedFoveationExtensionPlugin::PostGetSystem(XrInstance InInstance, XrSystemId InSystem)
	{
		if (!bExtensionEnabled)
		{
			return;
		}

		XrSystemFoveationEyeTrackedPropertiesMETA FoveationProperties{ XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META };
		XrSystemProperties SystemProperties{ XR_TYPE_SYSTEM_PROPERTIES, &FoveationProperties };
		if (ENSURE_XRCMD(xrGetSystemProperties(InInstance, InSystem, &SystemProperties)))
		{
			bSystemSupportsEyeTrackedFoveation = FoveationProperties.supportsFoveationEyeTracked == XR_TRUE;
		}
	}

	void FEyeTrackedFoveationExtensionPlugin::PostCreateSession(XrSession InSession)
	{
		Session = InSession;

		if (IsEyeTrackedFoveationSupported())
		{
			SetFoveatedRenderingMethod(GetDefault<UOculusXRHMDRuntimeSettings>()->FoveatedRenderingMethod);
		}
	}

	void FEyeTrackedFoveationExtensionPlugin::OnDestroySession(XrSession InSession)
	{
		// Must run before Session is cleared; DestroyProfile checks the handle against it.
		DestroyProfile();
		Session = XR_NULL_HANDLE;
	}

	bool FEyeTrackedFoveationExtensionPlugin::IsEyeTrackedFoveationSupported() const
	{
		return bSystemSupportsEyeTrackedFoveation;
	}

	bool FEyeTrackedFoveationExtensionPlugin::IsEyeTrackedFoveationActive() const
	{
		return bSystemSupportsEyeTrackedFoveation && FoveatedRenderingMethod.load() == EOculusXRFoveatedRenderingMethod::EyeTrackedFoveatedRendering;
	}

	EOculusXRFoveatedRenderingMethod FEyeTrackedFoveationExtensionPlugin::GetFoveatedRenderingMethod() const
	{
		return FoveatedRenderingMethod.load();
	}

	void FEyeTrackedFoveationExtensionPlugin::SetFoveatedRenderingMethod(EOculusXRFoveatedRenderingMethod Method)
	{
		RequestedFoveatedRenderingMethod = Method;

		if (Method == EOculusXRFoveatedRenderingMethod::EyeTrackedFoveatedRendering)
		{
			if (!IsEyeTrackedFoveationSupported())
			{
				UE_LOG(LogOculusEyeTrackedFoveationExtensionPlugin, Warning, TEXT("Eye tracked foveated rendering is unavailable: the runtime does not support %hs. Using fixed foveated rendering instead."), XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME);
				Method = EOculusXRFoveatedRenderingMethod::FixedFoveatedRendering;
			}
			else if (!RequestEyeTrackingPermission())
			{
				return;
			}
		}

		FoveatedRenderingMethod = Method;
	}

	bool FEyeTrackedFoveationExtensionPlugin::RequestEyeTrackingPermission()
	{
#if PLATFORM_ANDROID
		static const FString EyeTrackingPermission(TEXT("com.oculus.permission.EYE_TRACKING"));

		if (!UAndroidPermissionFunctionLibrary::CheckPermission(EyeTrackingPermission))
		{
			// CheckPermission stays false until the user answers, so this is the only guard against
			// subscribing a second handler to the same result.
			if (bPermissionRequestPending)
			{
				return false;
			}
			bPermissionRequestPending = true;

			// The proxy is a singleton shared with every other permission request the app makes.
			UAndroidPermissionCallbackProxy* Proxy = UAndroidPermissionFunctionLibrary::AcquirePermissions({ EyeTrackingPermission });
			PermissionDelegateHandle = Proxy->OnPermissionsGrantedDelegate.AddLambda([this, Proxy](const TArray<FString>& Permissions, const TArray<bool>& GrantResults) {
				const int32 PermissionIndex = Permissions.Find(EyeTrackingPermission);
				if (PermissionIndex == INDEX_NONE)
				{
					return;
				}
				Proxy->OnPermissionsGrantedDelegate.Remove(PermissionDelegateHandle);
				bPermissionRequestPending = false;

				if (!GrantResults[PermissionIndex])
				{
					UE_LOG(LogOculusEyeTrackedFoveationExtensionPlugin, Log, TEXT("%s permission denied"), *EyeTrackingPermission);
					FallBackToFixedFoveation();
					return;
				}

				if (RequestedFoveatedRenderingMethod.load() != EOculusXRFoveatedRenderingMethod::EyeTrackedFoveatedRendering)
				{
					return;
				}

				FoveatedRenderingMethod = EOculusXRFoveatedRenderingMethod::EyeTrackedFoveatedRendering;
				FOculusEventDelegates::OculusEyeTrackingStateChanged.Broadcast(true);
			});
			return false;
		}
#endif // PLATFORM_ANDROID
		return true;
	}

	void FEyeTrackedFoveationExtensionPlugin::FallBackToFixedFoveation()
	{
		FoveatedRenderingMethod = EOculusXRFoveatedRenderingMethod::FixedFoveatedRendering;

		// An app that switched back to fixed picked its own level; do not overwrite it.
		const bool bRaiseLevel = RequestedFoveatedRenderingMethod.load() == EOculusXRFoveatedRenderingMethod::EyeTrackedFoveatedRendering;

		// Reachable from the RHI thread, and both of these are game thread only.
		AsyncTask(ENamedThreads::GameThread, [bRaiseLevel] {
			if (bRaiseLevel)
			{
				UOculusXRFunctionLibrary::SetFoveatedRenderingLevel(EOculusXRFoveatedRenderingLevel::High, true);
			}
			FOculusEventDelegates::OculusEyeTrackingStateChanged.Broadcast(false);
		});
	}

	XrFoveationProfileFB FEyeTrackedFoveationExtensionPlugin::GetCustomFoveationProfile(XrSession InSession)
	{
		const bool bEyeTracked = IsEyeTrackedFoveationActive();
		bProfileEyeTracked = bEyeTracked;

		if (!bEyeTracked || !xrCreateFoveationProfileFB.IsSet() || !xrDestroyFoveationProfileFB.IsSet())
		{
			DestroyProfile();
			return XR_NULL_HANDLE;
		}

		// The engine's profile is bypassed, so these must be honoured here or SetFoveatedRenderingLevel
		// would stop working as soon as eye tracked rendering came on.
		static const auto* LevelCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("xr.OpenXRFBFoveationLevel"));
		static const auto* DynamicCVar = IConsoleManager::Get().FindTConsoleVariableDataBool(TEXT("xr.OpenXRFBFoveationDynamic"));
		static const auto* VerticalOffsetCVar = IConsoleManager::Get().FindTConsoleVariableDataFloat(TEXT("xr.OpenXRFBFoveationVerticalOffset"));

		const XrFoveationLevelFB Level = static_cast<XrFoveationLevelFB>(FMath::Clamp(
			LevelCVar ? LevelCVar->GetValueOnAnyThread() : 0,
			XrFoveationLevelFB::XR_FOVEATION_LEVEL_NONE_FB,
			XrFoveationLevelFB::XR_FOVEATION_LEVEL_HIGH_FB));
		const XrFoveationDynamicFB Dynamic = (DynamicCVar && DynamicCVar->GetValueOnAnyThread())
			? XR_FOVEATION_DYNAMIC_LEVEL_ENABLED_FB
			: XR_FOVEATION_DYNAMIC_DISABLED_FB;
		// Vertical offset is in degrees, so it is not clamped to values above 0.
		const float VerticalOffset = VerticalOffsetCVar ? VerticalOffsetCVar->GetValueOnAnyThread() : 0.0f;

		if (Profile != XR_NULL_HANDLE && ProfileSession == InSession && ProfileLevel == Level && ProfileDynamic == Dynamic && ProfileVerticalOffset == VerticalOffset)
		{
			return Profile;
		}

		if (ProfileSession == InSession)
		{
			DestroyProfile();
		}
		else
		{
			Profile = XR_NULL_HANDLE;
		}

		XrFoveationEyeTrackedProfileCreateInfoMETA EyeTrackedInfo{ XR_TYPE_FOVEATION_EYE_TRACKED_PROFILE_CREATE_INFO_META };

		XrFoveationLevelProfileCreateInfoFB LevelInfo{ XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB };
		LevelInfo.next = &EyeTrackedInfo;
		LevelInfo.level = Level;
		LevelInfo.verticalOffset = VerticalOffset;
		LevelInfo.dynamic = Dynamic;

		XrFoveationProfileCreateInfoFB CreateInfo{ XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB };
		CreateInfo.next = &LevelInfo;

		if (!ENSURE_XRCMD(xrCreateFoveationProfileFB.GetValue()(InSession, &CreateInfo, &Profile)))
		{
			Profile = XR_NULL_HANDLE;
			return XR_NULL_HANDLE;
		}

		ProfileSession = InSession;
		ProfileLevel = Level;
		ProfileDynamic = Dynamic;
		ProfileVerticalOffset = VerticalOffset;
		return Profile;
	}

	void FEyeTrackedFoveationExtensionPlugin::DestroyProfile()
	{
		if (Profile == XR_NULL_HANDLE)
		{
			return;
		}

		// A profile whose session has already gone was reclaimed with it.
		if (ProfileSession == Session.load() && xrDestroyFoveationProfileFB.IsSet())
		{
			ENSURE_XRCMD(xrDestroyFoveationProfileFB.GetValue()(Profile));
		}
		Profile = XR_NULL_HANDLE;
	}

	void FEyeTrackedFoveationExtensionPlugin::PostRenderBasePassMobile_RenderThread(FRHICommandList& RHICmdList, FSceneView& InView)
	{
		if (!IsFDMOffsetSupported() || !IStereoRendering::IsStereoEyeView(InView))
		{
			return;
		}

		// One further pass once it turns off, to clear the offsets already applied.
		const bool bUseGaze = bProfileEyeTracked;
		if (!bUseGaze && !bGazeOffsetsApplied)
		{
			return;
		}
		bGazeOffsetsApplied = bUseGaze;

		// Texels of the colour swapchain, not of the view family's render target, which is the backbuffer.
		const FIntPoint FramebufferSize = InView.UnscaledViewRect.Size();
		// Consumed when the render pass ends, so they have to be written in command list order.
		RHICmdList.EnqueueLambda([this, bUseGaze, FramebufferSize](FRHICommandListBase&) {
			UpdateGazeOffsets_RHIThread(bUseGaze, FramebufferSize);
		});
	}

	void FEyeTrackedFoveationExtensionPlugin::UpdateGazeOffsets_RHIThread(bool bUseGaze, FIntPoint FramebufferSize)
	{
		SCOPED_NAMED_EVENT(UpdateGazeOffsets_RHIThread, FColor::Red);

		FVector2f GazePoint[XR_FOVEATION_CENTER_SIZE_META] = { FVector2f::ZeroVector, FVector2f::ZeroVector };

		const XrSession CurrentSession = Session.load();
		const bool bCanQueryGaze = xrGetFoveationEyeTrackedStateMETA.IsSet() && xrGetFoveationEyeTrackedStateMETA.GetValue() != nullptr;

		if (bUseGaze && bCanQueryGaze && CurrentSession != XR_NULL_HANDLE && IsEyeTrackedFoveationActive())
		{
			XrFoveationEyeTrackedStateMETA FoveationState{ XR_TYPE_FOVEATION_EYE_TRACKED_STATE_META };
			const XrResult Result = xrGetFoveationEyeTrackedStateMETA.GetValue()(CurrentSession, &FoveationState);
			if (XR_SUCCEEDED(Result))
			{
				const bool bGazeValid = (FoveationState.flags & XR_FOVEATION_EYE_TRACKED_STATE_VALID_BIT_META) != 0;
				if (bGazeValid)
				{
					for (int32 EyeIndex = 0; EyeIndex < XR_FOVEATION_CENTER_SIZE_META; ++EyeIndex)
					{
						GazePoint[EyeIndex] = FVector2f(FoveationState.foveationCenter[EyeIndex].x, FoveationState.foveationCenter[EyeIndex].y);
					}
				}

				if (bGazeValid != bGazeValid_RHIThread)
				{
					bGazeValid_RHIThread = bGazeValid;
					UE_LOG(LogOculusEyeTrackedFoveationExtensionPlugin, Log, TEXT("Eye tracked foveation gaze became %s"), bGazeValid ? TEXT("valid") : TEXT("invalid"));
				}

				UE_LOG(LogOculusEyeTrackedFoveationExtensionPlugin, VeryVerbose, TEXT("Gaze left %s right %s"), *GazePoint[0].ToString(), *GazePoint[1].ToString());
			}
			else
			{
				UE_LOG(LogOculusEyeTrackedFoveationExtensionPlugin, Warning, TEXT("xrGetFoveationEyeTrackedStateMETA failed with %s, falling back to fixed foveated rendering"), OpenXRResultToString(Result));
				FallBackToFixedFoveation();
			}
		}

		SetFDMOffsets(GazePoint, FramebufferSize);
	}

} // namespace OculusXR

#endif // WITH_OCULUS_BRANCH
