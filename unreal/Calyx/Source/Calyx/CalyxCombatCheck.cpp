#include "CalyxCombatCheck.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGuestSession.h"
#include "CalyxSocial.h"
#include "CalyxTrainingDummy.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ScrapHound.h"
#include "AssetCompilingManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

namespace
{
	// Generous wait budget for mixed -RenderOffscreen + -nullrhi startup, plus compact combat budget.
	constexpr double PartnerWaitLimitSec = 85.0;
	constexpr double ActiveCombatLimitSec = 70.0;
	constexpr double DefaultStageLimitSec = 14.0;
	constexpr float HoundDangerDistCm = 620.f;
}

FCalyxCombatCheck::FCalyxCombatCheck(int32 InRole)
	: Role(InRole)
	, ProcessStarted(FPlatformTime::Seconds())
	, StageEntered(ProcessStarted)
{
	bRenderMode = FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
	if (bRenderMode && Role == 1)
	{
		FParse::Value(FCommandLine::Get(), TEXT("CalyxCombatShots="), ShotDir);
	}
}

void FCalyxCombatCheck::Finish(bool bPassed, const FString& Detail)
{
	if (Stage == EStage::Done || bPendingExit)
	{
		return;
	}
	UE_LOG(LogCalyx, Display, TEXT("COMBATCHECK %s role=%d stage=%d %s"),
		bPassed ? TEXT("PASS") : TEXT("FAIL"), Role, static_cast<int32>(Stage), *Detail);
	bExitPassed = bPassed;
	if (bRenderMode && FScreenshotRequest::IsScreenshotRequested())
	{
		bPendingExit = true;
		return;
	}
	Stage = EStage::Done;
	FPlatformMisc::RequestExit(false);
}

void FCalyxCombatCheck::EnterStage(EStage NextStage, double Now)
{
	Stage = NextStage;
	StageEntered = Now;
	ActionTime = 0.0;
	SubStep = 0;
	bArmed = false;
}

void FCalyxCombatCheck::CaptureShot(const TCHAR* Name)
{
	if (!bRenderMode || Role != 1 || ShotDir.IsEmpty() || !Name)
	{
		return;
	}
	const FString Key(Name);
	if (CapturedShots.Contains(Key) || FScreenshotRequest::IsScreenshotRequested())
	{
		return;
	}
	CapturedShots.Add(Key);
	FScreenshotRequest::RequestScreenshot(ShotDir / (Key + TEXT(".png")), true, false);
}

void FCalyxCombatCheck::SendChat(ACalyxPlayerState& State, const TCHAR* Token)
{
	const FString Key(Token);
	if (SentTokens.Contains(Key))
	{
		return;
	}
	SentTokens.Add(Key);
	ECalyxChatChannel OutChannel = ECalyxChatChannel::Say;
	State.SubmitChatInput(FString::Printf(TEXT("/say %s"), Token), ECalyxChatChannel::Say, OutChannel);
}

bool FCalyxCombatCheck::HasChat(const ACalyxPlayerState& State, const TCHAR* Token) const
{
	const TArray<FCalyxChatMessage> History = State.GetVisibleChatHistory();
	return History.ContainsByPredicate([Token](const FCalyxChatMessage& Msg)
	{
		return Msg.Text == Token;
	});
}

FRotator FCalyxCombatCheck::SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint)
{
	// Matches CalyxStrikes.cpp: Sight = Origin + (0,0,55) + Right*48 + Up*22.
	// Fixed-point iteration solves the exact ControlRotation whose Sight ray passes through TargetPoint.
	FRotator Aim = (TargetPoint - (Origin + FVector(0.f, 0.f, 77.f))).Rotation();
	Aim.Roll = 0.f;
	for (int32 Iter = 0; Iter < 5; ++Iter)
	{
		const FRotationMatrix Basis(Aim);
		const FVector Sight = Origin + FVector(0.f, 0.f, 55.f)
			+ Basis.GetUnitAxis(EAxis::Y) * 48.f
			+ Basis.GetUnitAxis(EAxis::Z) * 22.f;
		FRotator Next = (TargetPoint - Sight).Rotation();
		Next.Roll = 0.f;
		Next.Pitch = FMath::Clamp(Next.Pitch, -55.f, 40.f);
		Aim = Next;
	}
	return Aim;
}

void FCalyxCombatCheck::AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint, bool bOverShoulder) const
{
	if (bOverShoulder)
	{
		PC.SetControlRotation(SolveOverShoulderAim(Self.GetActorLocation(), TargetPoint));
		return;
	}
	FVector Delta = TargetPoint - (Self.GetActorLocation() + FVector(0.f, 0.f, 42.f));
	FRotator Rot = Delta.Rotation();
	Rot.Roll = 0.f;
	Rot.Pitch = FMath::Clamp(Rot.Pitch, -55.f, 40.f);
	PC.SetControlRotation(Rot);
}

bool FCalyxCombatCheck::MoveToward(ACalyxController& PC, ACalyxCharacter& Self, const FVector& Target, float ToleranceCm)
{
	const FVector At = Self.GetActorLocation();
	const FVector Delta(Target.X - At.X, Target.Y - At.Y, 0.f);
	const float Dist = Delta.Size();
	if (Dist <= ToleranceCm)
	{
		return true;
	}
	const FVector Dir = Delta / Dist;
	FRotator Face = Dir.Rotation();
	Face.Pitch = -8.f;
	Face.Roll = 0.f;
	PC.SetControlRotation(Face);
	Self.AddMovementInput(Dir, Dist > 70.f ? 1.f : 185.f / 550.f);
	return false;
}

ACalyxTrainingDummy* FCalyxCombatCheck::FindDummy(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
	{
		if (IsValid(*It))
		{
			return *It;
		}
	}
	return nullptr;
}

ACalyxCharacter* FCalyxCombatCheck::FindPartner(UWorld* World, const ACalyxCharacter& Self)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (IsValid(*It) && *It != &Self)
		{
			return *It;
		}
	}
	return nullptr;
}

void FCalyxCombatCheck::DrainImpacts(const ACalyxCharacter& Self, const ACalyxTrainingDummy* Dummy)
{
	const TArray<FCalyxImpact>& Receipts = Self.RecentImpacts();
	for (const FCalyxImpact& Imp : Receipts)
	{
		if (Imp.Serial <= LastImpactSerial)
		{
			continue;
		}
		LastImpactSerial = Imp.Serial;
		if (!Dummy || Imp.Target.Get() != Dummy || Imp.Amount <= 0)
		{
			continue;
		}

		switch (Imp.Action)
		{
		case ECalAction::Thrust1:
			bSawThrust1 = true;
			break;
		case ECalAction::Thrust2:
			bSawThrust2 = true;
			break;
		case ECalAction::Thrust3:
			bSawThrust3 = true;
			break;
		case ECalAction::Lunge:
			++LungeHits;
			LungeDamage += Imp.Amount;
			break;
		case ECalAction::Slam:
			// Base Arc Slam is 48; Empowered Arc Slam is 68 (or 102 if already exposed).
			if (Imp.Amount >= CalyxWeapons::Get(ECalAction::Slam).Damage + CalyxWeapons::Get(ECalAction::Slam).EmpoweredBonusDamage)
			{
				bSawSlamEmpowered = true;
			}
			break;
		case ECalAction::Taunt:
			bSawTaunt = true;
			break;
		case ECalAction::Arrow:
			if (Imp.bWeak && Imp.Amount >= 65)
			{
				bSawBowWeakArrow = true;
			}
			break;
		case ECalAction::Frost:
			bSawFrost = true;
			break;
		case ECalAction::Fire:
			if (FireInitialCount == 0 && Imp.Amount >= 30)
			{
				++FireInitialCount;
			}
			else if (FireInitialCount > 0 && Imp.Amount <= 24)
			{
				++FireBurnTicks;
			}
			break;
		case ECalAction::Tear:
			++TearHits;
			if (TearHits == 1)
			{
				FirstTearWhen = Imp.When;
				bSawTearWeak = Imp.bWeak;
			}
			else if (Imp.When - FirstTearWhen >= 0.20f)
			{
				bSawTearBlast = true;
			}
			break;
		case ECalAction::Volley:
			++VolleyHits;
			break;
		default:
			break;
		}
	}
}

void FCalyxCombatCheck::Step(UCalyxGuestSession& Session)
{
	if (Stage == EStage::Done)
	{
		return;
	}
	if (bPendingExit)
	{
		if (!FScreenshotRequest::IsScreenshotRequested())
		{
			Stage = EStage::Done;
			FPlatformMisc::RequestExit(false);
		}
		return;
	}

	const double Now = FPlatformTime::Seconds();

	// Separate generous startup/partner-sync timeout (85s for mixed nullrhi + rendered) from active combat timeout.
	if (CombatStarted <= 0.0)
	{
		if (Now - ProcessStarted > PartnerWaitLimitSec)
		{
			return Finish(false, FString::Printf(TEXT("timed out waiting %.0fs for client/partner startup"), PartnerWaitLimitSec));
		}
	}
	else if (Now - CombatStarted > ActiveCombatLimitSec)
	{
		return Finish(false, FString::Printf(TEXT("combat check timed out after %.1fs in stage=%d"), Now - CombatStarted, static_cast<int32>(Stage)));
	}

	ACalyxController* PC = Cast<ACalyxController>(Session.GetFirstLocalPlayerController());
	if (!PC || PC->GetNetMode() != NM_Client || !Session.Handle().IsValid())
	{
		return;
	}

	UWorld* World = PC->GetWorld();
	ACalyxPlayerState* State = PC->GetPlayerState<ACalyxPlayerState>();
	ACalyxCharacter* Self = Cast<ACalyxCharacter>(PC->GetPawn());
	if (!World || !State || !Self || State->GetGuestId().IsEmpty() || !Self->IsLocallyControlled() || !Self->Combat || !Self->Hunt)
	{
		return;
	}

	// On rendered client, wait for shader/asset compilation + brief settle so screenshots and timing are crisp.
	if (!bAssetsReady)
	{
		if (bRenderMode && FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
		{
			return;
		}
		if (AssetsSettledAt <= 0.0)
		{
			AssetsSettledAt = Now;
		}
		if (bRenderMode && Now - AssetsSettledAt < 1.2)
		{
			return;
		}
		bAssetsReady = true;
	}

	ACalyxTrainingDummy* Dummy = FindDummy(World);
	if (!Dummy)
	{
		return;
	}

	// Safety check: ensure natural movement never aggros the Scrap-Hound.
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		if (IsValid(*It) && FVector::Dist2D(Self->GetActorLocation(), It->GetActorLocation()) < HoundDangerDistCm)
		{
			return Finish(false, FString::Printf(TEXT("walked too close to ScrapHound (dist=%.0f)"),
				FVector::Dist2D(Self->GetActorLocation(), It->GetActorLocation())));
		}
	}

	DrainImpacts(*Self, Dummy);

	const FVector DummyLoc = Dummy->GetActorLocation();
	const FVector DummyFwd = Dummy->GetActorForwardVector().GetSafeNormal2D();
	const FVector DummyRight(-DummyFwd.Y, DummyFwd.X, 0.f);

	// Grounded court positions in front of the Training Automaton (well clear of the Hound).
	const FVector R1MeleeSpot   = DummyLoc + DummyFwd * 205.f - DummyRight * 55.f; // ~212 cm from dummy (inside Spear & Pulse)
	const FVector R2StandbySpot = DummyLoc + DummyFwd * 430.f + DummyRight * 95.f; // ~440 cm from dummy (safe outside 370 cm pulse)
	const FVector R2RingSpot    = DummyLoc + DummyFwd * 200.f + DummyRight * 85.f;  // ~217 cm from dummy (~140 cm from R1, inside 450 cm Dome)
	const FVector R1BowSpot     = DummyLoc + DummyFwd * 410.f - DummyRight * 65.f; // ~415 cm (outside pulse, clear crown LOS)
	const FVector R2BowSpot     = DummyLoc + DummyFwd * 410.f + DummyRight * 65.f; // ~415 cm (outside pulse, clear crown LOS)

	const FVector BodyPoint = Dummy->GetBodyWorldLocation();
	const FVector CrownPoint = Dummy->GetCrownWorldLocation();
	ACalyxCharacter* Partner = FindPartner(World, *Self);

	const double StageElapsed = Now - StageEntered;

	// ---- Stage 0: WaitReady (register guest profile, verify starting weapon) ----
	if (Stage == EStage::WaitReady)
	{
		State->ServerRequestGuestProfile(Role == 1 ? TEXT("Vanguard") : TEXT("Hunter"), TEXT("Court"));
		EnterStage(EStage::WalkToCourt, Now);
		return;
	}

	// ---- Stage 1: WalkToCourt (natural movement to training court) ----
	if (Stage == EStage::WalkToCourt)
	{
		const FVector Dest = (Role == 1) ? R1MeleeSpot : R2StandbySpot;
		if (MoveToward(*PC, *Self, Dest, 30.f))
		{
			AimAt(*PC, *Self, BodyPoint, false);
			EnterStage(EStage::WaitCourtSync, Now);
		}
		else if (StageElapsed > 18.0)
		{
			return Finish(false, FString::Printf(TEXT("failed to reach training court pos=%s target=%s dist=%.0f"),
				*Self->GetActorLocation().ToCompactString(), *Dest.ToCompactString(),
				FVector::Dist2D(Self->GetActorLocation(), Dest)));
		}
		return;
	}

	// ---- Stage 2: WaitCourtSync (wait up to PartnerWaitLimitSec for both clients to arrive) ----
	if (Stage == EStage::WaitCourtSync)
	{
		AimAt(*PC, *Self, BodyPoint, false);
		// A headless player may reach the court before a rendered peer has even
		// connected. Say is live only. Send our arrival once both profiles exist.
		const ACalyxPlayerState* Peer = Partner ? Partner->GetPlayerState<ACalyxPlayerState>() : nullptr;
		if (!Peer || Peer->GetPartyLabel() != TEXT("Court") || State->GetPartyLabel() != TEXT("Court")) return;
		SendChat(*State, Role == 1 ? TEXT("Taking the near side.") : TEXT("Ready on your left."));
		const bool bBothAtCourt = HasChat(*State, TEXT("Taking the near side.")) && HasChat(*State, TEXT("Ready on your left."));
		if (!bBothAtCourt)
		{
			return;
		}
		CombatStarted = Now;
		if (Role == 1)
		{
			SavedDummyHp = Dummy->GetHp();
			EnterStage(EStage::R1_SpearCombo, Now);
		}
		else
		{
			EnterStage(EStage::R2_MoveToRing, Now);
		}
		return;
	}

	// =========================================================================
	// ROLE 1 FLOW
	// =========================================================================
	if (Role == 1)
	{
		switch (Stage)
		{
		case EStage::R1_SpearCombo:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			if (Self->Weapon != ECalyxWeapon::Spear)
			{
				return Finish(false, TEXT("Role 1 did not start with Spear equipped"));
			}
			// Drive Thrust1 -> Thrust2 -> Thrust3 using real PrimaryPressed input timing.
			if (SubStep == 0)
			{
				Self->Combat->PrimaryPressed();
				Self->Combat->PrimaryReleased();
				ActionTime = Now;
				SubStep = 1;
			}
			else if (SubStep == 1 && bSawThrust1 && Self->Combat->Action() == ECalAction::None && Now - ActionTime >= 0.32)
			{
				Self->Combat->PrimaryPressed();
				Self->Combat->PrimaryReleased();
				ActionTime = Now;
				SubStep = 2;
			}
			else if (SubStep == 2 && bSawThrust2 && Self->Combat->Action() == ECalAction::None && Now - ActionTime >= 0.32)
			{
				Self->Combat->PrimaryPressed();
				Self->Combat->PrimaryReleased();
				ActionTime = Now;
				SubStep = 3;
			}
			else if (SubStep == 3 && bSawThrust3 && Self->Combat->Action() == ECalAction::None)
			{
				if (Dummy->GetHp() >= SavedDummyHp)
				{
					return Finish(false, FString::Printf(TEXT("Spear combo landed receipts but dummy HP did not drop (%d -> %d)"), SavedDummyHp, Dummy->GetHp()));
				}
				if (Self->Combat->Charge() <= 0)
				{
					return Finish(false, TEXT("Spear 3-hit combo did not grant Kinetic Charge"));
				}
				SendChat(*State, TEXT("I will block the next pulse."));
				EnterStage(EStage::R1_GuardPulse, Now);
			}
			else if (StageElapsed > 8.0)
			{
				return Finish(false, FString::Printf(TEXT("Spear combo incomplete (t1=%d t2=%d t3=%d sub=%d charge=%d dummyHp=%d)"),
					bSawThrust1 ? 1 : 0, bSawThrust2 ? 1 : 0, bSawThrust3 ? 1 : 0, SubStep, Self->Combat->Charge(), Dummy->GetHp()));
			}
			return;
		}

		case EStage::R1_GuardPulse:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			if (!MoveToward(*PC, *Self, R1MeleeSpot, 45.f))
			{
				return;
			}
			AimAt(*PC, *Self, BodyPoint, false);

			// Wait until partner is inside the pulse ring and dummy winds up a clean pulse.
			const bool bPartnerInRing = Partner != nullptr && FVector::Dist2D(Partner->GetActorLocation(), DummyLoc) <= 320.f;
			if (!bArmed)
			{
				if (!bPartnerInRing)
				{
					if (StageElapsed > 10.0)
					{
						return Finish(false, TEXT("partner did not enter pulse ring for Guard/Dodge test"));
					}
					return;
				}
				// Keep dummy engaged if it somehow quieted while waiting.
				if (!Dummy->IsEngaged() && Now - ActionTime > 1.5)
				{
					Self->Combat->PrimaryPressed();
					Self->Combat->PrimaryReleased();
					ActionTime = Now;
					return;
				}
				if (Dummy->IsWindingUp() && Dummy->RemainingWindupSec() > 0.35f && Self->Combat->Action() == ECalAction::None)
				{
					Self->Combat->Guard(true);
					SavedPulseSerial = Dummy->GetLastPulseSerial();
					SavedCharge = Self->Combat->Charge();
					SavedHp = Self->Hunt->Hp;
					SavedHitTime = Self->Hunt->LastHitTime;
					bArmed = true;
					ActionTime = Now;
				}
				else if (StageElapsed > DefaultStageLimitSec)
				{
					return Finish(false, FString::Printf(TEXT("never saw dummy windup for Kinetic Guard (state=%s)"), ACalyxTrainingDummy::StateName(Dummy->GetState())));
				}
				return;
			}

			// Capture spear guard + windup telegraph screenshot once shield is raised.
			if (Self->Combat->IsGuarding() && Dummy->Charge01() >= 0.64f)
			{
				CaptureShot(TEXT("spear_guard"));
			}

			// Wait for the pulse to fire and replicate HP/Charge/LastDamage.
			if (Dummy->GetLastPulseSerial() > SavedPulseSerial)
			{
				if (SubStep == 0)
				{
					ActionTime = Now;
					SubStep = 1;
					return;
				}
				if (Now - ActionTime < 0.25)
				{
					return;
				}
				Self->Combat->Guard(false);

				const int32 NewCharge = Self->Combat->Charge();
				const int32 ExpectedMinCharge = FMath::Min(CalyxWeapons::MaxCharge, SavedCharge + CalyxWeapons::Spear().Guard.BlockChargeGain);
				const bool bMitigated = Self->Hunt->LastHitTime > SavedHitTime && Self->Hunt->LastDamage > 0 && Self->Hunt->LastDamage <= 10;
				if (!bMitigated || NewCharge < ExpectedMinCharge)
				{
					return Finish(false, FString::Printf(
						TEXT("Kinetic Guard block check failed (lastDmg=%d hitTime=%.2f->%.2f charge=%d->%d expected>=%d hp=%d->%d)"),
						Self->Hunt->LastDamage, SavedHitTime, Self->Hunt->LastHitTime, SavedCharge, NewCharge, ExpectedMinCharge, SavedHp, Self->Hunt->Hp));
				}
				EnterStage(EStage::R1_EmpoweredSlam, Now);
			}
			else if (StageElapsed > DefaultStageLimitSec)
			{
				Self->Combat->Guard(false);
				return Finish(false, TEXT("timed out waiting for dummy pulse during Kinetic Guard"));
			}
			return;
		}

		case EStage::R1_EmpoweredSlam:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			if (SubStep == 0)
			{
				// Wait for guard release to settle, then cast Empowered Arc Slam (slot 2).
				if (Self->Combat->IsGuarding() || Self->Combat->Action() != ECalAction::None)
				{
					if (StageElapsed > 4.0)
					{
						return Finish(false, TEXT("stuck in guard/action before Empowered Arc Slam"));
					}
					return;
				}
				SavedCharge = Self->Combat->Charge();
				if (SavedCharge < CalyxWeapons::Get(ECalAction::Slam).EmpoweredChargeCost)
				{
					return Finish(false, FString::Printf(TEXT("insufficient Kinetic Charge (%d) for Empowered Arc Slam"), SavedCharge));
				}
				Self->Combat->SkillPressed(2);
				ActionTime = Now;
				SubStep = 1;
				return;
			}

			if (bSawSlamEmpowered && Self->Combat->Action() == ECalAction::None)
			{
				const int32 Cost = CalyxWeapons::Get(ECalAction::Slam).EmpoweredChargeCost;
				if (Self->Combat->Charge() > SavedCharge - Cost)
				{
					return Finish(false, FString::Printf(TEXT("Empowered Arc Slam did not spend charge (%d -> %d)"), SavedCharge, Self->Combat->Charge()));
				}
				if (!Dummy->IsExposed())
				{
					return Finish(false, TEXT("Empowered Arc Slam did not apply Exposed to Training Dummy"));
				}
				EnterStage(EStage::R1_DomeAndTaunt, Now);
			}
			else if (StageElapsed > 6.0)
			{
				return Finish(false, FString::Printf(TEXT("Empowered Arc Slam failed (saw=%d charge=%d->%d exposed=%d)"),
					bSawSlamEmpowered ? 1 : 0, SavedCharge, Self->Combat->Charge(), Dummy->IsExposed() ? 1 : 0));
			}
			return;
		}

		case EStage::R1_DomeAndTaunt:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			// Wait for partner to confirm dodge evasion and walk back beside Role 1 for Dome test.
			const bool bPartnerReady = HasChat(*State, TEXT("Clear. Coming back in."))
				&& Partner != nullptr
				&& FVector::Dist2D(Partner->GetActorLocation(), Self->GetActorLocation()) <= 330.f
				&& FVector::Dist2D(Partner->GetActorLocation(), DummyLoc) <= 320.f;
			if (SubStep == 0)
			{
				if (!bPartnerReady)
				{
					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, TEXT("timed out waiting for Role 2 to return beside Role 1 for Aegis Dome"));
					}
					return;
				}
				// Deploy Aegis Dome (slot 3, 3.5s duration, 450 cm radius). A partner who is back already leaves the slam's shared second running.
				if (Self->Combat->CooldownLeft(ECalAction::Dome) > 0.f) return;
				Self->Combat->SkillPressed(3);
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			if (SubStep == 1)
			{
				if (Self->Combat->DomeTimeLeft() > 2.0f && Self->Combat->Action() == ECalAction::None
					&& Self->Combat->CooldownLeft(ECalAction::Taunt) <= 0.f)
				{
					// Provoke immediate 1.15s pulse windup with Pulse Taunt (slot 1) while Dome has >2s left.
					SavedPulseSerial = Dummy->GetLastPulseSerial();
					SavedHp = Self->Hunt->Hp;
					SavedHitTime = Self->Hunt->LastHitTime;
					Self->Combat->SkillPressed(1);
					SendChat(*State, TEXT("Inside the dome!"));
					EnterStage(EStage::R1_WaitDomePulse, Now);
				}
				else if (Now - ActionTime > 6.0)
				{
					return Finish(false, FString::Printf(TEXT("Aegis Dome failed to deploy (domeLeft=%.2f)"), Self->Combat->DomeTimeLeft()));
				}
			}
			return;
		}

		case EStage::R1_WaitDomePulse:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			if (Self->Combat->DomeTimeLeft() > 0.2f && Dummy->IsWindingUp() && Dummy->Charge01() >= 0.35f)
			{
				CaptureShot(TEXT("dome_pulse"));
			}
			if (Dummy->GetLastPulseSerial() > SavedPulseSerial && HasChat(*State, TEXT("That held. Your shot.")))
			{
				if (!bSawTaunt)
				{
					return Finish(false, TEXT("Pulse Taunt did not record hit receipt"));
				}
				if (Self->Hunt->LastHitTime > SavedHitTime + 0.01f || Self->Hunt->Hp < SavedHp)
				{
					return Finish(false, FString::Printf(TEXT("Role 1 took damage inside Aegis Dome (hp=%d->%d)"), SavedHp, Self->Hunt->Hp));
				}
				EnterStage(EStage::SwapToBow, Now);
			}
			else if (StageElapsed > DefaultStageLimitSec)
			{
				return Finish(false, FString::Printf(TEXT("Dome pulse stage timed out (pulse=%u/%u sawTaunt=%d c2_dome_ok=%d domeLeft=%.2f)"),
					Dummy->GetLastPulseSerial(), SavedPulseSerial, bSawTaunt ? 1 : 0, HasChat(*State, TEXT("That held. Your shot.")) ? 1 : 0, Self->Combat->DomeTimeLeft()));
			}
			return;
		}

		case EStage::SwapToBow:
		case EStage::WalkToBowLine:
			break; // Handled in shared block below.

		case EStage::R1_BowWeakDraw:
		{
			AimAt(*PC, *Self, CrownPoint, true);
			if (SubStep == 0)
			{
				// Raise Bow zoom aim (Guard(true)) for 2.0x weakpoint crit multiplier.
				Self->Combat->Guard(true);
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			if (SubStep == 1)
			{
				if (Self->Combat->IsZoomAiming() || Now - ActionTime >= 0.20)
				{
					Self->Combat->PrimaryPressed();
					ActionTime = Now;
					SubStep = 2;
				}
				return;
			}
			if (SubStep == 2)
			{
				if (Self->Combat->Draw01() >= 0.9f)
				{
					CaptureShot(TEXT("bow_draw"));
				}
				// Use the replicated draw, as the HUD does. The request can arrive
				// during a shader stall and spend part of the hold in transit.
				if (Now - ActionTime > 2.5)
					return Finish(false, FString::Printf(TEXT("Bow draw stalled: drawing=%d draw=%.2f aim=%d"),
						Self->Combat->IsDrawing(), Self->Combat->Draw01(), Self->Combat->IsZoomAiming()));
				if (Self->Combat->Draw01() >= 0.95f && (!bRenderMode || CapturedShots.Contains(TEXT("bow_draw"))))
				{
					Self->Combat->PrimaryReleased();
					ActionTime = Now;
					SubStep = 3;
				}
				return;
			}
			if (SubStep == 3)
			{
				// Wait briefly before dropping zoom so ServerPrimaryReleased always resolves zoomed.
				if (Now - ActionTime >= 0.12)
				{
					Self->Combat->Guard(false);
					SubStep = 4;
				}
				return;
			}
			if (bSawBowWeakArrow)
			{
				EnterStage(EStage::R1_BowFrost, Now);
			}
			else if (StageElapsed > 6.0)
			{
				Self->Combat->Guard(false);
				return Finish(false, FString::Printf(TEXT("Zoomed full-draw crown weakpoint arrow did not register (dummyHp=%d)"), Dummy->GetHp()));
			}
			return;
		}

		case EStage::R1_BowFrost:
		{
			AimAt(*PC, *Self, BodyPoint, true);
			if (SubStep == 0 && Self->Combat->Action() == ECalAction::None && Self->Combat->CooldownLeft(ECalAction::Frost) <= 0.f)
			{
				Self->Combat->SkillPressed(1); // Frost Arrow
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			if (bSawFrost && Dummy->IsExposed())
			{
				EnterStage(EStage::R1_BowFireBurn, Now);
			}
			else if (StageElapsed > 6.0)
			{
				return Finish(false, FString::Printf(TEXT("Frost Arrow failed (sawFrost=%d exposed=%d)"), bSawFrost ? 1 : 0, Dummy->IsExposed() ? 1 : 0));
			}
			return;
		}

		case EStage::R1_BowFireBurn:
		{
			AimAt(*PC, *Self, BodyPoint, true);
			if (SubStep == 0 && Self->Combat->Action() == ECalAction::None && Self->Combat->CooldownLeft(ECalAction::Fire) <= 0.f)
			{
				Self->Combat->SkillPressed(0); // Fire Arrow
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			const bool bBurnProven = (FireInitialCount >= 1 && FireBurnTicks >= 2)
				|| (FireInitialCount >= 1 && FireBurnTicks >= 1 && Dummy->IsDown());
			if (bBurnProven)
			{
				SavedEpoch = Dummy->Epoch();
				EnterStage(EStage::R1_FinishDummyKo, Now);
			}
			else if (StageElapsed > 6.5)
			{
				return Finish(false, FString::Printf(TEXT("Fire Arrow burn DoT failed (init=%d burnTicks=%d dummyHp=%d)"),
					FireInitialCount, FireBurnTicks, Dummy->GetHp()));
			}
			return;
		}

		case EStage::R1_FinishDummyKo:
		{
			if (Dummy->IsDown())
			{
				CaptureShot(TEXT("dummy_down"));
				EnterStage(EStage::R1_WaitDummyRespawn, Now);
				return;
			}
			AimAt(*PC, *Self, CrownPoint, true);
			// Fire fully drawn crown arrows until Dummy drops to 0 HP.
			if (SubStep == 0 && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
			{
				Self->Combat->PrimaryPressed();
				ActionTime = Now;
				SubStep = 1;
			}
			else if (SubStep == 1 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
			{
				Self->Combat->PrimaryReleased();
				ActionTime = Now;
				SubStep = 2;
			}
			else if (SubStep == 2 && Now - ActionTime >= 0.35)
			{
				SubStep = 0;
			}
			if (StageElapsed > 12.0)
			{
				return Finish(false, FString::Printf(TEXT("failed to KO Training Dummy (hp=%d/%d)"), Dummy->GetHp(), Dummy->GetMaxHp()));
			}
			return;
		}

		case EStage::R1_WaitDummyRespawn:
		{
			AimAt(*PC, *Self, BodyPoint, true);
			if (!Dummy->IsDown() && Dummy->GetHp() == Dummy->GetMaxHp() && Dummy->Epoch() > SavedEpoch)
			{
				SavedDummyHp = Dummy->GetHp();
				SendChat(*State, TEXT("Crown is up again. Your turn."));
				EnterStage(EStage::R1_WaitRole2Bow, Now);
			}
			else if (StageElapsed > 8.5)
			{
				return Finish(false, FString::Printf(TEXT("Training Dummy did not respawn cleanly (down=%d hp=%d epoch=%u prevEpoch=%u)"),
					Dummy->IsDown() ? 1 : 0, Dummy->GetHp(), Dummy->Epoch(), SavedEpoch));
			}
			return;
		}

		case EStage::R1_WaitRole2Bow:
		{
			AimAt(*PC, *Self, BodyPoint, true);
			if (HasChat(*State, TEXT("Volley out.")))
			{
				if (Dummy->GetHp() >= SavedDummyHp)
				{
					return Finish(false, FString::Printf(TEXT("Role 1 did not observe Role 2 bow damage on Life 2 (hp=%d vs %d)"), Dummy->GetHp(), SavedDummyHp));
				}
				EnterStage(EStage::R1_ShockLunge, Now);
			}
			else if (StageElapsed > DefaultStageLimitSec)
			{
				return Finish(false, TEXT("timed out waiting for Role 2 Bow phase (c2_done)"));
			}
			return;
		}

		case EStage::R1_ShockLunge:
		{
			if (SubStep == 0)
			{
				if (Self->Combat->IsDrawing() || Self->Combat->IsZoomAiming())
				{
					Self->Combat->CancelInput();
				}
				// Ensure we launch Shock Lunge from ~4.1 m (strictly outside stationary 392 cm reach).
				if (FVector::Dist2D(Self->GetActorLocation(), DummyLoc) < 405.f)
				{
					// R1BowSpot is 415 cm from the dummy. A 15 cm stop tolerance
					// can park inside 405 forever, without proving the gap closer.
					MoveToward(*PC, *Self, R1BowSpot, 5.f);
					if (StageElapsed > 6.0)
					{
						return Finish(false, FString::Printf(TEXT("Role 1 could not reach the Shock Lunge line (dummy=%.1f cm, goal=%.1f cm)"),
							FVector::Dist2D(Self->GetActorLocation(), DummyLoc), FVector::Dist2D(Self->GetActorLocation(), R1BowSpot)));
					}
					return;
				}
				AimAt(*PC, *Self, BodyPoint, false);
				if (Self->Combat->Action() == ECalAction::None && !Self->Combat->IsSwapping())
				{
					if (Self->Weapon != ECalyxWeapon::Spear)
					{
						Self->SwapWeapon();
					}
					ActionTime = Now;
					SubStep = 1;
				}
				return;
			}

			AimAt(*PC, *Self, BodyPoint, false);

			if (SubStep == 1)
			{
				if (Self->Weapon == ECalyxWeapon::Spear
					&& !Self->Combat->IsSwapping()
					&& Self->Combat->Action() == ECalAction::None
					&& Self->Combat->SharedCooldownLeft() <= 0.f // the swap started it
					&& Now - ActionTime >= 0.58)
				{
					LungeStartPos = Self->GetActorLocation();
					LungeStartDistToDummy = FVector::Dist2D(LungeStartPos, DummyLoc);
					LungeAimDir = (DummyLoc - LungeStartPos).GetSafeNormal2D();
					SavedDummyHp = Dummy->GetHp();
					LungeHits = 0;
					LungeDamage = 0;
					bArmed = false;

					if (LungeStartDistToDummy < 395.f)
					{
						return Finish(false, FString::Printf(
							TEXT("Role 1 Shock Lunge started too close to prove gap closure (dist=%.0f < 395)"),
							LungeStartDistToDummy));
					}
					if (Self->Combat->CooldownLeft(ECalAction::Lunge) > 0.f)
					{
						return Finish(false, FString::Printf(
							TEXT("Shock Lunge unexpectedly on cooldown before test (cd=%.2f)"),
							Self->Combat->CooldownLeft(ECalAction::Lunge)));
					}

					Self->Combat->SkillPressed(0); // Skill 1: Shock Lunge
					ActionTime = Now;
					SubStep = 2;
				}
				else if (StageElapsed > 6.0)
				{
					return Finish(false, FString::Printf(
						TEXT("Role 1 swap back to Spear for Shock Lunge timed out (weapon=%d swapping=%d)"),
						static_cast<int32>(Self->Weapon), Self->Combat->IsSwapping() ? 1 : 0));
				}
				return;
			}

			if (SubStep == 2)
			{
				if (Self->Combat->Action() == ECalAction::Lunge
					|| Self->Combat->CooldownLeft(ECalAction::Lunge) > 0.f
					|| LungeHits > 0)
				{
					bArmed = true;
				}

				if (bArmed && Self->Combat->Action() == ECalAction::None && (Now - ActionTime) >= 0.70)
				{
					const FVector EndPos = Self->GetActorLocation();
					const float EndDistToDummy = FVector::Dist2D(EndPos, DummyLoc);
					LungeForwardMovedCm = static_cast<float>(FVector::DotProduct(EndPos - LungeStartPos, LungeAimDir));
					LungeClosedGapCm = LungeStartDistToDummy - EndDistToDummy;
					const float CdLeft = Self->Combat->CooldownLeft(ECalAction::Lunge);

					if (LungeForwardMovedCm < 110.f || LungeClosedGapCm < 110.f)
					{
						return Finish(false, FString::Printf(
							TEXT("Shock Lunge failed to move forward toward automaton (startDist=%.0f endDist=%.0f fwd=%.0f closed=%.0f)"),
							LungeStartDistToDummy, EndDistToDummy, LungeForwardMovedCm, LungeClosedGapCm));
					}
					if (EndDistToDummy < 90.f)
					{
						return Finish(false, FString::Printf(
							TEXT("Shock Lunge clipped too close to automaton (endDist=%.0f < 90)"),
							EndDistToDummy));
					}
					if (LungeHits != 1 || LungeDamage <= 0 || Dummy->GetHp() >= SavedDummyHp)
					{
						return Finish(false, FString::Printf(
							TEXT("Shock Lunge impact check failed (hits=%d dmg=%d dummyHp=%d->%d startDist=%.0f endDist=%.0f)"),
							LungeHits, LungeDamage, SavedDummyHp, Dummy->GetHp(), LungeStartDistToDummy, EndDistToDummy));
					}
					if (CdLeft < 2.5f)
					{
						return Finish(false, FString::Printf(
							TEXT("Shock Lunge cooldown check failed (cdLeft=%.2f)"),
							CdLeft));
					}

					SendChat(*State, TEXT("Good hunt."));
					EnterStage(EStage::WaitFinish, Now);
				}
				else if (StageElapsed > 10.0)
				{
					return Finish(false, FString::Printf(
						TEXT("Shock Lunge stage timed out (armed=%d hits=%d dmg=%d action=%d cd=%.2f dist=%.0f)"),
						bArmed ? 1 : 0, LungeHits, LungeDamage, static_cast<int32>(Self->Combat->Action()),
						Self->Combat->CooldownLeft(ECalAction::Lunge), FVector::Dist2D(Self->GetActorLocation(), DummyLoc)));
				}
			}
			return;
		}

		case EStage::WaitFinish:
		{
			if (HasChat(*State, TEXT("Good hunt.")) && Now - StageEntered >= 0.30)
			{
				return Finish(true, FString::Printf(
					TEXT("spear_combo+guard_block+empowered_slam+dome+taunt+swap+weak_bow+frost+fire_burn(%d)+ko_respawn(epoch=%u)+shock_lunge(fwd=%.0f,gap=%.0f,dmg=%d,hits=%d)"),
					FireBurnTicks, Dummy->Epoch(), LungeForwardMovedCm, LungeClosedGapCm, LungeDamage, LungeHits));
			}
			if (StageElapsed > 5.0)
			{
				return Finish(false, TEXT("timed out waiting for final chat echo (c1_done)"));
			}
			return;
		}

		default:
			break;
		}
	}

	// =========================================================================
	// ROLE 2 FLOW
	// =========================================================================
	if (Role == 2)
	{
		switch (Stage)
		{
		case EStage::R2_MoveToRing:
		{
			if (!HasChat(*State, TEXT("I will block the next pulse.")))
			{
				AimAt(*PC, *Self, BodyPoint, false);
				if (StageElapsed > DefaultStageLimitSec)
				{
					return Finish(false, TEXT("timed out waiting for Role 1 Spear combo (c1_block_ready)"));
				}
				return;
			}
			if (MoveToward(*PC, *Self, R2RingSpot, 30.f))
			{
				AimAt(*PC, *Self, BodyPoint, false);
				EnterStage(EStage::R2_DodgePulse, Now);
			}
			else if (StageElapsed > DefaultStageLimitSec)
			{
				return Finish(false, TEXT("Role 2 failed to walk into pulse ring"));
			}
			return;
		}

		case EStage::R2_DodgePulse:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			if (!bArmed)
			{
				// Wait for a fresh windup with enough remaining time to schedule a clean i-frame roll.
				if (Dummy->IsWindingUp() && Dummy->RemainingWindupSec() > 0.35f)
				{
					SavedPulseSerial = Dummy->GetLastPulseSerial();
					SavedHp = Self->Hunt->Hp;
					SavedHitTime = Self->Hunt->LastHitTime;
					bArmed = true;
					SubStep = 0;
				}
				else if (StageElapsed > DefaultStageLimitSec)
				{
					return Finish(false, FString::Printf(TEXT("Role 2 never saw windup for Dodge evade (state=%s)"), ACalyxTrainingDummy::StateName(Dummy->GetState())));
				}
				return;
			}

			if (SubStep == 0 && Dummy->IsWindingUp() && Dummy->RemainingWindupSec() <= 0.22f)
			{
				// Dodge tangentially inside the 370 cm pulse ring (~307 cm max dist) so evasion proves real i-frames, not leaving range.
				const FVector DodgeDir = (-DummyFwd * 0.55f + DummyRight * 0.835f).GetSafeNormal2D();
				Self->Dodge(DodgeDir);
				ActionTime = Now;
				SubStep = 1;
				return;
			}

			if (SubStep == 1 && Dummy->GetLastPulseSerial() > SavedPulseSerial)
			{
				// Capture distance right as the pulse lands before checking replication settle.
				if (FVector::Dist2D(Self->GetActorLocation(), DummyLoc) > Dummy->GetPulseRadiusCm())
				{
					return Finish(false, FString::Printf(TEXT("Role 2 dodged outside pulse radius (dist=%.0f > %.0f); i-frames unproven"),
						FVector::Dist2D(Self->GetActorLocation(), DummyLoc), Dummy->GetPulseRadiusCm()));
				}
				if (Now - ActionTime < 0.40)
				{
					return;
				}
				if (Self->Combat->Stamina01() > 0.98f)
				{
					return Finish(false, TEXT("Role 2 Dodge did not spend stamina on server"));
				}
				if (Self->Hunt->LastHitTime > SavedHitTime + 0.01f || Self->Hunt->Hp < SavedHp)
				{
					return Finish(false, FString::Printf(TEXT("Role 2 Dodge i-frame failed to evade pulse (hp=%d->%d lastDmg=%d)"),
						SavedHp, Self->Hunt->Hp, Self->Hunt->LastDamage));
				}
				SendChat(*State, TEXT("Clear. Coming back in."));
				EnterStage(EStage::R2_ReturnForDome, Now);
			}
			else if (StageElapsed > DefaultStageLimitSec)
			{
				return Finish(false, FString::Printf(TEXT("Role 2 timed out during Dodge evade (sub=%d pulse=%u/%u)"),
					SubStep, Dummy->GetLastPulseSerial(), SavedPulseSerial));
			}
			return;
		}

		case EStage::R2_ReturnForDome:
		{
			if (MoveToward(*PC, *Self, R2RingSpot, 35.f))
			{
				AimAt(*PC, *Self, BodyPoint, false);
				EnterStage(EStage::R2_VerifyDomeProtect, Now);
			}
			else if (StageElapsed > 8.0)
			{
				return Finish(false, TEXT("Role 2 failed to return to ally spot for Aegis Dome"));
			}
			return;
		}

		case EStage::R2_VerifyDomeProtect:
		{
			AimAt(*PC, *Self, BodyPoint, false);
			if (Self->Combat->IsInsideAnyDome())
			{
				bWasInsideDome = true;
			}
			if (!bArmed)
			{
				if (HasChat(*State, TEXT("Inside the dome!")) || (bWasInsideDome && Dummy->IsWindingUp()))
				{
					SavedPulseSerial = Dummy->GetLastPulseSerial();
					SavedHp = Self->Hunt->Hp;
					SavedHitTime = Self->Hunt->LastHitTime;
					bArmed = true;
				}
				else if (StageElapsed > DefaultStageLimitSec)
				{
					return Finish(false, TEXT("Role 2 timed out waiting for Role 1 Aegis Dome (c1_dome_up)"));
				}
				return;
			}

			if (Dummy->GetLastPulseSerial() > SavedPulseSerial)
			{
				if (SubStep == 0)
				{
					ActionTime = Now;
					SubStep = 1;
					return;
				}
				if (Now - ActionTime < 0.25)
				{
					return;
				}
				if (!bWasInsideDome)
				{
					return Finish(false, TEXT("Role 2 was never detected inside ally Aegis Dome"));
				}
				if (Self->Hunt->LastHitTime > SavedHitTime + 0.01f || Self->Hunt->Hp < SavedHp)
				{
					return Finish(false, FString::Printf(TEXT("Role 2 took damage inside ally Aegis Dome (hp=%d->%d lastDmg=%d)"),
						SavedHp, Self->Hunt->Hp, Self->Hunt->LastDamage));
				}
				SendChat(*State, TEXT("That held. Your shot."));
				EnterStage(EStage::SwapToBow, Now);
			}
			else if (StageElapsed > DefaultStageLimitSec)
			{
				return Finish(false, FString::Printf(TEXT("Role 2 timed out waiting for Dome pulse (inside=%d pulse=%u/%u)"),
					bWasInsideDome ? 1 : 0, Dummy->GetLastPulseSerial(), SavedPulseSerial));
			}
			return;
		}

		case EStage::SwapToBow:
		case EStage::WalkToBowLine:
			break; // Handled in shared block below.

		case EStage::R2_WaitLife2:
		{
			AimAt(*PC, *Self, CrownPoint, true);
			if (Partner && Partner->Weapon == ECalyxWeapon::Bow)
			{
				bPartnerSawBow = true;
			}
			if (HasChat(*State, TEXT("Crown is up again. Your turn.")) && !Dummy->IsDown() && Dummy->GetHp() >= 400)
			{
				if (!bPartnerSawBow)
				{
					return Finish(false, TEXT("Role 2 never observed Role 1 weapon swap to Bow"));
				}
				SavedDummyHp = Dummy->GetHp();
				EnterStage(EStage::R2_BowTearblast, Now);
			}
			else if (StageElapsed > 26.0)
			{
				return Finish(false, FString::Printf(TEXT("Role 2 timed out waiting for Role 1 Bow + KO/Respawn (c1_bow_go=%d down=%d hp=%d)"),
					HasChat(*State, TEXT("Crown is up again. Your turn.")) ? 1 : 0, Dummy->IsDown() ? 1 : 0, Dummy->GetHp()));
			}
			return;
		}

		case EStage::R2_BowTearblast:
		{
			AimAt(*PC, *Self, CrownPoint, true);
			if (SubStep == 0 && Self->Combat->Action() == ECalAction::None && Self->Combat->CooldownLeft(ECalAction::Tear) <= 0.f)
			{
				Self->Combat->SkillPressed(2); // Tearblast Shot
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			if (TearHits >= 2 && bSawTearBlast && Dummy->IsExposed())
			{
				EnterStage(EStage::R2_BowVolley, Now);
			}
			else if (StageElapsed > 6.5)
			{
				return Finish(false, FString::Printf(TEXT("Tearblast Shot failed (hits=%d weak=%d delayedBlast=%d exposed=%d)"),
					TearHits, bSawTearWeak ? 1 : 0, bSawTearBlast ? 1 : 0, Dummy->IsExposed() ? 1 : 0));
			}
			return;
		}

		case EStage::R2_BowVolley:
		{
			AimAt(*PC, *Self, BodyPoint, true);
			if (SubStep == 0 && Self->Combat->Action() == ECalAction::None && Self->Combat->CooldownLeft(ECalAction::Volley) <= 0.f)
			{
				SavedDummyHp = Dummy->GetHp();
				Self->Combat->SkillPressed(3); // Volley Rain (3 arrows)
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			if (VolleyHits >= CalyxWeapons::VolleyShotCount && Dummy->GetHp() < SavedDummyHp && Now - ActionTime >= 0.35)
			{
				SendChat(*State, TEXT("Volley out."));
				EnterStage(EStage::WaitFinish, Now);
			}
			else if (StageElapsed > 6.0)
			{
				return Finish(false, FString::Printf(TEXT("Volley Rain failed (volleyHits=%d dummyHp=%d->%d)"),
					VolleyHits, SavedDummyHp, Dummy->GetHp()));
			}
			return;
		}

		case EStage::WaitFinish:
		{
			if (!bPartnerLungeArmed && Partner)
			{
				PartnerLungeStartDist = FVector::Dist2D(Partner->GetActorLocation(), DummyLoc);
				SavedDummyHp = Dummy->GetHp();
				PartnerLastDummyHitId = Dummy->GetLastHitId();
				PartnerLungeDummyHits = 0;
				PartnerLungeDamage = 0;
				PartnerLungeMaxClosedGap = 0.f;
				bPartnerSawSpearReturn = false;
				bPartnerSawLungeAction = false;
				bPartnerLungeArmed = true;
			}

			if (bPartnerLungeArmed && Partner)
			{
				const float PartnerDist = FVector::Dist2D(Partner->GetActorLocation(), DummyLoc);
				if (Partner->Weapon == ECalyxWeapon::Spear)
				{
					if (!bPartnerSawSpearReturn)
					{
						bPartnerSawSpearReturn = true;
						SavedDummyHp = Dummy->GetHp();
					}
				}
				else if (!bPartnerSawSpearReturn && PartnerDist > PartnerLungeStartDist)
				{
					// Capture pre-lunge peak distance if partner stepped slightly back to the 4.1m line.
					PartnerLungeStartDist = PartnerDist;
				}
				if (Partner->Combat && Partner->Combat->Action() == ECalAction::Lunge)
				{
					bPartnerSawLungeAction = true;
				}
				if (bPartnerSawSpearReturn)
				{
					PartnerLungeMaxClosedGap = FMath::Max(PartnerLungeMaxClosedGap, PartnerLungeStartDist - PartnerDist);
				}

				const uint32 CurHitId = Dummy->GetLastHitId();
				if (CurHitId > PartnerLastDummyHitId)
				{
					PartnerLastDummyHitId = CurHitId;
					if (Dummy->GetLastHitAction() == ECalAction::Lunge && Dummy->GetLastHitDamage() > 0)
					{
						++PartnerLungeDummyHits;
						PartnerLungeDamage += Dummy->GetLastHitDamage();
					}
				}
			}

			if (HasChat(*State, TEXT("Good hunt.")))
			{
				if (!bPartnerSawSpearReturn)
				{
					return Finish(false, TEXT("Role 2 never observed Role 1 swap back to Spear for Shock Lunge"));
				}
				if (PartnerLungeMaxClosedGap < 100.f)
				{
					return Finish(false, FString::Printf(
						TEXT("Role 2 did not observe Role 1 Shock Lunge movement (startDist=%.0f maxClosed=%.0f)"),
						PartnerLungeStartDist, PartnerLungeMaxClosedGap));
				}
				if (PartnerLungeDummyHits != 1 || PartnerLungeDamage <= 0 || Dummy->GetHp() >= SavedDummyHp)
				{
					return Finish(false, FString::Printf(
						TEXT("Role 2 did not observe single Shock Lunge hit on automaton (hits=%d dmg=%d hp=%d->%d)"),
						PartnerLungeDummyHits, PartnerLungeDamage, SavedDummyHp, Dummy->GetHp()));
				}
				return Finish(true, FString::Printf(
					TEXT("dodge_evade+ally_dome_protect+swap+tearblast(hits=%d,weak=%d)+volley(%d)+partner_lunge(gap=%.0f,dmg=%d,hits=%d,act=%d)"),
					TearHits, bSawTearWeak ? 1 : 0, VolleyHits, PartnerLungeMaxClosedGap, PartnerLungeDamage, PartnerLungeDummyHits, bPartnerSawLungeAction ? 1 : 0));
			}
			if (StageElapsed > 12.0)
			{
				return Finish(false, FString::Printf(
					TEXT("Role 2 timed out waiting for Role 1 completion (c1_done, spear=%d gap=%.0f hits=%d)"),
					bPartnerSawSpearReturn ? 1 : 0, PartnerLungeMaxClosedGap, PartnerLungeDummyHits));
			}
			return;
		}

		default:
			break;
		}
	}

	// =========================================================================
	// SHARED STAGES: SwapToBow & WalkToBowLine
	// =========================================================================
	if (Stage == EStage::SwapToBow)
	{
		AimAt(*PC, *Self, BodyPoint, false);
		if (SubStep == 0 && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsSwapping())
		{
			Self->SwapWeapon();
			ActionTime = Now;
			SubStep = 1;
			return;
		}
		if (SubStep == 1 && Self->Weapon == ECalyxWeapon::Bow && !Self->Combat->IsSwapping())
		{
			EnterStage(EStage::WalkToBowLine, Now);
		}
		else if (StageElapsed > 6.0)
		{
			return Finish(false, FString::Printf(TEXT("Weapon swap to Bow failed (weapon=%d swapping=%d)"),
				static_cast<int32>(Self->Weapon), Self->Combat->IsSwapping() ? 1 : 0));
		}
		return;
	}

	if (Stage == EStage::WalkToBowLine)
	{
		if (Partner && Partner->Weapon == ECalyxWeapon::Bow)
		{
			bPartnerSawBow = true;
		}
		const FVector Dest = (Role == 1) ? R1BowSpot : R2BowSpot;
		if (MoveToward(*PC, *Self, Dest, 35.f))
		{
			AimAt(*PC, *Self, CrownPoint, true);
			if (Role == 1)
			{
				if (!bPartnerSawBow && StageElapsed < 4.0)
				{
					return; // Wait briefly to confirm remote partner's replicated swap to Bow.
				}
				if (!bPartnerSawBow)
				{
					return Finish(false, TEXT("Role 1 never observed Role 2 weapon swap to Bow"));
				}
				EnterStage(EStage::R1_BowWeakDraw, Now);
			}
			else
			{
				EnterStage(EStage::R2_WaitLife2, Now);
			}
		}
		else if (StageElapsed > 8.0)
		{
			return Finish(false, TEXT("failed to walk back to bow line"));
		}
	}
}

#endif // WITH_EDITOR
