// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "ShareAnchorsFailureCapture.h"
#include "OculusXRAnchorComponent.h"
#include "OculusXRAnchorLatentActions.h"

#if defined(WITH_OCULUS_BRANCH) && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

namespace
{
	EOculusXRAnchorResult::Type ActivateWithEmptyUserIds(UOculusXRAsyncAction_ShareAnchors* Action)
	{
		Action->TargetAnchors.Add(NewObject<UOculusXRAnchorComponent>());
		UShareAnchorsFailureCapture* Capture = NewObject<UShareAnchorsFailureCapture>();
		Action->Failure.AddDynamic(Capture, &UShareAnchorsFailureCapture::Capture);
		Action->Activate();
		return Capture->Observed;
	}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FShareAnchorsEmptyUserIdsTest,
	"OculusXR.Anchors.Share.EmptyUserIdsReturnInvalidParameter",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FShareAnchorsEmptyUserIdsTest::RunTest(const FString& Parameters)
{
	UOculusXRAsyncAction_ShareAnchors* Action = NewObject<UOculusXRAsyncAction_ShareAnchors>();
	TestTrue(
		TEXT("Sharing with no users reports invalid parameter, not generic failure"),
		ActivateWithEmptyUserIds(Action) == EOculusXRAnchorResult::Failure_InvalidParameter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FShareAnchorsInvalidUserIdsTest,
	"OculusXR.Anchors.Share.InvalidUserIdsAreFiltered",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FShareAnchorsInvalidUserIdsTest::RunTest(const FString& Parameters)
{
	TArray<AActor*> NoActors;
	UOculusXRAsyncAction_ShareAnchors* Action = UOculusXRAsyncAction_ShareAnchors::OculusXRAsyncShareAnchors(
		NoActors, { TEXT("not-a-user"), TEXT("0"), TEXT("") });
	TestTrue(TEXT("Unconvertible user ids are dropped"), Action->ToShareWithIds.IsEmpty());
	TestTrue(
		TEXT("Sharing after all user ids are dropped reports invalid parameter"),
		ActivateWithEmptyUserIds(Action) == EOculusXRAnchorResult::Failure_InvalidParameter);
	return true;
}

#endif
