#include "CalyxReturnCheck.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxDebugComponent.h"
#include "CalyxFitting.h"
#include "CalyxGuestSession.h"
#include "CalyxSocial.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ScrapHound.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	constexpr double StartupWaitLimitSec = 55.0;
	constexpr double ActiveCheckLimitSec = 85.0;
	constexpr uint8 BothFittingPieces = 3; // Crown (1) | Guards (2)

	const FVector HoundHome(300.f, 0.f, 0.f);
	const FVector R1BowSpot(-550.f, -320.f, 0.f);
	const FVector R2BowSpot(-550.f, 320.f, 0.f);

	// Proven collision-free waypoints from CalyxRouteCheck (clearing -> stone gate -> loom terrace).
	const FVector2D LoomOutbound[] = {
		{ -805.0, -808.0 },
		{  165.0, -1330.0 },
		{  317.0, -1610.0 },
		{  330.0, -1830.0 },
		{  303.0, -2010.0 },
		{  200.0, -2260.0 },
		{  200.0, -2618.0 },
		{  176.0, -2840.0 },
	};

	// Retrace out of the terrace through the same stone gate back to Role 1's bow position.
	const FVector2D LoomReturn[] = {
		{  200.0, -2570.0 },
		{  206.0, -2225.0 },
		{  312.0, -1950.0 },
		{  330.0, -1645.0 },
		{  165.0, -1330.0 },
		{ -805.0,  -808.0 },
		{ -550.0,  -320.0 },
	};
}

FCalyxReturnCheck::FCalyxReturnCheck(int32 InRole)
	: Role(InRole)
	, ProcessStarted(FPlatformTime::Seconds())
	, StageEntered(ProcessStarted)
{
}

void FCalyxReturnCheck::Finish(bool bPassed, const FString& Detail)
{
	if (Stage == EStage::Done)
	{
		return;
	}
	UE_LOG(LogCalyx, Display, TEXT("RETURNCHECK %s role=%d stage=%d %s"),
		bPassed ? TEXT("PASS") : TEXT("FAIL"), Role, static_cast<int32>(Stage), *Detail);
	Stage = EStage::Done;
	FPlatformMisc::RequestExit(false);
}

void FCalyxReturnCheck::EnterStage(EStage NextStage, double Now)
{
	Stage = NextStage;
	StageEntered = Now;
	ActionTime = 0.0;
	AimLockedAt = 0.0;
	SubStep = 0;
	WaypointIndex = 0;
}

FRotator FCalyxReturnCheck::SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint)
{
	// Matches CalyxStrikes.cpp: Sight = Origin + (0,0,55) + Right*48 + Up*22.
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

FVector FCalyxReturnCheck::HoundTorsoWorld(const AScrapHound& Hound)
{
	return Hound.GetActorTransform().TransformPosition(FVector(0.f, 0.f, 95.f));
}

FVector FCalyxReturnCheck::TrailheadForSeat(uint8 Seat)
{
	const int32 Slot = (Seat % 2) ? (Seat + 1) / 2 : -static_cast<int32>(Seat) / 2;
	const FRotator Facing(0.f, Slot * 18.f, 0.f);
	return FVector(300.f, 0.f, 95.f) - Facing.Vector() * 1250.f;
}

FString FCalyxReturnCheck::ResolveServerAddress(const UWorld* World)
{
	if (World)
	{
		if (const UNetDriver* Driver = World->GetNetDriver())
		{
			if (const UNetConnection* Conn = Driver->ServerConnection.Get())
			{
				if (!Conn->URL.Host.IsEmpty() && Conn->URL.Port > 0)
				{
					return FString::Printf(TEXT("%s:%d"), *Conn->URL.Host, Conn->URL.Port);
				}
			}
		}
		if (!World->URL.Host.IsEmpty() && World->URL.Port > 0)
		{
			return FString::Printf(TEXT("%s:%d"), *World->URL.Host, World->URL.Port);
		}
	}
	return UCalyxGuestSession::LocalServer();
}

AScrapHound* FCalyxReturnCheck::FindHound(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	// Actor order can differ between a host and a client. This trip uses the ford.
	AScrapHound* Best = nullptr;
	double Gap = 3000.0;
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		if (!IsValid(*It) || It->IsActorBeingDestroyed()) continue;
		const double D = FVector::Dist2D(It->GetActorLocation(), HoundHome);
		if (D < Gap) { Best = *It; Gap = D; }
	}
	return Best;
}

ACalyxCharacter* FCalyxReturnCheck::FindPartner(UWorld* World, const ACalyxCharacter& Self)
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

void FCalyxReturnCheck::AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint) const
{
	PC.SetControlRotation(SolveOverShoulderAim(Self.GetActorLocation(), TargetPoint));
}

bool FCalyxReturnCheck::MoveToward(ACalyxController& PC, ACalyxCharacter& Self, const FVector& Target, float ToleranceCm, bool bSlowApproach)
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
	const float Scale = (bSlowApproach && Dist <= 70.f) ? (185.f / 550.f) : 1.f;
	Self.AddMovementInput(Dir, Scale);
	return false;
}

void FCalyxReturnCheck::KiteFromHound(ACalyxController& PC, ACalyxCharacter& Self, const AScrapHound& Hound, const FVector& AvoidSpot, bool bPreferNorthEast)
{
	const FVector At = Self.GetActorLocation();
	const FVector HoundLoc = Hound.GetActorLocation();
	const FVector AwayFromHound = FVector(At.X - HoundLoc.X, At.Y - HoundLoc.Y, 0.f).GetSafeNormal2D();
	const float DistToHound = FVector::Dist2D(At, HoundLoc);

	// Stay inside the flat central clearing (well within 1550 cm leash) while orbiting faster than the Hound (550 vs 435 cm/s).
	const FVector FromHome = FVector(At.X - HoundHome.X, At.Y - HoundHome.Y, 0.f);
	const float HomeDist = FromHome.Size();
	const FVector Radial = HomeDist > 10.f ? (FromHome / HomeDist) : FVector(0.f, 1.f, 0.f);
	const FVector TanCCW(-Radial.Y, Radial.X, 0.f);
	const FVector TanCW(Radial.Y, -Radial.X, 0.f);

	// Pick the orbital direction that opens distance from both the Hound and Role 1's paused spot.
	auto ScoreDir = [&](const FVector& Candidate)
	{
		const FVector Probe = At + Candidate * 320.f;
		float Score = FVector::Dist2D(Probe, HoundLoc);
		if (!AvoidSpot.IsZero())
		{
			Score += FMath::Min(FVector::Dist2D(Probe, AvoidSpot), 750.f) * 0.45f;
		}
		if (bPreferNorthEast)
		{
			// Bias toward +X/+Y clearing so the corpse drops far from west trailhead spawns.
			Score += (Probe.X - HoundHome.X) * 0.15f + Probe.Y * 0.25f;
		}
		return Score;
	};
	const FVector OrbitTan = (ScoreDir(TanCCW) >= ScoreDir(TanCW)) ? TanCCW : TanCW;

	constexpr float DesiredOrbitR = 760.f;
	const float RadialPull = FMath::Clamp((DesiredOrbitR - HomeDist) / 300.f, -0.85f, 0.85f);
	FVector MoveDir = (OrbitTan + Radial * RadialPull + AwayFromHound * (DistToHound < 540.f ? 0.9f : 0.25f)).GetSafeNormal2D();
	if (MoveDir.IsNearlyZero())
	{
		MoveDir = AwayFromHound.IsNearlyZero() ? FVector(0.f, 1.f, 0.f) : AwayFromHound;
	}

	// Emergency dodge if the Hound manages to wind up in close range.
	if (DistToHound < 340.f && Hound.GetPhase() == EScrapHoundPhase::Windup && Hound.Windup01() >= 0.60f && Self.Combat->CanDodge())
	{
		Self.Dodge(MoveDir);
		return;
	}

	FRotator Face = MoveDir.Rotation();
	Face.Pitch = -8.f;
	Face.Roll = 0.f;
	PC.SetControlRotation(Face);
	Self.AddMovementInput(MoveDir, 1.f);
}

void FCalyxReturnCheck::SendParty(ACalyxPlayerState& State, const TCHAR* Token)
{
	const FString Key(Token);
	if (SentTokens.Contains(Key))
	{
		return;
	}
	SentTokens.Add(Key);
	ECalyxChatChannel OutChannel = ECalyxChatChannel::Party;
	State.SubmitChatInput(FString::Printf(TEXT("/party %s"), Token), ECalyxChatChannel::Party, OutChannel);
}

bool FCalyxReturnCheck::HasChat(const ACalyxPlayerState& State, const TCHAR* Token) const
{
	const TArray<FCalyxChatMessage> History = State.GetVisibleChatHistory();
	return History.ContainsByPredicate([Token](const FCalyxChatMessage& Msg)
	{
		return Msg.Text == Token;
	});
}

void FCalyxReturnCheck::DrainHoundImpacts(const ACalyxCharacter& Self, const AScrapHound& Hound)
{
	const TArray<FCalyxImpact>& Receipts = Self.RecentImpacts();
	for (const FCalyxImpact& Imp : Receipts)
	{
		if (Imp.Serial <= LastImpactSerial)
		{
			continue;
		}
		LastImpactSerial = Imp.Serial;
		if (Imp.Target.Get() == &Hound && Imp.Amount > 0)
		{
			++HoundHitsLanded;
		}
	}
}

void FCalyxReturnCheck::Step(UCalyxGuestSession& Session)
{
	if (Stage == EStage::Done)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (ActiveStarted <= 0.0)
	{
		if (Now - ProcessStarted > StartupWaitLimitSec)
		{
			return Finish(false, FString::Printf(TEXT("timed out waiting %.0fs for initial guest sync"), StartupWaitLimitSec));
		}
	}
	else if (Now - ActiveStarted > ActiveCheckLimitSec)
	{
		return Finish(false, FString::Printf(TEXT("timed out after %.1fs in stage=%d"), Now - ActiveStarted, static_cast<int32>(Stage)));
	}

	ACalyxController* PC = Cast<ACalyxController>(Session.GetFirstLocalPlayerController());
	if (!PC)
	{
		return;
	}

	// Role 1 deliberate disconnect -> brief standalone pause -> rejoin same server port.
	if (Role == 1 && Stage == EStage::R1_WaitStandaloneReconnect)
	{
		if (PC->GetNetMode() == NM_Standalone)
		{
			if (StandaloneEnteredAt <= 0.0)
			{
				StandaloneEnteredAt = Now;
			}
			if (Now - AwayAt >= 1.5 && Now - StandaloneEnteredAt >= 0.35)
			{
				EnterStage(EStage::R1_WaitReconnected, Now);
				PC->ClientTravel(ReconnectAddress, TRAVEL_Absolute);
			}
		}
		else if (Now - StageEntered > 10.0)
		{
			return Finish(false, TEXT("OpenLevel did not reach NM_Standalone for deliberate disconnect"));
		}
		return;
	}

	if (PC->GetNetMode() != NM_Client || !Session.Handle().IsValid())
	{
		return;
	}

	UWorld* World = PC->GetWorld();
	ACalyxPlayerState* State = PC->GetPlayerState<ACalyxPlayerState>();
	ACalyxCharacter* Self = Cast<ACalyxCharacter>(PC->GetPawn());
	if (!World || !State || !Self || State->GetGuestId().IsEmpty() || !Self->IsLocallyControlled()
		|| !Self->Combat || !Self->Hunt || !Self->Fitting)
	{
		return;
	}

	AScrapHound* Hound = FindHound(World);
	if (!Hound)
	{
		return;
	}

	// Guard against falling out of the map on any movement stage.
	const float CurrentZ = Self->GetActorLocation().Z;
	if (CurrentZ < -400.f || CurrentZ > 950.f)
	{
		return Finish(false, FString::Printf(TEXT("character out of vertical bounds pos=%s"), *Self->GetActorLocation().ToCompactString()));
	}

	DrainHoundImpacts(*Self, *Hound);

	ACalyxCharacter* Partner = FindPartner(World, *Self);
	const TArray<FCalyxRosterEntry> Roster = State->GetRoster();
	const double StageElapsed = Now - StageEntered;

	// =========================================================================
	// STAGE 0: Profile sync + Bow equip
	// =========================================================================
	if (Stage == EStage::WaitProfileSync)
	{
		if (!bProfileRequested)
		{
			bProfileRequested = true;
			State->ServerRequestGuestProfile(
				Role == 1 ? TEXT("Kestrel") : TEXT("Rowan"),
				Role == 1 ? TEXT("Amber") : TEXT("amber"));
			if (Self->Weapon != ECalyxWeapon::Bow)
			{
				Self->SwapWeapon();
			}
			return;
		}

		bool bSawKestrel = false;
		bool bSawRowan = false;
		int32 PartyCount = 0;
		for (const FCalyxRosterEntry& Entry : Roster)
		{
			if (Entry.DisplayName == TEXT("Kestrel")) bSawKestrel = true;
			if (Entry.DisplayName == TEXT("Rowan")) bSawRowan = true;
			if (Entry.PartyLabel.Equals(TEXT("amber"), ESearchCase::IgnoreCase))
			{
				++PartyCount;
				if (!Entry.bIsSelf)
				{
					PartnerGuestId = Entry.GuestId;
				}
			}
		}

		if (Roster.Num() != 2 || !bSawKestrel || !bSawRowan || PartyCount != 2 || PartnerGuestId.IsEmpty())
		{
			return;
		}
		if (Self->Weapon != ECalyxWeapon::Bow || Self->Combat->IsSwapping())
		{
			if (StageElapsed > 6.0 && !Self->Combat->IsSwapping())
			{
				Self->SwapWeapon();
			}
			return;
		}
		if (Self->Hunt->bHasMantle || Self->Fitting->WornPieces() != 0)
		{
			return Finish(false, FString::Printf(TEXT("unexpected initial state mantle=%d worn=%u"),
				Self->Hunt->bHasMantle ? 1 : 0, Self->Fitting->WornPieces()));
		}

		OriginalId = State->GetGuestId();
		OriginalName = State->GetGuestDisplayName();
		OriginalParty = State->GetPartyLabel();
		OriginalSeat = Self->Seat;
		ActiveStarted = Now;
		EnterStage(Role == 1 ? EStage::R1_WalkToLoom : EStage::R2_WaitPartnerFitting, Now);
		return;
	}

	// =========================================================================
	// ROLE 1 FLOW
	// =========================================================================
	if (Role == 1)
	{
		switch (Stage)
		{
		case EStage::R1_WalkToLoom:
		{
			const int32 LastIdx = UE_ARRAY_COUNT(LoomOutbound) - 1;
			const bool bFinalPoint = (WaypointIndex >= LastIdx);
			const FVector2D& Pt = LoomOutbound[FMath::Min(WaypointIndex, LastIdx)];
			const FVector Target(Pt.X, Pt.Y, 0.f);

			const bool bReached = MoveToward(*PC, *Self, Target, bFinalPoint ? 25.f : 48.f, bFinalPoint)
				|| (bFinalPoint && Self->Fitting->InRange() && FVector::Dist2D(Self->GetActorLocation(), Target) <= 40.f);
			if (bReached)
			{
				if (!bFinalPoint)
				{
					++WaypointIndex;
					ActionTime = Now;
				}
				else if (Self->Fitting->InRange())
				{
					EnterStage(EStage::R1_WearFitting, Now);
				}
			}
			else if (StageElapsed > 20.0)
			{
				return Finish(false, FString::Printf(TEXT("failed to reach Loom waypoint %d pos=%s"),
					WaypointIndex, *Self->GetActorLocation().ToCompactString()));
			}
			return;
		}

		case EStage::R1_WearFitting:
		{
			if (SubStep == 0)
			{
				if (!Self->Fitting->Open())
				{
					if (StageElapsed > 3.0)
					{
						return Finish(false, TEXT("Loom fitting failed to open on terrace"));
					}
					return;
				}
				Self->Fitting->Toggle(1); // Crown
				Self->Fitting->Toggle(2); // Guards
				Self->Fitting->Close(true);
				ActionTime = Now;
				SubStep = 1;
				return;
			}
			if (!Self->Fitting->IsPending() && !Self->Fitting->IsPreviewing())
			{
				if (Self->Fitting->WornPieces() != BothFittingPieces || !Self->Fitting->ShowsCrown() || !Self->Fitting->ShowsGuards())
				{
					return Finish(false, FString::Printf(TEXT("Loom wear rejected (worn=%u)"), Self->Fitting->WornPieces()));
				}
				SendParty(*State, TEXT("r1_loom_worn"));
				EnterStage(EStage::R1_ReturnToClearing, Now);
				return;
			}
			if (StageElapsed > 6.0)
			{
				return Finish(false, TEXT("timed out waiting for server Loom wear confirmation"));
			}
			return;
		}

		case EStage::R1_ReturnToClearing:
		{
			const int32 LastIdx = UE_ARRAY_COUNT(LoomReturn) - 1;
			if (WaypointIndex <= LastIdx)
			{
				const bool bFinalPoint = (WaypointIndex == LastIdx);
				const FVector2D& Pt = LoomReturn[WaypointIndex];
				const FVector Target(Pt.X, Pt.Y, 0.f);
				if (MoveToward(*PC, *Self, Target, bFinalPoint ? 35.f : 48.f, bFinalPoint))
				{
					++WaypointIndex;
					ActionTime = Now;
				}
				else if (StageElapsed > 20.0)
				{
					return Finish(false, FString::Printf(TEXT("failed returning from Loom at wp=%d pos=%s"),
						WaypointIndex, *Self->GetActorLocation().ToCompactString()));
				}
				return;
			}

			// Wait for Role 2's fitting confirmation and the Hound to count two players.
			AimAt(*PC, *Self, HoundTorsoWorld(*Hound));
			const bool bScaledForTwo = (Hound->ScaledPlayers() >= 2);
			if (HasChat(*State, TEXT("r2_saw_fit")) && (bScaledForTwo || Now - ActionTime > 2.0))
			{
				if (!bScaledForTwo)
				{
					return Finish(false, FString::Printf(TEXT("Hound did not scale for 2 players (counts %d, maxHp=%d)"),
						Hound->ScaledPlayers(), Hound->MaxHp));
				}
				SendParty(*State, TEXT("r1_fight_ready"));
				EnterStage(EStage::R1_PreDropHit, Now);
			}
			else if (StageElapsed > 24.0)
			{
				return Finish(false, FString::Printf(TEXT("timed out waiting for r2_saw_fit/scaling (sawFit=%d maxHp=%d)"),
					HasChat(*State, TEXT("r2_saw_fit")) ? 1 : 0, Hound->MaxHp));
			}
			return;
		}

		case EStage::R1_PreDropHit:
		{
			if (Hound->IsDead())
			{
				return Finish(false, TEXT("Hound died before Role 1 disconnected"));
			}
			const FVector Torso = HoundTorsoWorld(*Hound);
			const float DistToHound = FVector::Dist2D(Self->GetActorLocation(), Hound->GetActorLocation());

			if (HoundHitsLanded < 1)
			{
				if (DistToHound < 480.f)
				{
					KiteFromHound(*PC, *Self, *Hound, FVector::ZeroVector, false);
					AimLockedAt = 0.0;
					return;
				}
				AimAt(*PC, *Self, Torso);
				if (AimLockedAt <= 0.0)
				{
					AimLockedAt = Now;
				}
				// Hold aim briefly so ControlRotation replicates under simulated lag before releasing.
				if (SubStep == 0 && Now - AimLockedAt >= 0.25 && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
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
				else if (SubStep == 2 && Now - ActionTime >= 0.85)
				{
					SubStep = 0;
				}
				if (StageElapsed > 12.0)
				{
					return Finish(false, FString::Printf(TEXT("Role 1 failed to land pre-drop bow hit (houndHp=%d/%d)"), Hound->Hp, Hound->MaxHp));
				}
				return;
			}

			// Role 1 landed a real bow hit. Coordinate with Role 2, wait for echo, then drop cleanly.
			SendParty(*State, TEXT("r1_hit_ready"));
			if (DistToHound < 460.f)
			{
				KiteFromHound(*PC, *Self, *Hound, FVector::ZeroVector, false);
			}
			else
			{
				AimAt(*PC, *Self, Torso);
			}

			if (HasChat(*State, TEXT("r1_hit_ready")) && HasChat(*State, TEXT("r2_hit_ready")))
			{
				if (Hound->IsDead() || Hound->Hp >= Hound->MaxHp)
				{
					return Finish(false, FString::Printf(TEXT("invalid Hound state before drop (dead=%d hp=%d/%d)"),
						Hound->IsDead() ? 1 : 0, Hound->Hp, Hound->MaxHp));
				}
				OriginalSpot = Self->GetActorLocation();
				PreDropHandle = Session.Handle();
				ReconnectAddress = ResolveServerAddress(World);
				AwayAt = Now;
				StandaloneEnteredAt = 0.0;
				Session.Remember(State);
				EnterStage(EStage::R1_WaitStandaloneReconnect, Now);
				UGameplayStatics::OpenLevel(PC, FName(TEXT("/Game/Calyx/Clearing")), true);
				return;
			}
			if (StageElapsed > 14.0)
			{
				return Finish(false, FString::Printf(TEXT("timed out waiting for Role 2 pre-drop hit (r1=%d r2=%d)"),
					HasChat(*State, TEXT("r1_hit_ready")) ? 1 : 0, HasChat(*State, TEXT("r2_hit_ready")) ? 1 : 0));
			}
			return;
		}

		case EStage::R1_WaitReconnected:
		{
			// Wait until ClientGuestJoined supplies a fresh reservation handle and restored PlayerState replicates.
			if (Session.Handle() == PreDropHandle)
			{
				if (StageElapsed > 14.0)
				{
					return Finish(false, TEXT("timed out waiting for guest rejoin handshake"));
				}
				return;
			}
			if (State->GetGuestId() != OriginalId && StageElapsed > 3.0)
			{
				return Finish(false, FString::Printf(TEXT("server did not resume original GuestId (expected=%s got=%s)"),
					*OriginalId, *State->GetGuestId()));
			}
			if (State->GetPartyLabel().IsEmpty())
			{
				if (StageElapsed > 14.0)
				{
					return Finish(false, TEXT("timed out waiting for restored party replication after reconnect"));
				}
				return;
			}

			// Allow UCalyxGuestSession::RestoreChat a brief tick to flush remembered chat once GuestId matches.
			if (!HasChat(*State, TEXT("r1_hit_ready")))
			{
				if (StageElapsed > 14.0)
				{
					return Finish(false, TEXT("remembered party chat missing after reconnect"));
				}
				return;
			}

			if (State->GetGuestId() != OriginalId
				|| State->GetGuestDisplayName() != OriginalName
				|| !State->GetPartyLabel().Equals(OriginalParty, ESearchCase::IgnoreCase)
				|| Self->Seat != OriginalSeat)
			{
				return Finish(false, FString::Printf(TEXT("identity/seat changed across reconnect id=%s/%s name=%s/%s party=%s/%s seat=%u/%u"),
					*State->GetGuestId(), *OriginalId, *State->GetGuestDisplayName(), *OriginalName,
					*State->GetPartyLabel(), *OriginalParty, Self->Seat, OriginalSeat));
			}
			if (Self->Weapon != ECalyxWeapon::Bow)
			{
				return Finish(false, FString::Printf(TEXT("Bow weapon not preserved across reconnect (weapon=%d)"), static_cast<int32>(Self->Weapon)));
			}
			if (Self->Fitting->WornPieces() != BothFittingPieces || !Self->Fitting->ShowsCrown() || !Self->Fitting->ShowsGuards())
			{
				return Finish(false, FString::Printf(TEXT("fitting pieces not preserved across reconnect (worn=%u)"), Self->Fitting->WornPieces()));
			}
			const float Drift = FVector::Dist2D(Self->GetActorLocation(), OriginalSpot);
			if (Drift > 85.f)
			{
				return Finish(false, FString::Printf(TEXT("position drifted across reconnect (dist=%.1f)"), Drift));
			}
			if (Hound->IsDead() || Hound->Hp >= Hound->MaxHp || Hound->ScaledPlayers() < 2)
			{
				return Finish(false, FString::Printf(TEXT("hunt did not stay active across reconnect (dead=%d hp=%d/%d)"),
					Hound->IsDead() ? 1 : 0, Hound->Hp, Hound->MaxHp));
			}

			SendParty(*State, TEXT("r1_back"));
			EnterStage(EStage::R1_WaitHoundDefeated, Now);
			return;
		}

		case EStage::R1_WaitHoundDefeated:
		{
			if (Hound->IsDead())
			{
				EnterStage(EStage::ClaimMantle, Now);
				return;
			}
			// Stay safe without firing any post-reconnect hit so mantle claim proves pre-drop entitlement persisted.
			if (FVector::Dist2D(Self->GetActorLocation(), Hound->GetActorLocation()) < 520.f)
			{
				KiteFromHound(*PC, *Self, *Hound, FVector::ZeroVector, false);
			}
			else
			{
				AimAt(*PC, *Self, HoundTorsoWorld(*Hound));
			}
			if (StageElapsed > 32.0)
			{
				return Finish(false, FString::Printf(TEXT("timed out waiting for Scrap-Hound defeat (hp=%d/%d)"), Hound->Hp, Hound->MaxHp));
			}
			return;
		}

		case EStage::ClaimMantle:
			break; // Handled in shared block below.

		case EStage::R1_ResetTrailAndVerify:
		{
			if (SubStep == 0)
			{
				const bool bPartnerClaimed = HasChat(*State, TEXT("r2_claimed"))
					&& Partner != nullptr && Partner->Hunt && Partner->Hunt->bHasMantle && Partner->Hunt->bEquipped;
				if (!bPartnerClaimed)
				{
					if (StageElapsed > 16.0)
					{
						return Finish(false, TEXT("timed out waiting for Role 2 mantle claim replication"));
					}
					return;
				}
				if (Self->Fitting->WornPieces() != BothFittingPieces || !Self->Hunt->bHasMantle || !Self->Hunt->bEquipped)
				{
					return Finish(false, FString::Printf(TEXT("unexpected pre-reset state worn=%u hasMantle=%d equipped=%d"),
						Self->Fitting->WornPieces(), Self->Hunt->bHasMantle ? 1 : 0, Self->Hunt->bEquipped ? 1 : 0));
				}
				if (!Self->CanAct() || Self->IsDodging())
				{
					return;
				}
				PreResetSpot = Self->GetActorLocation();
				PC->ServerResetTrail();
				ActionTime = Now;
				SubStep = 1;
				return;
			}

			const FVector ExpectedSpawn = TrailheadForSeat(Self->Seat);
			const bool bAtTrailhead = FVector::Dist2D(Self->GetActorLocation(), ExpectedSpawn) <= 50.f;
			const bool bFittingCleared = (Self->Fitting->WornPieces() == 0 && !Self->Fitting->ShowsCrown() && !Self->Fitting->ShowsGuards());
			const bool bMantleRetained = (Self->Hunt->bHasMantle && Self->Hunt->bEquipped);
			if (bAtTrailhead && bFittingCleared && bMantleRetained)
			{
				if (FVector::Dist2D(PreResetSpot, ExpectedSpawn) > 150.f
					&& FVector::Dist2D(Self->GetActorLocation(), PreResetSpot) < 100.f)
				{
					return Finish(false, TEXT("Home reset did not move character from corpse to trailhead"));
				}
				SendParty(*State, TEXT("r1_reset_done"));
				EnterStage(EStage::WaitFinish, Now);
				return;
			}
			if (StageElapsed > 8.0)
			{
				return Finish(false, FString::Printf(
					TEXT("Home reset verification failed (distToSpawn=%.1f worn=%u hasMantle=%d equipped=%d)"),
					FVector::Dist2D(Self->GetActorLocation(), ExpectedSpawn), Self->Fitting->WornPieces(),
					Self->Hunt->bHasMantle ? 1 : 0, Self->Hunt->bEquipped ? 1 : 0));
			}
			return;
		}

		case EStage::WaitFinish:
		{
			if (HasChat(*State, TEXT("r2_saw_reset")))
			{
				SendParty(*State, TEXT("r1_pass"));
				if (HasChat(*State, TEXT("r1_pass")))
				{
					if (ActionTime <= 0.0)
					{
						ActionTime = Now;
					}
					if (Now - ActionTime >= 0.25)
					{
						return Finish(true, TEXT("loom+wear+bow_hit+reconnect+same_hunt+once_claim+home_reset_retained_mantle"));
					}
				}
			}
			else if (StageElapsed > 12.0)
			{
				return Finish(false, TEXT("timed out waiting for Role 2 Home reset confirmation (r2_saw_reset)"));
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
		case EStage::R2_WaitPartnerFitting:
		{
			MoveToward(*PC, *Self, R2BowSpot, 35.f, true);
			const bool bPartnerWearsBoth = Partner != nullptr && Partner->Fitting
				&& Partner->Fitting->WornPieces() == BothFittingPieces
				&& Partner->Fitting->ShowsCrown() && Partner->Fitting->ShowsGuards();
			if (HasChat(*State, TEXT("r1_loom_worn")) && bPartnerWearsBoth)
			{
				SendParty(*State, TEXT("r2_saw_fit"));
				EnterStage(EStage::R2_WaitFightStart, Now);
			}
			else if (StageElapsed > 32.0)
			{
				return Finish(false, FString::Printf(TEXT("timed out waiting for Role 1 fitting replication (chat=%d partner=%d worn=%u)"),
					HasChat(*State, TEXT("r1_loom_worn")) ? 1 : 0, Partner != nullptr ? 1 : 0,
					(Partner && Partner->Fitting) ? Partner->Fitting->WornPieces() : 0));
			}
			return;
		}

		case EStage::R2_WaitFightStart:
		{
			MoveToward(*PC, *Self, R2BowSpot, 35.f, true);
			if (HasChat(*State, TEXT("r1_fight_ready")))
			{
				EnterStage(EStage::R2_PreDropHit, Now);
			}
			else if (StageElapsed > 25.0)
			{
				return Finish(false, TEXT("timed out waiting for Role 1 return to clearing (r1_fight_ready)"));
			}
			return;
		}

		case EStage::R2_PreDropHit:
		{
			if (Hound->IsDead())
			{
				return Finish(false, TEXT("Hound died prematurely during Role 2 pre-drop hit"));
			}
			// Wait for Role 1 to pull first, then land a medium-draw bow hit to claim aggro + participation.
			if (!HasChat(*State, TEXT("r1_hit_ready")))
			{
				AimAt(*PC, *Self, HoundTorsoWorld(*Hound));
				if (StageElapsed > 16.0)
				{
					return Finish(false, TEXT("timed out waiting for Role 1 opening hit (r1_hit_ready)"));
				}
				return;
			}

			if (HoundHitsLanded < 1)
			{
				const float DistToHound = FVector::Dist2D(Self->GetActorLocation(), Hound->GetActorLocation());
				if (DistToHound < 460.f)
				{
					KiteFromHound(*PC, *Self, *Hound, R1BowSpot, true);
					AimLockedAt = 0.0;
					return;
				}
				AimAt(*PC, *Self, HoundTorsoWorld(*Hound));
				if (AimLockedAt <= 0.0)
				{
					AimLockedAt = Now;
				}
				if (SubStep == 0 && Now - AimLockedAt >= 0.25 && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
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
				else if (SubStep == 2 && Now - ActionTime >= 0.90)
				{
					SubStep = 0;
				}
				if (StageElapsed > 14.0)
				{
					return Finish(false, FString::Printf(TEXT("Role 2 failed to land pre-drop bow hit (houndHp=%d/%d)"), Hound->Hp, Hound->MaxHp));
				}
				return;
			}

			SendParty(*State, TEXT("r2_hit_ready"));
			EnterStage(EStage::R2_HoldHuntDuringDrop, Now);
			return;
		}

		case EStage::R2_HoldHuntDuringDrop:
		{
			if (Hound->IsDead())
			{
				return Finish(false, TEXT("Hound died while Role 1 was reconnecting"));
			}
			if (Hound->Hp >= Hound->MaxHp)
			{
				return Finish(false, TEXT("Hound disengaged and healed to full while Role 1 was reconnecting"));
			}

			// Track away state for Role 1 in the replicated roster.
			for (const FCalyxRosterEntry& Row : Roster)
			{
				if (Row.GuestId == PartnerGuestId && Row.bAway)
				{
					bSawPartnerAway = true;
				}
			}

			// Keep the Hound engaged in the +X/+Y clearing, far from Role 1's paused pawn.
			KiteFromHound(*PC, *Self, *Hound, R1BowSpot, true);

			if (HasChat(*State, TEXT("r1_back")))
			{
				if (!bSawPartnerAway)
				{
					return Finish(false, TEXT("Role 2 never observed Role 1 away status during reconnect"));
				}
				const bool bBothOnline = (Roster.Num() == 2)
					&& !Roster.ContainsByPredicate([](const FCalyxRosterEntry& R) { return R.bAway; });
				if (!bBothOnline)
				{
					if (StageElapsed > 20.0)
					{
						return Finish(false, TEXT("Role 1 stayed away in roster after r1_back"));
					}
					return;
				}

				const FCalyxRosterEntry* PartnerRow = Roster.FindByPredicate([this](const FCalyxRosterEntry& R)
				{
					return R.GuestId == PartnerGuestId;
				});
				if (!PartnerRow || PartnerRow->DisplayName != TEXT("Kestrel"))
				{
					return Finish(false, TEXT("Role 1 identity/name missing from roster after reconnect"));
				}
				if (!Partner || Partner->Weapon != ECalyxWeapon::Bow)
				{
					return Finish(false, TEXT("Role 2 did not observe Role 1 Bow after reconnect"));
				}
				if (!Partner->Fitting || Partner->Fitting->WornPieces() != BothFittingPieces
					|| !Partner->Fitting->ShowsCrown() || !Partner->Fitting->ShowsGuards())
				{
					return Finish(false, FString::Printf(TEXT("Role 2 did not observe Role 1 fitting after reconnect (worn=%u)"),
						(Partner && Partner->Fitting) ? Partner->Fitting->WornPieces() : 0));
				}

				// From here only the reward matters, not the fight. CalyxFightCheck measures how long those last.
				UCalyxDebugComponent* Debug = UCalyxDebugComponent::Of(PC);
				if (!Debug || !Debug->IsAllowed())
				{
					return Finish(false, TEXT("the server needs -CalyxDebug, which shortens the end of the fight"));
				}
				constexpr float FiveTimes = 2.f; // the third choice of that row
				Debug->Send(TEXT("character.damage"), FiveTimes);

				SendParty(*State, TEXT("r2_saw_return"));
				EnterStage(EStage::R2_FinishHound, Now);
				return;
			}

			if (StageElapsed > 24.0)
			{
				return Finish(false, FString::Printf(TEXT("timed out waiting for Role 1 return (sawAway=%d)"), bSawPartnerAway ? 1 : 0));
			}
			return;
		}

		case EStage::R2_FinishHound:
		{
			if (Hound->IsDead())
			{
				EnterStage(EStage::ClaimMantle, Now);
				return;
			}

			// After the rejoin, stand and fire while the second player stays out of the
			// fight. Resetting the draw every time the Hound closes can starve all shots.
			AimAt(*PC, *Self, HoundTorsoWorld(*Hound));
			if (AimLockedAt <= 0.0)
			{
				AimLockedAt = Now;
			}

			// Cycle high-DPS Bow skills (Frost -> Tear -> Fire -> Volley) and quick arrows to defeat the Hound rapidly.
			if (Now - AimLockedAt >= 0.22 && Self->Combat->Action() == ECalAction::None)
			{
				if (!Self->Combat->IsDrawing())
				{
					if (SubStep == 1 && Now - ActionTime >= 0.55)
					{
						SubStep = 0;
					}
					constexpr int32 SkillOrder[] = { 1, 2, 0, 3 }; // Frost, Tear, Fire, Volley
					bool bUsedSkill = false;
					for (const int32 Slot : SkillOrder)
					{
						if (Self->Combat->CooldownLeftForSlot(Slot) <= 0.f)
						{
							Self->Combat->SkillPressed(Slot);
							ActionTime = Now;
							SubStep = 0;
							bUsedSkill = true;
							break;
						}
					}
					if (!bUsedSkill && (SubStep == 0 || (SubStep == 2 && Now - ActionTime >= 0.45)))
					{
						Self->Combat->PrimaryPressed();
						ActionTime = Now;
						SubStep = 1;
					}
				}
				else if (SubStep == 1 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
				{
					Self->Combat->PrimaryReleased();
					ActionTime = Now;
					SubStep = 2;
				}
			}

			if (StageElapsed > 28.0)
			{
				return Finish(false, FString::Printf(TEXT("Role 2 timed out finishing Scrap-Hound (hp=%d/%d hits=%d)"),
					Hound->Hp, Hound->MaxHp, HoundHitsLanded));
			}
			return;
		}

		case EStage::ClaimMantle:
			break; // Handled in shared block below.

		case EStage::R2_WaitPartnerReset:
		{
			if (!HasChat(*State, TEXT("r1_reset_done")))
			{
				if (StageElapsed > 18.0)
				{
					return Finish(false, TEXT("timed out waiting for Role 1 Home reset (r1_reset_done)"));
				}
				return;
			}

			if (!Partner || !Partner->Fitting || !Partner->Hunt)
			{
				return Finish(false, TEXT("Partner actor missing during Home reset verification"));
			}
			const FVector PartnerSpawn = TrailheadForSeat(Partner->Seat);
			const bool bFittingCleared = (Partner->Fitting->WornPieces() == 0
				&& !Partner->Fitting->ShowsCrown() && !Partner->Fitting->ShowsGuards());
			const bool bMantleRetained = (Partner->Hunt->bHasMantle && Partner->Hunt->bEquipped);
			const bool bAtTrailhead = (FVector::Dist2D(Partner->GetActorLocation(), PartnerSpawn) <= 80.f);

			if (bFittingCleared && bMantleRetained && bAtTrailhead)
			{
				SendParty(*State, TEXT("r2_saw_reset"));
				EnterStage(EStage::WaitFinish, Now);
				return;
			}
			if (StageElapsed > 10.0)
			{
				return Finish(false, FString::Printf(
					TEXT("Role 2 did not replicate Role 1 Home reset (worn=%u mantle=%d/%d distToSpawn=%.1f)"),
					Partner->Fitting->WornPieces(), Partner->Hunt->bHasMantle ? 1 : 0,
					Partner->Hunt->bEquipped ? 1 : 0, FVector::Dist2D(Partner->GetActorLocation(), PartnerSpawn)));
			}
			return;
		}

		case EStage::WaitFinish:
		{
			if (HasChat(*State, TEXT("r1_pass")))
			{
				return Finish(true, TEXT("saw_fit+bow_hit+saw_away_return+finish_hunt+once_claim+saw_home_reset"));
			}
			if (StageElapsed > 10.0)
			{
				return Finish(false, TEXT("Role 2 timed out waiting for final handshake (r1_pass)"));
			}
			return;
		}

		default:
			break;
		}
	}

	// =========================================================================
	// SHARED STAGE: Individual Once-Only Mantle Claim
	// =========================================================================
	if (Stage == EStage::ClaimMantle)
	{
		if (!Hound->IsDead())
		{
			return Finish(false, TEXT("Hound respawned before mantle claim completed"));
		}

		const FVector CorpseLoc = Hound->GetActorLocation();
		if (SubStep == 0)
		{
			if (!MoveToward(*PC, *Self, CorpseLoc, 220.f, true))
			{
				if (StageElapsed > 10.0)
				{
					return Finish(false, FString::Printf(TEXT("failed to approach fallen Hound for loot (dist=%.0f)"),
						FVector::Dist2D(Self->GetActorLocation(), CorpseLoc)));
				}
				return;
			}
			if (Self->Hunt->bHasMantle || Self->Hunt->bEquipped)
			{
				return Finish(false, TEXT("already had mantle before claiming"));
			}
			Self->Hunt->ServerInteract();
			ActionTime = Now;
			SubStep = 1;
			return;
		}

		if (SubStep == 1)
		{
			if (Self->Hunt->bHasMantle && Self->Hunt->bEquipped)
			{
				ActionTime = Now;
				SubStep = 2;
				return;
			}
			if (Now - ActionTime > 3.5)
			{
				return Finish(false, FString::Printf(TEXT("initial mantle claim failed (has=%d eq=%d dist=%.0f)"),
					Self->Hunt->bHasMantle ? 1 : 0, Self->Hunt->bEquipped ? 1 : 0,
					FVector::Dist2D(Self->GetActorLocation(), CorpseLoc)));
			}
			return;
		}

		if (SubStep == 2)
		{
			// Press F a second time while still beside the corpse: if loot could be re-claimed,
			// auto-equip would keep bEquipped=true; once-only claim falls through to toggle OFF.
			if (Now - ActionTime < 0.25)
			{
				return;
			}
			if (FVector::Dist2D(Self->GetActorLocation(), CorpseLoc) > AScrapHound::LootClaimRadius - 60.f)
			{
				return Finish(false, TEXT("drifted out of loot radius before second interact check"));
			}
			Self->Hunt->ServerInteract();
			ActionTime = Now;
			SubStep = 3;
			return;
		}

		if (SubStep == 3)
		{
			if (Self->Hunt->bHasMantle && !Self->Hunt->bEquipped)
			{
				// Second press toggled OFF (confirming no second claim). Toggle back ON for Home reset check.
				Self->Hunt->ServerInteract();
				ActionTime = Now;
				SubStep = 4;
				return;
			}
			if (Now - ActionTime > 3.5)
			{
				return Finish(false, FString::Printf(TEXT("second F beside corpse did not toggle mantle off (has=%d eq=%d)"),
					Self->Hunt->bHasMantle ? 1 : 0, Self->Hunt->bEquipped ? 1 : 0));
			}
			return;
		}

		if (SubStep == 4)
		{
			if (Self->Hunt->bHasMantle && Self->Hunt->bEquipped)
			{
				SendParty(*State, Role == 1 ? TEXT("r1_claimed") : TEXT("r2_claimed"));
				EnterStage(Role == 1 ? EStage::R1_ResetTrailAndVerify : EStage::R2_WaitPartnerReset, Now);
				return;
			}
			if (Now - ActionTime > 3.5)
			{
				return Finish(false, TEXT("failed to re-equip mantle after once-only claim toggle check"));
			}
			return;
		}
	}
}

#endif // WITH_EDITOR
