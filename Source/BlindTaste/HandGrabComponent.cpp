#include "HandGrabComponent.h"

#include "HeadMountedDisplayFunctionLibrary.h"
#include "HeadMountedDisplayTypes.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Components/PrimitiveComponent.h"
#include "DrawDebugHelpers.h"
#include "HeadMountedDisplayFunctionLibrary.h"

UHandGrabComponent::UHandGrabComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

static FVector Key(const FXRHandTrackingState& S, EHandKeypoint K)
{
	return S.HandKeyLocations[static_cast<int32>(K)];
}

void UHandGrabComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	FXRHandTrackingState State;
	UHeadMountedDisplayFunctionLibrary::GetHandTrackingState(this, EXRSpaceType::UnrealWorldSpace, Hand, State);

	if (!State.bValid || State.HandKeyLocations.Num() < EHandKeypointCount || State.HandKeyRotations.Num() < EHandKeypointCount)
	{
		// Lost tracking: drop whatever we hold.
		Release();
		bGrabbing = false;
		return;
	}

	const FVector Palm = Key(State, EHandKeypoint::Palm);
	const FVector ThumbTip = Key(State, EHandKeypoint::ThumbTip);
	const FVector IndexTip = Key(State, EHandKeypoint::IndexTip);
	const FTransform HandTransform(State.HandKeyRotations[static_cast<int32>(EHandKeypoint::Palm)], Palm);

	const float PinchDist = FVector::Dist(ThumbTip, IndexTip);
	const float CurlDist = (FVector::Dist(Key(State, EHandKeypoint::MiddleTip), Palm)
		+ FVector::Dist(Key(State, EHandKeypoint::RingTip), Palm)
		+ FVector::Dist(Key(State, EHandKeypoint::LittleTip), Palm)) / 3.f;

	// Hysteresis so the grab doesn't flicker on the threshold.
	const bool bPinch = PinchDist < (bGrabbing ? PinchReleaseDistance : PinchStartDistance);
	const bool bFist = CurlDist < (bGrabbing ? FistReleaseDistance : FistStartDistance);
	const bool bWantGrab = bPinch || bFist;

	if (bDrawDebug)
	{
		DrawDebugSphere(GetWorld(), bPinch ? (ThumbTip + IndexTip) * 0.5f : Palm, GrabRadius, 8, bWantGrab ? FColor::Green : FColor::White);
	}

	if (bWantGrab && !bGrabbing)
	{
		TryGrab(bPinch ? (ThumbTip + IndexTip) * 0.5f : Palm, HandTransform);
	}
	else if (!bWantGrab && bGrabbing)
	{
		Release();
	}
	bGrabbing = bWantGrab;

	if (UPrimitiveComponent* Prim = Held.Get())
	{
		const FTransform Target = HeldOffset * HandTransform;
		Prim->SetWorldTransform(Target, false, nullptr, ETeleportType::TeleportPhysics);
		if (DeltaTime > 0.f)
		{
			HeldVelocity = (Target.GetLocation() - LastHeldLocation) / DeltaTime;
		}
		LastHeldLocation = Target.GetLocation();
	}
}

void UHandGrabComponent::TryGrab(const FVector& GrabPoint, const FTransform& HandTransform)
{
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HandGrab), false, GetOwner());
	GetWorld()->OverlapMultiByObjectType(Overlaps, GrabPoint, FQuat::Identity,
		FCollisionObjectQueryParams::AllDynamicObjects, FCollisionShape::MakeSphere(GrabRadius), Params);

	UPrimitiveComponent* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (const FOverlapResult& O : Overlaps)
	{
		UPrimitiveComponent* Prim = O.GetComponent();
		if (!Prim || !Prim->GetOwner() || !Prim->GetOwner()->ActorHasTag(GrabTag))
		{
			continue;
		}
		FVector Closest;
		Prim->GetClosestPointOnCollision(GrabPoint, Closest);
		const float DistSq = FVector::DistSquared(Closest, GrabPoint);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Prim;
		}
	}
	if (!Best)
	{
		return;
	}

	Held = Best;
	bHeldWasSimulating = Best->IsSimulatingPhysics();
	Best->SetSimulatePhysics(false);
	HeldOffset = Best->GetComponentTransform().GetRelativeTransform(HandTransform);
	LastHeldLocation = Best->GetComponentLocation();
	HeldVelocity = FVector::ZeroVector;
	OnGrab.Broadcast(Best);
}

void UHandGrabComponent::Release()
{
	UPrimitiveComponent* Prim = Held.Get();
	Held.Reset();
	if (!Prim)
	{
		return;
	}
	if (bHeldWasSimulating)
	{
		Prim->SetSimulatePhysics(true);
		Prim->SetPhysicsLinearVelocity(HeldVelocity); // lets you throw
	}
	OnRelease.Broadcast(Prim);
}