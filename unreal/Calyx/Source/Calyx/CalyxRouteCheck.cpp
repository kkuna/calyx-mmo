#include "CalyxRouteCheck.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxWorld.h"
#include "CalyxFitting.h"
#include "RelayLandmark.h"
#include "AssetCompilingManager.h"
#include "Engine/World.h"
#include "UnrealClient.h"

namespace
{
enum class ECheck : uint8 { Walk, Look, Loom, A, B, C, Return };
struct FReachCheckPoint
{
	float X, Y;
	ECheck Check = ECheck::Walk;
	float Yaw = 0;
	const TCHAR* Photo = nullptr;
};

// Approach the workshop through its old stone gate, then follow the footpath across the ford.
// No teleporting or collision exceptions. Both sessions have to agree on the equipped pieces.
constexpr FReachCheckPoint Route[] = {
	{ -805, -808 }, { 165, -1330, ECheck::Look, -85, TEXT("gate") },
	{ 317, -1610 }, { 330, -1830 }, { 303, -2010 }, { 200, -2260 },
	{ 200, -2618 }, { 176, -2840, ECheck::Loom, -90, TEXT("weaver") },
	{ 200, -2570 }, { 206, -2225 }, { 312, -1950 }, { 330, -1645 },
	{ 415, -1300 }, { 1190, -1140 }, { 1465, -1065 },
	{ 1630, -1105, ECheck::A, 30, TEXT("meadow") },
	{ 1720, -1245 }, { 2020, -1190 }, { 2520, -880, ECheck::Look, -15, TEXT("creek") },
	{ 2570, -245, ECheck::B, 16, TEXT("approach") },
	{ 2565, 48 }, { 2776, 185 }, { 3045, 270 }, { 3280, 339 },
	{ 3515, 365, ECheck::C, 10, TEXT("terrace") },
	{ 3350, 368 }, { 3090, 290 }, { 2810, 195 },
	{ 2480, 106, ECheck::Return, 12, TEXT("awake") }
};
}

void FCalyxRouteCheck::Finish(bool bSuccess, const FString& Detail)
{
	if (bEnded) return;
	bEnded = true;
	UE_LOG(LogCalyx, Display, TEXT("ROUTE %s stage=%d %s"), bSuccess ? TEXT("PASS") : TEXT("FAIL"), Stage, *Detail);
	FPlatformMisc::RequestExit(false);
}

void FCalyxRouteCheck::Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt)
{
	if (bEnded) return;
	if (!bReady)
	{
		if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return;
		Settled += Dt;
		if (Settled < 1.75f) return;
		bReady = true;
	}
	if (FScreenshotRequest::IsScreenshotRequested()) return;
	if (Wait > 0.f) { Wait -= Dt; return; }
	if (Stage >= UE_ARRAY_COUNT(Route)) return Finish(true, TEXT("walk, loom, 3 beacons, return"));
	const auto& Target = Route[Stage];
	const FVector At = Player.GetActorLocation();
	const FVector Delta(Target.X - At.X, Target.Y - At.Y, 0);
	const double Distance = Delta.Size();
	TimeInStage += Dt;
	if (At.Z < -400 || At.Z > 950 || TimeInStage > 8.f || Stuck > 1.3f)
	{
		FScreenshotRequest::RequestScreenshot(Directory / TEXT("blocked.png"), true, false);
		return Finish(false, FString::Printf(TEXT("position=%s distance=%.0f"), *At.ToString(), Distance));
	}
	if (!Action && Distance > 20.0)
	{
		if (Distance < Best - 4.0) { Best = Distance; Stuck = 0.f; }
		else Stuck += Dt;
		PC.SetControlRotation(FRotator(-10, Delta.Rotation().Yaw, 0));
		Player.AddMovementInput(Delta.GetSafeNormal(), Distance > 70.0 ? 1.f : 185.f / 550.f);
		return;
	}
	if (!Action)
	{
		Action = 1;
		UE_LOG(LogCalyx, Display, TEXT("ROUTE reached %d %s on %s"), Stage, *At.ToCompactString(), *GetNameSafe(Player.GetMovementBaseObject()));
		if (Target.Check != ECheck::Walk)
		{
			PC.SetControlRotation(FRotator(-7.f, Target.Yaw, 0));
			Wait = Target.Check == ECheck::C ? 1.3f : 0.55f;
			return;
		}
	}
	auto Photo = [this](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(Directory / (FString(Name) + TEXT(".png")), true, false);
		Wait = 0.14f;
	};
	UCalyxFittingComponent* Fit = Player.Fitting;
	if (Target.Check == ECheck::Loom)
	{
		switch (Action++)
		{
		case 1:
			if (!Fit->Open()) return Finish(false, TEXT("loom unavailable on terrace"));
			Fit->Toggle(1);
			Fit->Close(false);
			if (Fit->ShowsCrown() || Fit->WornPieces() != 0) return Finish(false, TEXT("cancel failed"));
			if (!Fit->Open()) return Finish(false, TEXT("second fitting did not open"));
			Fit->Toggle(1);
			Fit->Toggle(2);
			Wait = 0.5f;
			return;
		case 2: Photo(TEXT("fitting")); return;
		case 3: Fit->Close(true); Wait = 0.35f; return;
		default:
			if (Fit->IsPending()) return;
			if (Fit->WornPieces() != 3 || Fit->IsPreviewing()) return Finish(false, TEXT("wear rejected"));
			break;
		}
	}
	if (Target.Check >= ECheck::A)
	{
		FCalyxTrailView View;
		const int32 Need = Target.Check == ECheck::A ? 1 : Target.Check == ECheck::B ? 2 : 3;
		if (!GetCalyxTrailView(&PC, View) || View.Awakened != Need)
			return Finish(false, FString::Printf(TEXT("expected %d lights, saw %d"), Need, View.Awakened));
		if (Fit->WornPieces() != 3) return Finish(false, TEXT("outfit changed on the trail"));
		if (Target.Check == ECheck::C && At.Z < 183.f) return Finish(false, TEXT("missed the terrace"));
	}
	if (Target.Photo) Photo(Target.Photo);
	++Stage;
	Action = 0;
	TimeInStage = Stuck = 0;
	Best = 1.e10;
}
#endif
