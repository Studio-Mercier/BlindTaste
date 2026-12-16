// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "CoreMinimal.h"
#include "OculusXRAnchorTypes.h"
#include "UObject/Object.h"
#include "ShareAnchorsFailureCapture.generated.h"

UCLASS()
class UShareAnchorsFailureCapture : public UObject
{
	GENERATED_BODY()
public:
	EOculusXRAnchorResult::Type Observed = EOculusXRAnchorResult::Success;

	UFUNCTION()
	void Capture(EOculusXRAnchorResult::Type Result) { Observed = Result; }
};
