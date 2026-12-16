// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "Components/ActorComponent.h"

#include "MobileSubpassBloomComponent.generated.h"

class ISceneViewExtension;
class UWorld;

/**
 * Actor component that drives Meta's Mobile Subpass Bloom post-process effect on Quest headsets.
 * Adding this component to an actor enables a single-pass, tile-friendly bloom that runs inside the
 * mobile forward renderer's tonemap subpass, avoiding the extra full-screen passes and bandwidth
 * cost of the default bloom. It also exposes an optional sun-merge term that
 * blends a bright sun halo into the bloom. Only one active component drives the effect at a time.
 * Requires the Meta fork of Unreal Engine, which supplies the tonemap subpass the effect renders
 * inside; on a stock engine the component still resolves but refuses to activate and logs why.
 * See the Unreal on Meta Quest documentation for setup and tuning guidance:
 * https://developers.meta.com/horizon/documentation/unreal/
 */
UCLASS(ClassGroup = OculusXRHMD, meta = (BlueprintSpawnableComponent))
class OCULUSXRHMD_API UMobileSubpassBloomComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMobileSubpassBloomComponent();

	/** Registers the bloom scene-view extension and begins driving the mobile subpass bloom effect. */
	virtual void Activate(bool bReset = false) override;

	/** Stops driving the effect and unregisters the scene-view extension. */
	virtual void Deactivate() override;

	/** Linear multiplier applied to the overall bloom contribution; 1.0 is the default and higher values brighten the glow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Bloom", meta = (ClampMin = "0.0"))
	float IntensityScale = 1.0f;

	/** Per-channel color tint multiplied into the composited bloom, letting you warm or cool the glow. Defaults to white (no tint). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Bloom")
	FLinearColor TintScale = FLinearColor::White;

	/** When true, blends an additional sun halo into the bloom using the Sun parameters below. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun")
	bool bSunMerge = true;

	/** Brightness multiplier for the merged sun halo; only used when Sun Merge is enabled, with higher values producing a stronger glow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun", meta = (ClampMin = "0.0"))
	float SunIntensity = 4.0f;

	/** Distance in centimeters at which the sun-merge term begins to fade in, measured along scene view depth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float SunSkyStartCm = 3000.0f;

	/** Distance in centimeters at which the sun-merge term reaches full strength; should be greater than the start distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float SunSkyEndCm = 8000.0f;

	/** Relative weight of the wide sun halo versus the tight sun core when compositing the merged sun contribution. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun", meta = (ClampMin = "0.0"))
	float SunHaloWeight = 0.5f;

	/** Controls how tightly the sun core is concentrated; larger values make the core smaller and visually sharper. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun", meta = (ClampMin = "0.0"))
	float SunCoreTightness = 350.0f;

	/** Exponent controlling how quickly the sun halo falls off with distance from the sun core. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite,
		Category = "Mobile Subpass Bloom|Sun", meta = (ClampMin = "0.0"))
	float SunHaloFalloff = 6.0f;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

private:
	bool RegisterComponentWorld();
	void UnregisterComponentWorld();
	void ReleaseActiveOwner();
	void WarnApparatusDisabledOnce();

	TSharedPtr<ISceneViewExtension, ESPMode::ThreadSafe> ViewExtension;
	TWeakObjectPtr<UWorld> RegisteredWorld;
	uint64 ActivationOwnerId = 0;
	bool bWarnedApparatusDisabled = false;
};
