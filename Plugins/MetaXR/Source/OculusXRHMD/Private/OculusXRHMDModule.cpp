// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#include "OculusXRHMDModule.h"
#include "OculusXRFunctionLibrary.h"
#include "OculusXRHMDRuntimeSettings.h"
#include "OculusXRStereoLayersFlagsSupplier.h"
#ifdef WITH_OCULUS_BRANCH
#include "MobileSubpassBloom.h"
#endif
#include "Containers/StringConv.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#if PLATFORM_ANDROID
#include "Android/AndroidApplication.h"
#include "Android/AndroidPlatformMisc.h"
#include "Android/AndroidJNI.h"
#endif
#include "Interfaces/IPluginManager.h"
#include "ShaderCore.h"
#if PLATFORM_WINDOWS
#include "OculusXRSimulator.h"
#endif

const FName IOculusXRHMDModule::NAME_OculusXRHMD(TEXT("OculusXRHMD"));

#if PLATFORM_ANDROID
extern bool AndroidThunkCpp_IsOculusMobileApplication();

jmethodID AndroidThunkJava_LaunchQuestSystemUXURL;

DECLARE_DELEGATE_OneParam(FAndroidLaunchURLDelegate, const FString&);
extern CORE_API FAndroidLaunchURLDelegate OnAndroidLaunchURL;

static FAndroidLaunchURLDelegate OriginalOnAndroidLaunchURL;

// Allow LaunchURL to launch systemux:// intents
// see https://developers.meta.com/horizon/documentation/unreal/ps-system-deep-linking/
static void InterceptLaunchURL(const FString& URL)
{
	static const TCHAR* Prefix = TEXT("systemux://");
	static const size_t PrefixLen = FCString::Strlen(Prefix);
	if (URL.StartsWith(Prefix))
	{
		// Split into an Intent and a URI.
		// For example, systemux://store/item/[id] would be split into
		//     Intent = systemux://store
		//     URI = /item/[id]
		FString Intent = URL;
		FString URI;
		FStringView Payload = MakeStringView(Intent).RightChop(PrefixLen);
		int32 UriStartInPayload = 0;
		if (Payload.FindChar('/', UriStartInPayload))
		{
			URI = Payload.RightChop(UriStartInPayload);
			Intent.LeftInline(PrefixLen + UriStartInPayload);
		}

		if (JNIEnv* Env = FAndroidApplication::GetJavaEnv())
		{
			UE_LOG(LogHMD, Display, TEXT("OculusXR: Launching systemux intent \"%s\" with URI \"%s\""), *Intent, *URI);

			auto Arg0 = FJavaHelper::ToJavaString(Env, Intent);
			auto Arg1 = FJavaHelper::ToJavaString(Env, URI);
			if (FJavaWrapper::CallBooleanMethod(Env, FJavaWrapper::GameActivityThis, AndroidThunkJava_LaunchQuestSystemUXURL, *Arg0, *Arg1))
			{
				// Successfully launched, don't fall through to the original implementation
				return;
			}
		}
	}

	// Fall through to the original implementation
	OriginalOnAndroidLaunchURL.ExecuteIfBound(URL);
}
#endif

//-------------------------------------------------------------------------------------------------
// FOculusXRHMDModule
//-------------------------------------------------------------------------------------------------

FOculusXRHMDModule::FOculusXRHMDModule()
{
}

void FOculusXRHMDModule::StartupModule()
{
	// Deliberately skip IHeadMountedDisplayModule::StartupModule(): this module supplies the OpenXR
	// extension plugins rather than an XR device, and registering it would put it in the running to
	// become the active HMD instead of Epic's OpenXR module.

	FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("OculusXR"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/OculusXR"), PluginShaderDir);
#ifdef WITH_OCULUS_BRANCH
	// Active components cannot predate this module, so only future cleanup matters.
	OculusXR::InitializeMobileSubpassBloomComponentRegistry_GameThread();
#endif // WITH_OCULUS_BRANCH

#if !UE_VERSION_OLDER_THAN(5, 4, 0)
	auto StereoLayersFlagsSupplier = FOculusXRStereoLayersFlagsSupplier::Get();
	if (StereoLayersFlagsSupplier.IsValid())
	{
		IModularFeatures::Get().RegisterModularFeature(IStereoLayersFlagsSupplier::GetModularFeatureName(), StereoLayersFlagsSupplier.Get());
		TArray<IStereoLayersFlagsSupplier*> FlagsSuppliers = IModularFeatures::Get().GetModularFeatureImplementations<IStereoLayersFlagsSupplier>(IStereoLayersFlagsSupplier::GetModularFeatureName());
		if (FlagsSuppliers.Num() > 1)
		{
			UE_LOG(LogHMD, Log, TEXT("OculusXR Stereo Layer Filters CANNOT be used with layer filters!"));
			IModularFeatures::Get().UnregisterModularFeature(IStereoLayersFlagsSupplier::GetModularFeatureName(), StereoLayersFlagsSupplier.Get());
		}
	}
#endif // !UE_VERSION_OLDER_THAN(5, 4, 0)

	ExtensionPluginManager.StartupOpenXRPlugins();

	static const auto OpenXRAcquireModeCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("xr.OpenXRAcquireMode"));
	if (OpenXRAcquireModeCVar)
	{
		// Override the swapchain acquire mode. 1 = Acquire on any thread, 2 = Only acquire on RHI thread
		// All platforms require this for openxr to enable:
		// 	Proper target selection for stereolayer copying
		// 	Proper target selection for depth
		const int32_t AcquireOnAnyThread = 1;
		OpenXRAcquireModeCVar->Set(AcquireOnAnyThread);
	}

#if PLATFORM_ANDROID
	if (AndroidThunkCpp_IsOculusMobileApplication())
	{
		if (JNIEnv* Env = FAndroidApplication::GetJavaEnv())
		{
			AndroidThunkJava_LaunchQuestSystemUXURL = FJavaWrapper::FindMethod(Env, FJavaWrapper::GameActivityClassID, "AndroidThunkJava_LaunchQuestSystemUXURL", "(Ljava/lang/String;Ljava/lang/String;)Z", true);
			OriginalOnAndroidLaunchURL = OnAndroidLaunchURL;
			OnAndroidLaunchURL = FAndroidLaunchURLDelegate::CreateStatic(&InterceptLaunchURL);
		}
	}
#endif
}

void FOculusXRHMDModule::ShutdownModule()
{
#ifdef WITH_OCULUS_BRANCH
	OculusXR::ShutdownMobileSubpassBloomComponentRegistry_GameThread();
#endif // WITH_OCULUS_BRANCH

#if !UE_VERSION_OLDER_THAN(5, 4, 0)
	auto StereoLayersFlagsSupplier = FOculusXRStereoLayersFlagsSupplier::Get();
	if (StereoLayersFlagsSupplier.IsValid())
	{
		IModularFeatures::Get().UnregisterModularFeature(IStereoLayersFlagsSupplier::GetModularFeatureName(), StereoLayersFlagsSupplier.Get());
	}
#endif // !UE_VERSION_OLDER_THAN(5, 4, 0)
	UOculusXRFunctionLibrary::ShutdownXRFunctionLibrary();
}

OculusXR::FExtensionPluginManager& FOculusXRHMDModule::GetExtensionPluginManager()
{
	return ExtensionPluginManager;
}

FString FOculusXRHMDModule::GetModuleKeyName() const
{
	return NAME_OculusXRHMD.ToString();
}

void FOculusXRHMDModule::GetModuleAliases(TArray<FString>& AliasesOut) const
{
	// Pre-OculusXR rename (5.0.3 v44)
	AliasesOut.Add(TEXT("OculusHMD"));
}

TSharedPtr<class IXRTrackingSystem, ESPMode::ThreadSafe> FOculusXRHMDModule::CreateTrackingSystem()
{
	return nullptr;
}

FString FOculusXRHMDModule::GetDeviceSystemName()
{
	return FString();
}

bool FOculusXRHMDModule::IsStandaloneStereoOnlyDevice()
{
#if PLATFORM_ANDROID
	return FAndroidMisc::GetDeviceMake() == FString("Oculus");
#else
	return false;
#endif
}

bool FOculusXRHMDModule::IsSimulatorActivated()
{
#if PLATFORM_WINDOWS
	return FMetaXRSimulator::Get().IsSimulatorActivated();
#else
	return false;
#endif
}

bool FOculusXRHMDModule::IsSimulatorInstalled()
{
#if PLATFORM_WINDOWS
	return FMetaXRSimulator::Get().IsSimulatorInstalled();
#else
	return false;
#endif
}

void FOculusXRHMDModule::ToggleOpenXRRuntime()
{
#if PLATFORM_WINDOWS
	FMetaXRSimulator::Get().ToggleOpenXRRuntime();
#endif
}

IMPLEMENT_MODULE(FOculusXRHMDModule, OculusXRHMD)
