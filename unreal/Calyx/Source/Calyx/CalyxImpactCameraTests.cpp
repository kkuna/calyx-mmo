#include "CalyxImpactCamera.h"
#include "Camera/CameraTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxImpactCameraMotionTest, "Calyx.ImpactCamera.Motion",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxImpactCameraMotionTest::RunTest(const FString& Parameters)
{
	// The same two hits end in the same pose at 20, 60 and 240 frames a second.
	auto Play = [](int32 StepsPerTick)
	{
		FCalImpactMotion M;
		M.Kick(1.f, -1.f);
		for (int32 I = 0; I < 2 * StepsPerTick; ++I) M.Step(0.05f / StepsPerTick, false);
		M.Kick(0.7f, 0.5f);
		for (int32 I = 0; I < StepsPerTick; ++I) M.Step(0.05f / StepsPerTick, false);
		return M;
	};
	const FCalImpactMotion Slow = Play(1), Usual = Play(3), Fast = Play(12);
	TestEqual(TEXT("Push matches at 20 and 240 fps"), Slow.Push, Fast.Push, 1e-4f);
	TestEqual(TEXT("Roll matches at 20 and 240 fps"), Slow.Roll, Fast.Roll, 1e-4f);
	TestEqual(TEXT("Push matches at 60 and 240 fps"), Usual.Push, Fast.Push, 1e-4f);
	TestEqual(TEXT("Roll matches at 60 and 240 fps"), Usual.Roll, Fast.Roll, 1e-4f);

	// One full hit: no pop, a peak of 1/e after 50 ms, no swing past centre, then exact rest.
	FCalImpactMotion One;
	One.Kick(1.f, 1.f);
	TestEqual(TEXT("A hit does not jump the view"), One.Push, 0.f);
	float Peak = 0.f, PeakAt = 0.f, Late = 0.f;
	bool bOneWay = true;
	for (int32 I = 1; I <= 1000; ++I)
	{
		One.Step(0.001f, false);
		if (One.Push > Peak) { Peak = One.Push; PeakAt = I * 0.001f; }
		bOneWay &= One.Push >= 0.f && One.Roll >= 0.f;
		if (I == 300) Late = One.Push;
	}
	TestEqual(TEXT("Single hit peak"), Peak, 0.3679f, 1e-3f);
	TestEqual(TEXT("Single hit peak time"), PeakAt, 0.05f, 0.002f);
	TestTrue(TEXT("No swing past centre"), bOneWay);
	TestTrue(TEXT("Almost gone after 300 ms"), Late < 0.02f);
	TestTrue(TEXT("Comes to exact rest"), One.IsStill());

	// Constant pounding over mixed frame times stays inside the limits.
	FCalImpactMotion Many;
	bool bBounded = true;
	for (int32 I = 0; I < 4000; ++I)
	{
		Many.Kick(1.f, (I / 50) % 2 ? 1.f : -1.f);
		Many.Step(0.002f + 0.004f * (I % 13), false);
		bBounded &= Many.Push >= 0.f && Many.Push <= 1.f && FMath::Abs(Many.Roll) <= 1.f;
	}
	TestTrue(TEXT("Pounding stays bounded"), bBounded);
	Many.Step(5.f, false);
	TestTrue(TEXT("A long hitch settles"), Many.IsStill());

	// Starting to aim mid-hit only ever calms the view, and nothing returns afterwards.
	FCalImpactMotion Aim;
	Aim.Kick(1.f, 1.f);
	Aim.Step(0.02f, false);
	bool bCalms = true;
	for (int32 I = 0; I < 6; ++I)
	{
		const float Before = Aim.Push;
		Aim.Step(1.f / 60.f, true);
		bCalms &= Aim.Push < Before;
	}
	TestTrue(TEXT("Aim only calms the view"), bCalms);
	TestTrue(TEXT("Aim is steady within 100 ms"), Aim.Push < 0.001f && Aim.Roll < 0.001f);
	const float AfterAim = Aim.Push;
	Aim.Step(1.f / 60.f, false);
	TestTrue(TEXT("Nothing returns after aim"), Aim.Push <= AfterAim);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxImpactCameraViewTest, "Calyx.ImpactCamera.View",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxImpactCameraViewTest::RunTest(const FString& Parameters)
{
	using namespace CalyxImpactCamera;
	FCalImpactMotion Full;
	Full.Push = 1.f;
	Full.Roll = -1.f;
	for (const float Pitch : { -55.f, 0.f, 40.f })
	{
		FMinimalViewInfo Rest;
		Rest.Location = FVector(1200, -340, 260);
		Rest.Rotation = FRotator(Pitch, 137.f, 0.f);
		Rest.FOV = 82.f;
		const FVector Ahead = Rest.Rotation.Vector();
		FMinimalViewInfo View = Rest;
		Apply(Full, Rest.Location + Ahead * 378.0, View);
		const FVector Moved = View.Location - Rest.Location;
		TestTrue(TEXT("Crosshair direction is unchanged"), View.Rotation.Vector().Equals(Ahead, 1e-6));
		TestTrue(TEXT("The camera stays on the crosshair line"), (Moved - Ahead * (Moved | Ahead)).Size() < 1e-4);
		TestTrue(TEXT("Push goes forward within its limit"), (Moved | Ahead) > 0.0 && Moved.Size() <= MaxPushCm + 1e-3);
		TestTrue(TEXT("Roll stays within its limit"), FMath::Abs(View.Rotation.Roll) <= MaxRollDeg + 1e-3);
		TestEqual(TEXT("Field of view is unchanged"), View.FOV, Rest.FOV);

		FMinimalViewInfo Tight = Rest;
		Apply(Full, Rest.Location + Ahead * 40.0, Tight);
		TestTrue(TEXT("A wall behind the camera limits the push"), FVector::Dist(Tight.Location, Rest.Location) < 0.81);

		FMinimalViewInfo Still = Rest;
		Apply(FCalImpactMotion(), Rest.Location + Ahead * 378.0, Still);
		TestTrue(TEXT("At rest the view is untouched"), Still.Location == Rest.Location && Still.Rotation == Rest.Rotation);
	}

	for (const ECalAction Light : { ECalAction::None, ECalAction::Thrust1, ECalAction::Thrust2, ECalAction::Taunt, ECalAction::Arrow, ECalAction::Fire, ECalAction::Volley })
		TestEqual(TEXT("Light hits and burn ticks stay still"), HitStrength(Light, false), 0.f);
	TestTrue(TEXT("Slam is heaviest"), HitStrength(ECalAction::Slam, false) > HitStrength(ECalAction::Lunge, false)
		&& HitStrength(ECalAction::Lunge, false) > HitStrength(ECalAction::Thrust3, false));
	TestTrue(TEXT("A weakpoint adds weight"), HitStrength(ECalAction::Arrow, true) > 0.f && HitStrength(ECalAction::Slam, true) <= 1.f);

	TestEqual(TEXT("A small wound stays still"), WoundStrength(14, false), 0.f);
	TestTrue(TEXT("The Hound's bite registers"), WoundStrength(18, false) > 0.5f);
	TestEqual(TEXT("The Bull's smash is full"), WoundStrength(40, false), 1.f, 1e-4f);
	TestEqual(TEXT("A last small wound is full"), WoundStrength(3, true), 1.f);
	return true;
}

#endif
