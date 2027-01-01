#include "CalyxRouteCheck.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxWorld.h"
#include "CalyxFitting.h"
#include "CalyxPassage.h"
#include "CalyxRescue.h"
#include "HuntPlayerComponent.h"
#include "RelayLandmark.h"
#include "AssetCompilingManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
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

// Safe alcove eastern boundary matching BellowBullRules::ArrivalAlcoveMaxLocalX (-1820).
constexpr double FoundrySafeAlcoveMaxX = BellowBullRules::ArenaCenterX + BellowBullRules::ArrivalAlcoveMaxLocalX;

const AActor* FindReplicatedFoundryBull(const UWorld* World)
{
	if (!World) return nullptr;
	for (TActorIterator<ABellowBull> It(World); It; ++It)
	{
		const ABellowBull* Actor = *It;
		if (IsValid(Actor)
			&& CalyxRescue::IsInFoundry(Actor->GetActorLocation()))
		{
			return Actor;
		}
	}
	return nullptr;
}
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
	if (FoundryStep != EFoundryStep::None && FoundryStep != EFoundryStep::Done)
	{
		StepFoundry(PC, Player, Dt);
		return;
	}
	if (Stage >= UE_ARRAY_COUNT(Route))
	{
		if (bFoundry && FoundryStep != EFoundryStep::Done)
		{
			return Finish(false, TEXT("foundry gate trip did not execute"));
		}
		return Finish(true, bFoundry
			? TEXT("walk, loom, 3 beacons, foundry gate trip, return")
			: TEXT("walk, loom, 3 beacons, return"));
	}
	const auto& Target = Route[Stage];
	const FVector At = Player.GetActorLocation();
	const FVector Delta(Target.X - At.X, Target.Y - At.Y, 0);
	const double Distance = Delta.Size();
	TimeInStage += Dt;
	if (At.Z < -400 || At.Z > 950 || TimeInStage > 8.f || Stuck > 1.3f)
	{
		if (!Directory.IsEmpty()) FScreenshotRequest::RequestScreenshot(Directory / TEXT("blocked.png"), true, false);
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
		if (!Directory.IsEmpty()) FScreenshotRequest::RequestScreenshot(Directory / (FString(Name) + TEXT(".png")), true, false);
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
	if (bFoundry && Target.Check == ECheck::C && FoundryStep == EFoundryStep::None)
	{
		FoundryStep = EFoundryStep::WaitEnterReady;
		FoundryElapsed = 0.f;
		bSawBull = false;
		return;
	}
	++Stage;
	Action = 0;
	TimeInStage = Stuck = 0;
	Best = 1.e10;
}

void FCalyxRouteCheck::StepFoundry(ACalyxController& PC, ACalyxCharacter& Player, float Dt)
{
	UHuntPlayerComponent* Hunt = Player.Hunt;
	UCalyxFittingComponent* Fit = Player.Fitting;
	if (!Hunt || !Fit)
	{
		return Finish(false, TEXT("missing Hunt or Fitting component during foundry gate trip"));
	}

	const FVector At = Player.GetActorLocation();
	FoundryElapsed += Dt;

	switch (FoundryStep)
	{
	case EFoundryStep::WaitEnterReady:
		Player.SetSprinting(false);
		Player.SetAiming(false);
		if (FoundryElapsed > 6.f)
		{
			return Finish(false, FString::Printf(TEXT("CanEnterFoundry stayed false at %s"), *At.ToCompactString()));
		}
		if (!Hunt->CanEnterFoundry())
		{
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("ROUTE foundry enter via ServerInteract at %s"), *At.ToCompactString());
		Hunt->ServerInteract();
		FoundryStep = EFoundryStep::WaitEnterArrive;
		FoundryElapsed = 0.f;
		return;

	case EFoundryStep::WaitEnterArrive:
		if (FoundryElapsed > 8.f)
		{
			return Finish(false, FString::Printf(TEXT("foundry arrival timed out at %s"), *At.ToCompactString()));
		}
		if (!Hunt->IsInFoundry())
		{
			return;
		}
		if (At.Z < 40.f || At.Z > 350.f)
		{
			return Finish(false, FString::Printf(TEXT("foundry arrival bad height %s"), *At.ToCompactString()));
		}
		if (At.X > FoundrySafeAlcoveMaxX)
		{
			return Finish(false, FString::Printf(TEXT("foundry arrival outside safe alcove %s"), *At.ToCompactString()));
		}
		if (Hunt->IsDefeated() || Fit->WornPieces() != 3)
		{
			return Finish(false, FString::Printf(TEXT("foundry arrival invalid state hp=%d worn=%u"), Hunt->Hp, uint32(Fit->WornPieces())));
		}
		UE_LOG(LogCalyx, Display, TEXT("ROUTE arrived in foundry at %s"), *At.ToCompactString());
		FoundryStep = EFoundryStep::WaitBullAndPhoto;
		FoundryElapsed = 0.f;
		bSawBull = false;
		return;

	case EFoundryStep::WaitBullAndPhoto:
	{
		if (At.Z < -100.f || At.Z > 450.f || !Hunt->IsInFoundry() || Hunt->IsDefeated())
		{
			return Finish(false, FString::Printf(TEXT("invalid foundry state waiting for bull at %s"), *At.ToCompactString()));
		}
		if (FoundryElapsed > 10.f)
		{
			return Finish(false, TEXT("replicated BellowBull not found in foundry"));
		}
		const AActor* Bull = FindReplicatedFoundryBull(Player.GetWorld());
		if (!Bull)
		{
			return;
		}
		FVector ToBull = Bull->GetActorLocation() - At;
		ToBull.Z = 0.0;
		if (ToBull.Normalize())
		{
			PC.SetControlRotation(FRotator(-6.f, static_cast<float>(ToBull.Rotation().Yaw), 0.f));
		}
		if (!bSawBull)
		{
			bSawBull = true;
			UE_LOG(LogCalyx, Display, TEXT("ROUTE saw replicated bull %s at %s"), *GetNameSafe(Bull), *Bull->GetActorLocation().ToCompactString());
			Wait = 0.65f;
			return;
		}
		if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
		{
			return;
		}
		if (!Directory.IsEmpty()) FScreenshotRequest::RequestScreenshot(Directory / TEXT("redrock.png"), true, false);
		Wait = 0.20f;
		FoundryStep = EFoundryStep::WalkToReturnDial;
		FoundryElapsed = 0.f;
		Best = 1.e10;
		Stuck = 0.f;
		return;
	}

	case EFoundryStep::WalkToReturnDial:
	{
		const FVector ReturnGoal = CalyxPassage::FoundryReturnAnchor();
		const FVector Delta(ReturnGoal.X - At.X, ReturnGoal.Y - At.Y, 0.0);
		const double Distance = Delta.Size();
		if (At.Z < -100.f || At.Z > 450.f || !Hunt->IsInFoundry() || At.X > FoundrySafeAlcoveMaxX || Hunt->IsDefeated()
			|| FoundryElapsed > 10.f || Stuck > 1.5f)
		{
			if (!Directory.IsEmpty()) FScreenshotRequest::RequestScreenshot(Directory / TEXT("blocked.png"), true, false);
			return Finish(false, FString::Printf(TEXT("foundry return walk failed at %s dist=%.0f"), *At.ToCompactString(), Distance));
		}
		if (Distance > 40.0)
		{
			if (Distance < Best - 4.0) { Best = Distance; Stuck = 0.f; }
			else Stuck += Dt;
			PC.SetControlRotation(FRotator(-10.f, static_cast<float>(Delta.Rotation().Yaw), 0.f));
			Player.AddMovementInput(Delta.GetSafeNormal(), Distance > 70.0 ? 1.f : 185.f / 550.f);
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("ROUTE reached foundry return dial %s dist=%.1f"), *At.ToCompactString(), Distance);
		FoundryStep = EFoundryStep::WaitLeaveReady;
		FoundryElapsed = 0.f;
		return;
	}

	case EFoundryStep::WaitLeaveReady:
	{
		Player.SetSprinting(false);
		Player.SetAiming(false);
		const FVector ReturnGoal = CalyxPassage::FoundryReturnAnchor();
		const double Distance = FVector::Dist2D(At, ReturnGoal);
		if (FoundryElapsed > 10.f || Hunt->IsDefeated())
		{
			return Finish(false, FString::Printf(TEXT("CanLeaveFoundry stayed false at %s dist=%.1f"), *At.ToCompactString(), Distance));
		}
		if (Distance > static_cast<double>(CalyxPassage::FoundryReturnRangeCm))
		{
			return Finish(false, FString::Printf(TEXT("drifted outside return range dist=%.1f"), Distance));
		}
		if (FoundryElapsed < 0.25f || !Hunt->CanLeaveFoundry() || Player.GetVelocity().SizeSquared2D() >= 2500.0)
		{
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("ROUTE foundry leave via ServerInteract at %s"), *At.ToCompactString());
		Hunt->ServerInteract();
		FoundryStep = EFoundryStep::WaitLeaveArrive;
		FoundryElapsed = 0.f;
		return;
	}

	case EFoundryStep::WaitLeaveArrive:
	{
		if (FoundryElapsed > 8.f)
		{
			return Finish(false, FString::Printf(TEXT("foundry return arrival timed out at %s"), *At.ToCompactString()));
		}
		if (Hunt->IsInFoundry())
		{
			return;
		}
		if (!CalyxPassage::IsInsideReachPlayableRim(FVector2D(At.X, At.Y)) || At.Z < 183.f || At.Z > 450.f)
		{
			return Finish(false, FString::Printf(TEXT("returned to invalid reach spot %s"), *At.ToCompactString()));
		}
		if (Hunt->IsDefeated())
		{
			return Finish(false, TEXT("player defeated during safe foundry gate trip"));
		}
		if (Fit->WornPieces() != 3 || Fit->IsPreviewing())
		{
			return Finish(false, FString::Printf(TEXT("gear lost or fitting open after return worn=%u preview=%d"),
				uint32(Fit->WornPieces()), Fit->IsPreviewing() ? 1 : 0));
		}
		FCalyxTrailView View;
		if (!GetCalyxTrailView(&PC, View) || View.Awakened != 3)
		{
			return Finish(false, FString::Printf(TEXT("trail reset after foundry return (saw %d lights)"), View.Awakened));
		}
		UE_LOG(LogCalyx, Display, TEXT("ROUTE returned from foundry to %s worn=%u awakened=%d"),
			*At.ToCompactString(), uint32(Fit->WornPieces()), View.Awakened);
		FoundryStep = EFoundryStep::Done;
		++Stage;
		Action = 0;
		TimeInStage = Stuck = 0.f;
		Best = 1.e10;
		Wait = 0.25f;
		return;
	}

	case EFoundryStep::None:
	case EFoundryStep::Done:
	default:
		return;
	}
}
#endif
