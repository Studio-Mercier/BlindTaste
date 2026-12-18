#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "HandGrabComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHandGrab, UPrimitiveComponent*, Component);

/**
 * Controller-free grabbing from OpenXR hand tracking.
 * Pinch (thumb tip + index tip) or fist grabs the nearest primitive whose actor has the GrabTag.
 * Add one per hand to the pawn.
 */
UCLASS(ClassGroup = (XR), meta = (BlueprintSpawnableComponent))
class BLINDTASTE_API UHandGrabComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHandGrabComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	EControllerHand Hand = EControllerHand::Right;

	/** Actors need this tag to be grabbable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	FName GrabTag = TEXT("Grabbable");

	/** Search radius around the grab point (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	float GrabRadius = 6.f;

	/** Thumb-index tip distance (cm) under which a pinch starts / above which it ends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	float PinchStartDistance = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	float PinchReleaseDistance = 4.0f;

	/** Average middle/ring/little tip-to-palm distance (cm) under which the hand counts as a fist. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	float FistStartDistance = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	float FistReleaseDistance = 7.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HandGrab")
	bool bDrawDebug = false;

	UPROPERTY(BlueprintAssignable, Category = "HandGrab")
	FOnHandGrab OnGrab;

	UPROPERTY(BlueprintAssignable, Category = "HandGrab")
	FOnHandGrab OnRelease;

	UFUNCTION(BlueprintPure, Category = "HandGrab")
	UPrimitiveComponent* GetHeldComponent() const { return Held.Get(); }

	UFUNCTION(BlueprintPure, Category = "HandGrab")
	bool IsHandGrabbing() const { return bGrabbing; }

	UFUNCTION(BlueprintCallable, Category = "HandGrab")
	void Release();

private:
	void TryGrab(const FVector& GrabPoint, const FTransform& HandTransform);

	TWeakObjectPtr<UPrimitiveComponent> Held;
	FTransform HeldOffset;
	bool bHeldWasSimulating = false;
	bool bGrabbing = false;
	FVector LastHeldLocation = FVector::ZeroVector;
	FVector HeldVelocity = FVector::ZeroVector;
};