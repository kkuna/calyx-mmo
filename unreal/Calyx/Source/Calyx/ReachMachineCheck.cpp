#include "ReachMachineCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGuestSession.h"
#include "CalyxMachineData.h"
#include "CalyxSocial.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ReachMachine.h"
#include "ReachMachineRig.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "AssetCompilingManager.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

namespace ReachMachineCheck
{
namespace
{
	// Flat central clearing test placements (1400 cm apart, clear of edge walls/boulders and player spawn).
	const FVector FanearHome(350.f, -680.f, 0.f);
	const FVector SowerHome(380.f, 720.f, 0.f);
	constexpr float ClearingSafeRadiusCm = 1380.f;
	constexpr float ValleyChaseLimitCm = 2400.f;

	// Generous, event-driven safety bounds (avoids premature timeouts under mixed -RenderOffscreen + lag).
	constexpr double StartupWaitLimitSec = 85.0;
	constexpr double ActiveCheckLimitSec = 330.0;
	constexpr double LateJoinWaitLimitSec = 120.0;
	constexpr double DefaultStageLimitSec = 75.0;

	// Bounded per-stage shot limits (no unlimited retries).
	constexpr int32 MaxPullShots = 2;
	constexpr int32 MaxBreakShots = 2;
	constexpr int32 MaxFuelIgniteAttempts = 2;

	// A sample of a running target has travelled from the server and this shot
	// travels back. Allow two ticks of interpolation at the fixture's 30 Hz.
	float FuelLeadSeconds()
	{
		static const float Seconds = []()
		{
			int32 LagMs = 0;
			FParse::Value(FCommandLine::Get(), TEXT("PktLag="), LagMs);
			return FMath::Clamp(2.f / 30.f + LagMs * .002f, .05f, .32f);
		}();
		return Seconds;
	}
	constexpr int32 MaxRole2FuseShots = 2;
	constexpr int32 MaxFinishShots = 12;

	// Natural party callouts used for client synchronization (visible in rendered chat HUD).
	namespace PartyLine
	{
		constexpr const TCHAR* FanearTagged  = TEXT("Fanear is tagged, finish it.");
		constexpr const TCHAR* FanearClaimed1 = TEXT("Got the fan salvage. Heading to the Sower.");
		constexpr const TCHAR* FanearClaimed2 = TEXT("Claimed mine too. Moving over.");
		constexpr const TCHAR* SowerReady    = TEXT("In position on the Sower.");
		constexpr const TCHAR* SowerClaimed1 = TEXT("Sower salvage secured.");
		constexpr const TCHAR* SowerClaimed2 = TEXT("Got it. Good hunt.");
	}

	int32 ParseClientRole()
	{
		int32 Role = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxMachineCheckRole="), Role) && (Role == 1 || Role == 2))
		{
			return Role;
		}
		return 0;
	}

	/** Matches the Salvage claim contract: 1 base + 1 per detached breakable part (fan / plow). */
	int32 ExpectedSalvageFor(const AReachMachine& Machine)
	{
		int32 Detached = 0;
		const uint8 Mask = Machine.BrokenMask();
		for (const FCalMachinePart& Part : CalyxMachines::Parts(Machine.Kind()))
		{
			if (Part.bBreakable && (Mask & static_cast<uint8>(1u << Part.Bit)) != 0)
			{
				++Detached;
			}
		}
		return 1 + Detached;
	}

	AReachMachine* FindMachine(UWorld* World, ECalMachine Kind)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<AReachMachine> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->Kind() == Kind)
			{
				return *It;
			}
		}
		return nullptr;
	}

	ACalyxCharacter* FindPartner(UWorld* World, const ACalyxCharacter& Self)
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

	FVector ClampToRadius(const FVector& Point, float MaxRadiusCm)
	{
		FVector Flat(Point.X, Point.Y, 0.f);
		const float Dist = Flat.Size2D();
		if (Dist > MaxRadiusCm && Dist > 1.f)
		{
			Flat = Flat.GetSafeNormal2D() * MaxRadiusCm;
		}
		Flat.Z = ReachTraversal::SurfaceZ(FVector2D(Flat.X, Flat.Y));
		return Flat;
	}

	FVector ClampToClearing(const FVector& Point)
	{
		return ClampToRadius(Point, ClearingSafeRadiusCm);
	}

	FRotator SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint)
	{
		// Exact match for CalyxStrikes.cpp: Sight = Origin + (0,0,55) + Right*48 + Up*22.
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

	/** Mirrors TraceSolid in CalyxStrikes.cpp (skips empty folded-fan proxy corners). */
	bool TraceSolidCheck(const UWorld& World, FHitResult& Hit, const FVector& From, const FVector& To, FCollisionQueryParams Params)
	{
		while (World.LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params))
		{
			const AReachMachine* Animal = Cast<AReachMachine>(Hit.GetActor());
			const UReachMachineRig* Rig = Animal ? Animal->FindComponentByClass<UReachMachineRig>() : nullptr;
			if (!Rig || !Rig->SkipEmpty(Hit, Params))
			{
				return true;
			}
		}
		return false;
	}

	/** Mirrors the two-trace bow sight/chest visibility query in CalyxStrikes.cpp to verify clean part sight. */
	bool ProbeBowShotPart(
		const UWorld& World,
		const ACalyxCharacter& Self,
		const AReachMachine& Machine,
		const FRotator& Aim,
		int32& OutPartIndex)
	{
		OutPartIndex = INDEX_NONE;
		const FVector Origin = Self.GetActorLocation();
		const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
		const FRotationMatrix Basis(Aim);
		const FVector Sight = Origin + FVector(0.f, 0.f, 55.f)
			+ Basis.GetUnitAxis(EAxis::Y) * 48.f
			+ Basis.GetUnitAxis(EAxis::Z) * 22.f;
		const FVector Forward = Aim.Vector();
		constexpr float Limit = 6000.f;

		FCollisionQueryParams Params(SCENE_QUERY_STAT(MachineCheckShotProbe), false, &Self);
		FHitResult Focus;
		FVector Mark = Sight + Forward * Limit;
		if (TraceSolidCheck(World, Focus, Sight, Mark, Params))
		{
			Mark = Focus.ImpactPoint;
		}

		FVector Dir = (Mark - Chest).GetSafeNormal();
		if (Dir.IsNearlyZero())
		{
			Dir = Forward;
		}

		FHitResult Hit;
		if (!TraceSolidCheck(World, Hit, Chest, Chest + Dir * Limit, Params))
		{
			return false;
		}
		if (Hit.GetActor() != &Machine)
		{
			return false;
		}
		OutPartIndex = Machine.HitPart(Hit);
		return true;
	}

	// =========================================================================
	// Server-side test fixture & authoritative invariant monitor
	// =========================================================================

	struct FServerMonitor
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AReachMachine> Fanear;
		TWeakObjectPtr<AReachMachine> Sower;
		bool bSpawned = false;
		bool bFinished = false;

		uint32 FanearEpoch = 0;
		uint32 LastFanearHitSerial = 0;
		bool bFanearBrokePart = false;
		bool bFanearLungeAfterBreak = false;
		bool bSawLateJoinBrokenFanear = false;
		int32 FanearExpectedSalvage = 0;
		TSet<FString> FanearEarnedGuests;
		TSet<FString> FanearClaimedGuests;

		uint32 SowerEpoch = 0;
		uint32 LastSowerHitSerial = 0;
		bool bSowerChargeBeforeBreak = false;
		bool bSowerPlowBroke = false;
		bool bSowerInterruptedToRetreat = false;
		bool bSowerCanisterExposed = false;
		bool bSowerFuseLit = false;
		bool bSowerSingleBlast = false;
		int32 SowerExpectedSalvage = 0;
		TSet<FString> SowerEarnedGuests;
		TSet<FString> SowerClaimedGuests;

		TMap<FString, int32> ObservedSalvage;

		void Reset(UWorld* InWorld)
		{
			*this = FServerMonitor();
			World = InWorld;
		}

		void Fail(const FString& Detail)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			UE_LOG(LogCalyx, Error, TEXT("MACHINECHECK SERVER FAIL %s"), *Detail);
			FCalyxTelemetry::Close();
		}

		void Pass(const FString& Detail)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SERVER PASS %s"), *Detail);
			FCalyxTelemetry::Close();
		}
	};

	FServerMonitor& ServerState()
	{
		static FServerMonitor State;
		return State;
	}

	AReachMachine* SpawnDeferredMachine(UWorld& World, ECalMachine Kind, const FVector& HomeXY, float YawDeg)
	{
		FVector Loc(HomeXY.X, HomeXY.Y, ReachTraversal::SurfaceZ(FVector2D(HomeXY.X, HomeXY.Y)));
		FTransform Xform(FRotator(0.f, YawDeg, 0.f), Loc);
		AReachMachine* Machine = World.SpawnActorDeferred<AReachMachine>(
			AReachMachine::StaticClass(),
			Xform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Machine)
		{
			// This check walks through every move in order, so a part has to come off with one Tearblast. How long a fight
			// lasts is measured by CalyxFightCheck.
			constexpr float LightHealth = 200.f;
			FCalMachineSetup Setup;
			Setup.Kind = Kind;
			Setup.HealthShare = LightHealth / CalyxMachines::Get(Kind).SoloHp;
			Machine->Configure(Setup);
			Machine->FinishSpawning(Xform);
		}
		return Machine;
	}

	void LogServerHitBreadcrumb(const AReachMachine& Machine, uint32& InOutLastSerial)
	{
		const FReachMachineHitRep& Hit = Machine.LastHitInfo();
		if (Hit.Serial == 0 || Hit.Serial == InOutLastSerial)
		{
			return;
		}
		InOutLastSerial = Hit.Serial;
		const FCalMove& Move = CalyxWeapons::Get(Hit.Action);
		UE_LOG(LogCalyx, Display,
			TEXT("MACHINECHECK SERVER hit target=%s action=%s dmg=%d part=%d weak=%d broke=%d blast=%d hp=%d/%d mask=0x%02x phase=%s fuse=%d"),
			Machine.DisplayName(), Move.Name, Hit.Damage, static_cast<int32>(Hit.PartIndex),
			Hit.IsWeak() ? 1 : 0, Hit.DidBreakPart() ? 1 : 0, Hit.WasFuelBlast() ? 1 : 0,
			Machine.Hp(), Machine.MaxHp(), static_cast<uint32>(Machine.BrokenMask()),
			Machine.CurrentPhaseName(), Machine.IsFuelFuseLit() ? 1 : 0);
	}

	// =========================================================================
	// Client-side two-player state machine (Role 1 = Vanguard, Role 2 = Late Scout)
	// =========================================================================

	struct FClientRunner
	{
		enum class EStage : int32
		{
			WaitReady = 0,

			// Role 1 Fanear solo break + lunge-only verification + hold for late join
			R1_FanearPull = 10,
			R1_FanearBreakFan = 11,
			R1_FanearVerifyLunge = 12,
			R1_WaitLateJoinAndKite = 13,
			R1_FinishFanear = 14,

			// Role 2 late join + participate on Fanear
			R2_FanearParticipate = 20,

			// Shared Fanear salvage claim & duplicate-claim check
			ClaimFanear = 30,

			// Shared Sower staging & fight
			ApproachSower = 40,
			R1_SowerProvokeAndWindup = 41,
			R1_SowerBreakPlowInterrupt = 42,
			R1_SowerIgniteFuel = 43,
			R1_SowerVerifyBlast = 44,

			R2_SowerObserveAndAssist = 50,

			// Shared Sower salvage claim & completion
			ClaimSower = 60,
			WaitFinish = 70,
			Done = -1,
		};

		TWeakObjectPtr<ACalyxController> OwnerPC;
		int32 Role = 0;
		EStage Stage = EStage::WaitReady;
		double ProcessStarted = 0.0;
		double ActiveStarted = 0.0;
		double StageEntered = 0.0;
		double ActionTime = 0.0;
		double AimSteadySince = 0.0;
		double PlowBrokenAt = 0.0;
		double BlastSeenAt = 0.0;

		bool bRenderMode = false;
		bool bAssetsReady = false;
		double AssetsSettledAt = 0.0;
		bool bPendingExit = false;
		FString ShotDir;

		bool bProfileRequested = false;
		int32 SubStep = 0;
		int32 StageShots = 0;
		uint32 LastImpactSerial = 0;
		int32 FanearHitsLanded = 0;
		int32 SowerHitsLanded = 0;

		// Fanear tracking
		uint32 FanearBreakEpoch = 0;
		bool bSawFanearPulseBeforeBreak = false;
		bool bSawFanearLungeAfterBreak = false;
		bool bLoggedLateJoinMilestone = false;
		uint8 LateJoinFanearMask = 0;
		int32 LateJoinFanearHp = 0;
		int32 LateJoinFanearMaxHp = 0;

		// Sower tracking
		uint32 SowerBreakEpoch = 0;
		bool bSawSowerChargeBeforeBreak = false;
		bool bSawSowerRetreatAfterBreak = false;
		bool bSawSowerFuseLit = false;
		bool bSowerTearFallbackUsed = false;
		int32 FuelIgniteAttempts = 0, LastReportedAttempt = 0;
		int32 Role2FuseShots = 0;

		// Salvage claim tracking
		int32 SavedSalvage = 0;
		int32 ExpectedSalvageGain = 0;
		int32 FanearSalvageEarned = 0;
		int32 SowerSalvageEarned = 0;

		TSet<FString> SentTokens;
		TSet<FString> CapturedShots;

		void Init(ACalyxController& PC, int32 InRole)
		{
			*this = FClientRunner();
			OwnerPC = &PC;
			Role = InRole;
			ProcessStarted = FPlatformTime::Seconds();
			StageEntered = ProcessStarted;
			bRenderMode = FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
			if (bRenderMode && Role == 1)
			{
				FParse::Value(FCommandLine::Get(), TEXT("CalyxMachineShots="), ShotDir);
			}
		}

		void Finish(bool bPassed, const FString& Detail)
		{
			if (Stage == EStage::Done || bPendingExit)
			{
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK %s role=%d stage=%d %s"),
				bPassed ? TEXT("PASS") : TEXT("FAIL"), Role, static_cast<int32>(Stage), *Detail);
			if (bRenderMode && FScreenshotRequest::IsScreenshotRequested())
			{
				bPendingExit = true;
				return;
			}
			Stage = EStage::Done;
			FPlatformMisc::RequestExit(false);
		}

		void EnterStage(EStage NextStage, double Now)
		{
			Stage = NextStage;
			StageEntered = Now;
			ActionTime = 0.0;
			AimSteadySince = 0.0;
			PlowBrokenAt = 0.0;
			SubStep = 0;
			StageShots = 0;
		}

		void CaptureShot(const TCHAR* Name)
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

		void SendParty(ACalyxPlayerState& State, const TCHAR* Token)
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

		bool HasChat(const ACalyxPlayerState& State, const TCHAR* Token) const
		{
			const TArray<FCalyxChatMessage> History = State.GetVisibleChatHistory();
			return History.ContainsByPredicate([Token](const FCalyxChatMessage& Msg)
			{
				return Msg.Text == Token;
			});
		}

		void AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint) const
		{
			PC.SetControlRotation(SolveOverShoulderAim(Self.GetActorLocation(), TargetPoint));
		}

		bool MoveTowardKeepAim(ACalyxCharacter& Self, const FVector& Target, float ToleranceCm) const
		{
			const FVector At = Self.GetActorLocation();
			const FVector Delta(Target.X - At.X, Target.Y - At.Y, 0.f);
			const float Dist = Delta.Size();
			if (Dist <= ToleranceCm)
			{
				return true;
			}
			const FVector Dir = Delta / Dist;
			Self.AddMovementInput(Dir, Dist > 80.f ? 1.f : 220.f / 550.f);
			return false;
		}

		void OrbitMachine(ACalyxCharacter& Self, const AReachMachine& Machine, const FVector& AnchorHome, float DesiredDistCm) const
		{
			const FVector At = Self.GetActorLocation();
			const FVector MLoc = Machine.GetActorLocation();
			const FVector Away = FVector(At.X - MLoc.X, At.Y - MLoc.Y, 0.f).GetSafeNormal2D();
			const float Dist = FVector::Dist2D(At, MLoc);

			const FVector FromHome = FVector(At.X - AnchorHome.X, At.Y - AnchorHome.Y, 0.f);
			const float HomeDist = FromHome.Size();
			const FVector Radial = HomeDist > 10.f ? (FromHome / HomeDist) : FVector(-1.f, 0.f, 0.f);
			const FVector TanCCW(-Radial.Y, Radial.X, 0.f);
			const FVector TanCW(Radial.Y, -Radial.X, 0.f);

			auto ScoreOrbit = [&](const FVector& Candidate)
			{
				const FVector Probe = At + Candidate * 280.f;
				float Score = FVector::Dist2D(Probe, MLoc);
				// Stay well clear of Sower's half of the clearing while kiting Fanear.
				if (AnchorHome.Y < 0.f && Probe.Y > -100.f)
				{
					Score -= (Probe.Y + 100.f) * 2.5f;
				}
				if (Probe.Size2D() > ClearingSafeRadiusCm)
				{
					Score -= (Probe.Size2D() - ClearingSafeRadiusCm) * 3.f;
				}
				return Score;
			};

			const FVector OrbitTan = (ScoreOrbit(TanCCW) >= ScoreOrbit(TanCW)) ? TanCCW : TanCW;
			const float DistPush = FMath::Clamp((DesiredDistCm - Dist) / 220.f, -0.75f, 1.0f);
			const float HomePull = FMath::Clamp((650.f - HomeDist) / 350.f, -0.75f, 0.35f);
			FVector MoveDir = (OrbitTan + Away * DistPush + Radial * HomePull).GetSafeNormal2D();
			if (MoveDir.IsNearlyZero())
			{
				MoveDir = Away.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : Away;
			}

			// Evade cleanly if Fanear winds up a Close Lunge within reach.
			if (Dist < 345.f
				&& (Machine.Phase() == EReachMachinePhase::SecondaryWindup && Machine.SecondaryWindup01() >= 0.55f)
				&& Self.Combat->CanDodge())
			{
				Self.Dodge(OrbitTan);
				return;
			}
			Self.AddMovementInput(MoveDir, 1.f);
		}

		void DrainImpacts(const ACalyxCharacter& Self, const AReachMachine* Fanear, const AReachMachine* Sower)
		{
			const TArray<FCalyxImpact>& Receipts = Self.RecentImpacts();
			for (const FCalyxImpact& Imp : Receipts)
			{
				if (Imp.Serial <= LastImpactSerial)
				{
					continue;
				}
				LastImpactSerial = Imp.Serial;
				if (Imp.Amount <= 0)
				{
					continue;
				}
				const FCalMove& Move = CalyxWeapons::Get(Imp.Action);
				if (Fanear && Imp.Target.Get() == Fanear)
				{
					++FanearHitsLanded;
					UE_LOG(LogCalyx, Display,
						TEXT("MACHINECHECK IMPACT role=%d stage=%d target=Fanear action=%s dmg=%d weak=%d hp=%d/%d mask=0x%02x"),
						Role, static_cast<int32>(Stage), Move.Name, Imp.Amount, Imp.bWeak ? 1 : 0,
						Fanear->Hp(), Fanear->MaxHp(), static_cast<uint32>(Fanear->BrokenMask()));
				}
				else if (Sower && Imp.Target.Get() == Sower)
				{
					++SowerHitsLanded;
					UE_LOG(LogCalyx, Display,
						TEXT("MACHINECHECK IMPACT role=%d stage=%d target=Sower action=%s dmg=%d weak=%d hp=%d/%d mask=0x%02x fuse=%d"),
						Role, static_cast<int32>(Stage), Move.Name, Imp.Amount, Imp.bWeak ? 1 : 0,
						Sower->Hp(), Sower->MaxHp(), static_cast<uint32>(Sower->BrokenMask()),
						Sower->IsFuelFuseLit() ? 1 : 0);
				}
			}
		}

		bool StepClaimWreck(
			ACalyxController& PC,
			ACalyxCharacter& Self,
			const AReachMachine& Machine,
			const TCHAR* ShotName,
			int32& OutEarned,
			double Now,
			double StageElapsed)
		{
			// Drop an unfinished bow draw if the other player landed the final hit.
			if (SubStep == 0 && Self.Combat->IsDrawing() && ActionTime <= 0.0)
			{
				Self.Combat->CancelInput();
				ActionTime = Now;
			}
			AimAt(PC, Self, Machine.TargetCenter());
			if (SubStep == 0)
			{
				if (!MoveTowardKeepAim(Self, Machine.GetActorLocation(), 260.f))
				{
					if (StageElapsed > 12.0)
					{
						Finish(false, FString::Printf(TEXT("failed to reach %s wreck (dist=%.0f)"),
							Machine.DisplayName(), FVector::Dist2D(Self.GetActorLocation(), Machine.GetActorLocation())));
					}
					return false;
				}
				if (!Self.Hunt->CanSalvage(&Machine))
				{
					if (StageElapsed > 12.0)
					{
						Finish(false, FString::Printf(TEXT("CanSalvage false at %s wreck (dead=%d dist=%.0f)"),
							Machine.DisplayName(), Machine.IsDead() ? 1 : 0,
							FVector::Dist2D(Self.GetActorLocation(), Machine.GetActorLocation())));
					}
					return false;
				}
				if (bRenderMode && Role == 1 && ShotName)
				{
					CaptureShot(ShotName);
					SubStep = 1;
					ActionTime = Now;
					return false;
				}
				SubStep = 2;
			}

			if (SubStep == 1)
			{
				if (FScreenshotRequest::IsScreenshotRequested() && Now - ActionTime < 3.0)
				{
					return false;
				}
				SubStep = 2;
			}

			if (SubStep == 2)
			{
				SavedSalvage = Self.Hunt->Salvage;
				ExpectedSalvageGain = ExpectedSalvageFor(Machine);
				if (ExpectedSalvageGain < 2)
				{
					Finish(false, FString::Printf(TEXT("%s expected salvage too low (%d, mask=0x%02x)"),
						Machine.DisplayName(), ExpectedSalvageGain, static_cast<uint32>(Machine.BrokenMask())));
					return false;
				}
				Self.Hunt->ServerInteract();
				ActionTime = Now;
				SubStep = 3;
				return false;
			}

			if (SubStep == 3)
			{
				if (Self.Hunt->Salvage >= SavedSalvage + ExpectedSalvageGain)
				{
					if (Self.Hunt->Salvage != SavedSalvage + ExpectedSalvageGain)
					{
						Finish(false, FString::Printf(TEXT("%s salvage mismatch: before=%d after=%d expectedGain=%d"),
							Machine.DisplayName(), SavedSalvage, Self.Hunt->Salvage, ExpectedSalvageGain));
						return false;
					}
					if (Self.Hunt->CanSalvage(&Machine))
					{
						Finish(false, FString::Printf(TEXT("%s CanSalvage remained true after claim"), Machine.DisplayName()));
						return false;
					}
					// Second interact right beside the wreck must NOT grant duplicate salvage.
					Self.Hunt->ServerInteract();
					ActionTime = Now;
					SubStep = 4;
					return false;
				}
				if (Now - ActionTime > 5.0)
				{
					Finish(false, FString::Printf(TEXT("timed out waiting for %s salvage claim (salvage=%d expected=%d)"),
						Machine.DisplayName(), Self.Hunt->Salvage, SavedSalvage + ExpectedSalvageGain));
				}
				return false;
			}

			if (SubStep == 4)
			{
				if (Self.Hunt->Salvage != SavedSalvage + ExpectedSalvageGain)
				{
					Finish(false, FString::Printf(TEXT("duplicate %s salvage claim granted! salvage=%d expected=%d"),
						Machine.DisplayName(), Self.Hunt->Salvage, SavedSalvage + ExpectedSalvageGain));
					return false;
				}
				if (Now - ActionTime >= 0.55)
				{
					if (Self.Hunt->CanSalvage(&Machine))
					{
						Finish(false, FString::Printf(TEXT("%s CanSalvage unexpectedly true after duplicate check"), Machine.DisplayName()));
						return false;
					}
					OutEarned = ExpectedSalvageGain;
					SubStep = 5;
					return true;
				}
				return false;
			}

			if (SubStep == 5)
			{
				return true;
			}
			return false;
		}

		void Step(ACalyxController& PC, float /*Dt*/)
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
			if (ActiveStarted <= 0.0)
			{
				if (Now - ProcessStarted > StartupWaitLimitSec)
				{
					return Finish(false, FString::Printf(TEXT("timed out waiting %.0fs for client startup"), StartupWaitLimitSec));
				}
			}
			else if (Now - ActiveStarted > ActiveCheckLimitSec)
			{
				return Finish(false, FString::Printf(TEXT("timed out after %.1fs in stage=%d"), Now - ActiveStarted, static_cast<int32>(Stage)));
			}

			if (PC.GetNetMode() != NM_Client)
			{
				return;
			}
			const UCalyxGuestSession* Session = PC.GetGameInstance<UCalyxGuestSession>();
			if (!Session || !Session->Handle().IsValid())
			{
				return;
			}

			UWorld* World = PC.GetWorld();
			ACalyxPlayerState* State = PC.GetPlayerState<ACalyxPlayerState>();
			ACalyxCharacter* Self = Cast<ACalyxCharacter>(PC.GetPawn());
			if (!World || !State || !Self || State->GetGuestId().IsEmpty() || !Self->IsLocallyControlled()
				|| !Self->Combat || !Self->Hunt)
			{
				return;
			}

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

			AReachMachine* Fanear = FindMachine(World, ECalMachine::Fanear);
			AReachMachine* Sower = FindMachine(World, ECalMachine::Sower);
			if (!Fanear || !Sower)
			{
				return;
			}

			if (Self->Hunt->IsDefeated())
			{
				return Finish(false, TEXT("player was defeated during machine verification"));
			}

			DrainImpacts(*Self, Fanear, Sower);
			ACalyxCharacter* Partner = FindPartner(World, *Self);
			const double StageElapsed = Now - StageEntered;

			// Continuous post-break invariants on this client (replicated state checks).
			if (FanearBreakEpoch != 0 && Fanear->Epoch() == FanearBreakEpoch && !Fanear->IsDead())
			{
				if (Fanear->Phase() == EReachMachinePhase::Windup || Fanear->Phase() == EReachMachinePhase::PrimaryAttack)
				{
					return Finish(false, FString::Printf(TEXT("Fanear entered Focused Pulse (%s) after fan break (mask=0x%02x)"),
						Fanear->CurrentPhaseName(), static_cast<uint32>(Fanear->BrokenMask())));
				}
			}
			if (SowerBreakEpoch != 0 && Sower->Epoch() == SowerBreakEpoch && !Sower->IsDead())
			{
				if (Sower->Phase() == EReachMachinePhase::Windup || Sower->Phase() == EReachMachinePhase::PrimaryAttack)
				{
					return Finish(false, FString::Printf(TEXT("Sower entered Plow Charge (%s) after plow break"), Sower->CurrentPhaseName()));
				}
				if (Sower->FuelBurstSerial() > 1)
				{
					return Finish(false, FString::Printf(TEXT("Sower triggered duplicate fuel blast (serial=%u)"), Sower->FuelBurstSerial()));
				}
			}

			// =================================================================
			// STAGE 0: WaitReady (Role 2 immediately verifies late-join broken state)
			// =================================================================
			if (Stage == EStage::WaitReady)
			{
				if (Role == 2 && LateJoinFanearMask == 0)
				{
					// Expect >= 1 broken fan (not requiring both) plus live damaged state on initial late-join sync.
					if (Fanear->IsDead() || (Fanear->BrokenMask() & 0x03u) == 0 || !Fanear->IsDegraded() || Fanear->Hp() >= Fanear->MaxHp())
					{
						return Finish(false, FString::Printf(
							TEXT("late join did not observe broken live Fanear (dead=%d mask=0x%02x degraded=%d hp=%d/%d)"),
							Fanear->IsDead() ? 1 : 0, static_cast<uint32>(Fanear->BrokenMask()),
							Fanear->IsDegraded() ? 1 : 0, Fanear->Hp(), Fanear->MaxHp()));
					}
					LateJoinFanearMask = Fanear->BrokenMask();
					LateJoinFanearHp = Fanear->Hp();
					LateJoinFanearMaxHp = Fanear->MaxHp();
					FanearBreakEpoch = Fanear->Epoch();
					UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK INFO role=2 late_join_verified fanear_broken=0x%02x hp=%d/%d phase=%s"),
						static_cast<uint32>(LateJoinFanearMask), LateJoinFanearHp, LateJoinFanearMaxHp, Fanear->CurrentPhaseName());
				}

				if (!bProfileRequested)
				{
					bProfileRequested = true;
					State->ServerRequestGuestProfile(Role == 1 ? TEXT("Vanguard") : TEXT("Scout"), TEXT("Reach"));
					if (Self->Weapon != ECalyxWeapon::Bow)
					{
						Self->SwapWeapon();
					}
					return;
				}

				if (State->GetPartyLabel() != TEXT("Reach"))
				{
					return;
				}
				if (Self->Weapon != ECalyxWeapon::Bow || Self->Combat->IsSwapping())
				{
					if (StageElapsed > 4.0 && !Self->Combat->IsSwapping() && Self->Weapon != ECalyxWeapon::Bow)
					{
						Self->SwapWeapon();
					}
					return;
				}
				if (Self->Hunt->Salvage != 0)
				{
					return Finish(false, FString::Printf(TEXT("unexpected non-zero initial Salvage=%d"), Self->Hunt->Salvage));
				}

				ActiveStarted = Now;
				if (Role == 1)
				{
					if ((Fanear->BrokenMask() & 0x03u) != 0 || Sower->IsPartBroken(0) || Sower->IsPartExposed(1))
					{
						return Finish(false, FString::Printf(TEXT("machines not pristine at start (fanear=0x%02x sower=0x%02x)"),
							static_cast<uint32>(Fanear->BrokenMask()), static_cast<uint32>(Sower->BrokenMask())));
					}
					EnterStage(EStage::R1_FanearPull, Now);
				}
				else
				{
					EnterStage(EStage::R2_FanearParticipate, Now);
				}
				return;
			}

			// =================================================================
			// ROLE 1 FLOW
			// =================================================================
			if (Role == 1)
			{
				switch (Stage)
				{
				case EStage::R1_FanearPull:
				{
					const FVector FanearLoc = Fanear->GetActorLocation();
					FVector PullDir = (Self->GetActorLocation() - FanearLoc).GetSafeNormal2D();
					if (PullDir.IsNearlyZero())
					{
						PullDir = FVector(-1.f, 0.f, 0.f);
					}
					const FVector Spot = ClampToClearing(FanearLoc + PullDir * 500.f);
					AimAt(PC, *Self, Fanear->TargetCenter());

					if (Fanear->Phase() == EReachMachinePhase::Windup)
					{
						bSawFanearPulseBeforeBreak = true;
						EnterStage(EStage::R1_FanearBreakFan, Now);
						return;
					}

					const float Dist = FVector::Dist2D(Self->GetActorLocation(), FanearLoc);
					if (Dist > 580.f || Dist < 420.f)
					{
						MoveTowardKeepAim(*Self, Spot, 45.f);
						AimSteadySince = 0.0;
						if (StageElapsed > DefaultStageLimitSec)
						{
							return Finish(false, FString::Printf(TEXT("failed to position for Fanear pull (dist=%.0f)"), Dist));
						}
						return;
					}

					// Plant feet cleanly before pulling so Aim & Origin match server.
					if (Self->GetVelocity().Size2D() > 25.f)
					{
						AimSteadySince = 0.0;
						return;
					}
					if (AimSteadySince <= 0.0)
					{
						AimSteadySince = Now;
					}
					if (SubStep == 0 && StageShots < MaxPullShots && Now - AimSteadySince >= 0.16
						&& Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
					{
						Self->Combat->PrimaryPressed();
						ActionTime = Now;
						SubStep = 1;
					}
					else if (SubStep == 1 && Now - ActionTime >= 0.12)
					{
						++StageShots;
						UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SHOT role=1 stage=10 shot=%d action=Arrow target=Fanear dist=%.0f"),
							StageShots, Dist);
						Self->Combat->PrimaryReleased();
						ActionTime = Now;
						SubStep = 2;
					}
					else if (SubStep == 2 && FanearHitsLanded == 0 && StageShots < MaxPullShots && Now - ActionTime >= 1.2)
					{
						SubStep = 0;
					}

					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("Fanear never entered Focused Pulse windup (phase=%s dist=%.0f hits=%d)"),
							Fanear->CurrentPhaseName(), Dist, FanearHitsLanded));
					}
					return;
				}

				case EStage::R1_FanearBreakFan:
				{
					// Expect >= 1 detached fan (not both; delayed Tear blast will not strip the second fan).
					if ((Fanear->BrokenMask() & 0x03u) != 0)
					{
						Self->Combat->Guard(false);
						if (Fanear->IsDead())
						{
							return Finish(false, TEXT("Fanear died on fan break before Close Lunge could be verified"));
						}
						if (!Fanear->IsDegraded())
						{
							return Finish(false, TEXT("Fanear IsDegraded() false after fan break"));
						}
						FanearBreakEpoch = Fanear->Epoch();
						EnterStage(EStage::R1_FanearVerifyLunge, Now);
						return;
					}

					const FVector FanearLoc = Fanear->GetActorLocation();
					const FVector FanearFwd = Fanear->GetActorForwardVector().GetSafeNormal2D();
					const FVector FanearRight(-FanearFwd.Y, FanearFwd.X, 0.f);
					int32 TargetFan = 0;
					if (Fanear->IsPartBroken(0))
					{
						TargetFan = 1;
					}
					else if (!Fanear->IsPartBroken(1))
					{
						const float D0 = FVector::DistSquared(Self->GetActorLocation(), Fanear->PartCenter(0));
						const float D1 = FVector::DistSquared(Self->GetActorLocation(), Fanear->PartCenter(1));
						TargetFan = (D1 < D0) ? 1 : 0;
					}
					const EReachMachinePhase Ph = Fanear->Phase();

					// Capture an intact 3/4 side-view of both fans flared during Focused Pulse windup before tearing.
					if (SubStep == 0)
					{
						AimAt(PC, *Self, Fanear->TargetCenter());
						if (bRenderMode && !CapturedShots.Contains(TEXT("fanear_focus_windup")))
						{
							// Strafe sideways during focus windup so we frame both intact flared fans from a 3/4 side angle
							// and step cleanly outside the 22-deg pulse cone before firing Tearblast.
							if (Ph == EReachMachinePhase::Windup && Fanear->Windup01() >= 0.22f)
							{
								const FVector SideDir = (FanearRight * 0.90f + FanearFwd * 0.20f).GetSafeNormal2D();
								if (Fanear->Windup01() < 0.56f)
								{
									Self->AddMovementInput(SideDir, 1.f);
									return;
								}
								CaptureShot(TEXT("fanear_focus_windup"));
								ActionTime = Now;
								SubStep = 1;
								return;
							}
							if (StageElapsed < 4.0)
							{
								return;
							}
						}
						SubStep = 1;
						ActionTime = Now;
						return;
					}

					// Let the intact focus screenshot flush briefly before firing Tearblast.
					if (SubStep == 1)
					{
						AimAt(PC, *Self, Fanear->PartCenter(TargetFan));
						if (bRenderMode && FScreenshotRequest::IsScreenshotRequested() && Now - ActionTime < 0.45)
						{
							return;
						}
						SubStep = 2;
						AimSteadySince = 0.0;
					}

					AimAt(PC, *Self, Fanear->PartCenter(TargetFan));
					if (SubStep == 2)
					{
						if (Self->GetVelocity().Size2D() > 25.f)
						{
							AimSteadySince = 0.0;
							return;
						}
						if (AimSteadySince <= 0.0)
						{
							AimSteadySince = Now;
						}
						if (Now - AimSteadySince >= 0.14
							&& StageShots < MaxBreakShots
							&& Self->Combat->Action() == ECalAction::None
							&& !Self->Combat->IsDrawing())
						{
							int32 ProbePart = INDEX_NONE;
							ProbeBowShotPart(*World, *Self, *Fanear, PC.GetControlRotation(), ProbePart);
							++StageShots;
							UE_LOG(LogCalyx, Display,
								TEXT("MACHINECHECK SHOT role=1 stage=11 shot=%d action=Tear target=Fanear part=%d probePart=%d dist=%.0f phase=%s w01=%.2f"),
								StageShots, TargetFan, ProbePart, FVector::Dist2D(Self->GetActorLocation(), FanearLoc),
								Fanear->CurrentPhaseName(), Fanear->Windup01());
							Self->Combat->SkillPressed(2); // Tearblast
							ActionTime = Now;
							SubStep = 3;
						}
						return;
					}

					// Single bounded follow-up zoomed arrow if Tearblast did not detach the fan.
					if (SubStep == 3 && Now - ActionTime >= 1.5
						&& StageShots < MaxBreakShots
						&& Self->Combat->Action() == ECalAction::None
						&& !Self->Combat->IsDrawing())
					{
						Self->Combat->Guard(true);
						if (!Self->Combat->IsZoomAiming())
						{
							return;
						}
						Self->Combat->PrimaryPressed();
						ActionTime = Now;
						SubStep = 4;
						return;
					}
					if (SubStep == 4 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
					{
						++StageShots;
						UE_LOG(LogCalyx, Display,
							TEXT("MACHINECHECK SHOT role=1 stage=11 shot=%d action=Arrow(zoom) target=Fanear part=%d dist=%.0f"),
							StageShots, TargetFan, FVector::Dist2D(Self->GetActorLocation(), FanearLoc));
						Self->Combat->PrimaryReleased();
						ActionTime = Now;
						SubStep = 5;
						return;
					}
					if (SubStep == 5 && Now - ActionTime >= 0.20)
					{
						Self->Combat->Guard(false);
						if (Now - ActionTime >= 1.0)
						{
							return Finish(false, FString::Printf(
								TEXT("Fanear fan did not break within %d bounded shots (mask=0x%02x p0=%d/%d p1=%d/%d hp=%d)"),
								StageShots, static_cast<uint32>(Fanear->BrokenMask()),
								Fanear->PartHp(0), Fanear->PartMaxHp(0), Fanear->PartHp(1), Fanear->PartMaxHp(1), Fanear->Hp()));
						}
					}

					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("failed to break Fanear fan (mask=0x%02x p0=%d/%d p1=%d/%d hp=%d)"),
							static_cast<uint32>(Fanear->BrokenMask()), Fanear->PartHp(0), Fanear->PartMaxHp(0),
							Fanear->PartHp(1), Fanear->PartMaxHp(1), Fanear->Hp()));
					}
					return;
				}

				case EStage::R1_FanearVerifyLunge:
				{
					Self->Combat->Guard(false);
					const FVector FanearLoc = Fanear->GetActorLocation();
					const FVector FanearFwd = Fanear->GetActorForwardVector().GetSafeNormal2D();
					const FVector FanearRight(-FanearFwd.Y, FanearFwd.X, 0.f);
					AimAt(PC, *Self, Fanear->TargetCenter());

					const EReachMachinePhase Ph = Fanear->Phase();
					if (Ph == EReachMachinePhase::SecondaryWindup || Ph == EReachMachinePhase::SecondaryAttack)
					{
						bSawFanearLungeAfterBreak = true;
						CaptureShot(TEXT("fanear_broken_lunge"));
						if (Ph == EReachMachinePhase::SecondaryWindup && Fanear->SecondaryWindup01() >= 0.55f && Self->Combat->CanDodge())
						{
							Self->Dodge(FanearRight);
						}
						if (Ph == EReachMachinePhase::SecondaryAttack)
						{
							SubStep = 1;
						}
					}

					if (bSawFanearLungeAfterBreak && (SubStep == 1 || Ph == EReachMachinePhase::Cooldown))
					{
						if (!bLoggedLateJoinMilestone)
						{
							if (Fanear->BrokenMask() != 1 && Fanear->BrokenMask() != 2)
								return Finish(false, TEXT("A single directed Tear shot must detach exactly one fan"));
							bLoggedLateJoinMilestone = true;
							UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK MILESTONE role=1 ready_for_late_join fanear_broken=0x%02x hp=%d/%d"),
								static_cast<uint32>(Fanear->BrokenMask()), Fanear->Hp(), Fanear->MaxHp());
						}
						EnterStage(EStage::R1_WaitLateJoinAndKite, Now);
						return;
					}

					// Stand inside Close Lunge engage range (300 cm) while waiting for Stagger -> Chase -> Close Lunge.
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), FanearLoc);
					if (Dist > 265.f)
					{
						const FVector LungeBait = ClampToClearing(FanearLoc + FanearFwd * 235.f);
						MoveTowardKeepAim(*Self, LungeBait, 35.f);
					}

					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("Fanear did not perform Close Lunge after fan break (phase=%s dist=%.0f mask=0x%02x)"),
							Fanear->CurrentPhaseName(), Dist, static_cast<uint32>(Fanear->BrokenMask())));
					}
					return;
				}

				case EStage::R1_WaitLateJoinAndKite:
				{
					// One full draw into the other fan can fell it, so the partner's first arrow may also be the last.
					if (Partner != nullptr && Fanear->IsDead())
					{
						EnterStage(EStage::ClaimFanear, Now);
						return;
					}
					AimAt(PC, *Self, Fanear->TargetCenter());
					if (Fanear->IsDead() || (Fanear->BrokenMask() & 0x03u) == 0)
					{
						return Finish(false, FString::Printf(TEXT("Fanear lost broken/alive state while awaiting late join (dead=%d mask=0x%02x)"),
							Fanear->IsDead() ? 1 : 0, static_cast<uint32>(Fanear->BrokenMask())));
					}

					// Orbit smoothly to keep Fanear engaged without killing it or resetting it.
					OrbitMachine(*Self, *Fanear, FanearHome, 440.f);

					if (Partner != nullptr && HasChat(*State, PartyLine::FanearTagged))
					{
						EnterStage(EStage::R1_FinishFanear, Now);
						return;
					}
					if (StageElapsed > LateJoinWaitLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("timed out waiting %.0fs for late-joining Role 2 to hit Fanear (partner=%d)"),
							LateJoinWaitLimitSec, Partner ? 1 : 0));
					}
					return;
				}

				case EStage::R1_FinishFanear:
				{
					if (Fanear->IsDead())
					{
						EnterStage(EStage::ClaimFanear, Now);
						return;
					}
					AimAt(PC, *Self, Fanear->TargetCenter());
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), Fanear->GetActorLocation());
					if (Dist < 330.f)
					{
						OrbitMachine(*Self, *Fanear, FanearHome, 450.f);
						return;
					}
					if (SubStep == 0 && StageShots < MaxFinishShots && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
					{
						Self->Combat->PrimaryPressed();
						ActionTime = Now;
						SubStep = 1;
					}
					else if (SubStep == 1 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
					{
						++StageShots;
						Self->Combat->PrimaryReleased();
						ActionTime = Now;
						SubStep = 2;
					}
					else if (SubStep == 2 && Now - ActionTime >= 0.32)
					{
						SubStep = 0;
					}
					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("timed out finishing Fanear (hp=%d/%d shots=%d)"),
							Fanear->Hp(), Fanear->MaxHp(), StageShots));
					}
					return;
				}

				case EStage::R1_SowerProvokeAndWindup:
				{
					const FVector SowerLoc = Sower->GetActorLocation();
					AimAt(PC, *Self, Sower->TargetCenter());

					if (Sower->Phase() == EReachMachinePhase::Windup)
					{
						bSawSowerChargeBeforeBreak = true;
						EnterStage(EStage::R1_SowerBreakPlowInterrupt, Now);
						return;
					}

					// If Sower briefly scattered unprovoked, wait calmly outside detect radius for it to settle.
					if (Sower->Phase() == EReachMachinePhase::Retreat && !Sower->IsPartBroken(0))
					{
						if (StageElapsed > 10.0)
						{
							return Finish(false, TEXT("Sower stayed in unprovoked scatter too long"));
						}
						return;
					}

					const float Dist = FVector::Dist2D(Self->GetActorLocation(), SowerLoc);
					if (Sower->Phase() == EReachMachinePhase::Patrol || Sower->Phase() == EReachMachinePhase::Alert)
					{
						if (Self->GetVelocity().Size2D() > 25.f)
						{
							AimSteadySince = 0.0;
							return;
						}
						if (AimSteadySince <= 0.0)
						{
							AimSteadySince = Now;
						}
						if (SubStep == 0 && StageShots < MaxPullShots && Now - AimSteadySince >= 0.18
							&& Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
						{
							// Light unzoomed tap body arrow to provoke into Chase without damaging Plow.
							Self->Combat->PrimaryPressed();
							ActionTime = Now;
							SubStep = 1;
						}
						else if (SubStep == 1 && Now - ActionTime >= 0.10)
						{
							++StageShots;
							UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SHOT role=1 stage=41 shot=%d action=Arrow(pull) target=Sower dist=%.0f"),
								StageShots, Dist);
							Self->Combat->PrimaryReleased();
							ActionTime = Now;
							SubStep = 2;
						}
						else if (SubStep == 2 && Now - ActionTime >= 1.2)
						{
							SubStep = 0;
						}
					}
					else if (Sower->Phase() == EReachMachinePhase::Chase)
					{
						// Raise zoom early and step into 380..420 cm so Sower immediately starts Plow Charge Windup.
						Self->Combat->Guard(true);
						if (Dist > 420.f)
						{
							const FVector PullDir = (Self->GetActorLocation() - SowerLoc).GetSafeNormal2D();
							const FVector BaitSpot = ClampToClearing(SowerLoc + PullDir * 390.f);
							MoveTowardKeepAim(*Self, BaitSpot, 35.f);
						}
					}

					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("Sower never entered Plow Charge Windup (phase=%s dist=%.0f hp=%d/%d)"),
							Sower->CurrentPhaseName(), Dist, Sower->Hp(), Sower->MaxHp()));
					}
					return;
				}

				case EStage::R1_SowerBreakPlowInterrupt:
				{
					AimAt(PC, *Self, Sower->PartCenter(0));

					if (Sower->IsPartBroken(0))
					{
						Self->Combat->Guard(false);
						if (!Sower->IsPartExposed(1))
						{
							return Finish(false, TEXT("Sower fuel canister not exposed after Plow break"));
						}
						if (Sower->Phase() == EReachMachinePhase::Retreat)
						{
							bSawSowerRetreatAfterBreak = true;
							SowerBreakEpoch = Sower->Epoch();
							EnterStage(EStage::R1_SowerIgniteFuel, Now);
							return;
						}
						// Allow brief replication settle if BrokenMask arrived right before Phase.
						if (PlowBrokenAt <= 0.0)
						{
							PlowBrokenAt = Now;
						}
						if (Now - PlowBrokenAt > 0.75)
						{
							return Finish(false, FString::Printf(TEXT("Sower did not interrupt charge into Retreat on plow break (phase=%s)"),
								Sower->CurrentPhaseName()));
						}
						return;
					}

					const EReachMachinePhase Ph = Sower->Phase();
					if (Ph == EReachMachinePhase::Windup && Sower->Windup01() >= 0.35f)
					{
						CaptureShot(TEXT("sower_charge_windup"));
					}

					// Draw zoomed full-draw arrow during Windup and loose at 0.88 so trace hits stationary Plow
					// and arrow lands right as Plow Charge commits/starts.
					if (SubStep == 0)
					{
						Self->Combat->Guard(true);
						if (Ph == EReachMachinePhase::Windup && Sower->Windup01() >= 0.08f
							&& Self->Combat->IsZoomAiming()
							&& Self->Combat->Action() == ECalAction::None
							&& !Self->Combat->IsDrawing())
						{
							Self->Combat->PrimaryPressed();
							ActionTime = Now;
							SubStep = 1;
						}
						return;
					}
					if (SubStep == 1)
					{
						const bool bShotReady = (Self->Combat->Draw01() >= 0.95f)
							&& (!bRenderMode || CapturedShots.Contains(TEXT("sower_charge_windup")) || Sower->Windup01() >= 0.88f);
						const bool bReleaseWindow = (Ph == EReachMachinePhase::Windup && Sower->Windup01() >= 0.88f)
							|| Ph == EReachMachinePhase::PrimaryAttack;
						if ((bShotReady && bReleaseWindow) || Now - ActionTime >= 1.55)
						{
							int32 ProbePart = INDEX_NONE;
							ProbeBowShotPart(*World, *Self, *Sower, PC.GetControlRotation(), ProbePart);
							++StageShots;
							UE_LOG(LogCalyx, Display,
								TEXT("MACHINECHECK SHOT role=1 stage=42 shot=%d action=Arrow(zoom) target=Sower part=0 probePart=%d dist=%.0f phase=%s w01=%.2f"),
								StageShots, ProbePart, FVector::Dist2D(Self->GetActorLocation(), Sower->GetActorLocation()),
								Sower->CurrentPhaseName(), Sower->Windup01());
							Self->Combat->PrimaryReleased();
							ActionTime = Now;
							SubStep = 2;
						}
						return;
					}
					if (SubStep == 2)
					{
						if (Now - ActionTime >= 0.14)
						{
							Self->Combat->Guard(false);
							SubStep = 3;
						}
						return;
					}
					if (SubStep == 3)
					{
						// Evade if charge somehow continued past the first arrow, then single bounded Tearblast fallback.
						const float Dist = FVector::Dist2D(Self->GetActorLocation(), Sower->GetActorLocation());
						if (Ph == EReachMachinePhase::PrimaryAttack && Dist < 340.f && Self->Combat->CanDodge())
						{
							const FVector Side(-Sower->GetActorForwardVector().Y, Sower->GetActorForwardVector().X, 0.f);
							Self->Dodge(Side.GetSafeNormal2D());
						}
						if (Now - ActionTime >= 0.75
							&& !bSowerTearFallbackUsed
							&& StageShots < MaxBreakShots
							&& (Ph == EReachMachinePhase::Windup || Ph == EReachMachinePhase::PrimaryAttack)
							&& Self->Combat->Action() == ECalAction::None)
						{
							bSowerTearFallbackUsed = true;
							++StageShots;
							UE_LOG(LogCalyx, Display,
								TEXT("MACHINECHECK SHOT role=1 stage=42 shot=%d action=Tear(fallback) target=Sower dist=%.0f phase=%s"),
								StageShots, Dist, Sower->CurrentPhaseName());
							Self->Combat->SkillPressed(2);
							ActionTime = Now;
						}
					}

					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("failed to break Sower Plow during charge (phase=%s p0=%d/%d hp=%d)"),
							Sower->CurrentPhaseName(), Sower->PartHp(0), Sower->PartMaxHp(0), Sower->Hp()));
					}
					return;
				}

				case EStage::R1_SowerIgniteFuel:
				{
					Self->Combat->Guard(false);
					if (Sower->IsFuelFuseLit() || Sower->IsFuelConsumed() || Sower->FuelBurstSerial() >= 1)
					{
						bSawSowerFuseLit = Sower->IsFuelFuseLit() || bSawSowerFuseLit;
						if (Sower->IsFuelFuseLit())
						{
							CaptureShot(TEXT("sower_fuel_fuse"));
						}
						EnterStage(EStage::R1_SowerVerifyBlast, Now);
						return;
					}
					if (Sower->IsDead())
					{
						return Finish(false, FString::Printf(
							TEXT("Sower died before fuel canister was ignited (attempts=%d mask=0x%02x)"),
							FuelIgniteAttempts, static_cast<uint32>(Sower->BrokenMask())));
					}

					const FVector SowerLoc = Sower->GetActorLocation();
					const FVector SowerFwd = Sower->GetActorForwardVector().GetSafeNormal2D();
					const FVector SowerVel = Sower->GetVelocity();
					const float Speed2D = SowerVel.Size2D();
					const float TurnRate = FMath::Abs(Sower->TurnRateDegPerSec());
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), SowerLoc);
					const FVector FuelPos = Sower->PartCenter(1);
					// Slight -3 cm Z bias stays well below the drum bottom (Z=84) while centered inside the fuel capsule (Z=53..85).
					const FVector FuelAimBase = FuelPos + FVector(0.f, 0.f, -3.f);

					const FVector ToSower2D = (SowerLoc - Self->GetActorLocation()).GetSafeNormal2D();
					const float VelAlign = (Speed2D > 80.f) ? static_cast<float>(FVector::DotProduct(ToSower2D, SowerVel.GetSafeNormal2D())) : 1.f;
					const float FwdAlign = static_cast<float>(FVector::DotProduct(ToSower2D, SowerFwd));

					int32 ProbePart = INDEX_NONE;
					const FRotator StaticAim = SolveOverShoulderAim(Self->GetActorLocation(), FuelAimBase);
					const bool bCleanFuelLOS = ProbeBowShotPart(*World, *Self, *Sower, StaticAim, ProbePart) && (ProbePart == 1);

					// SubStep 0: Chase directly behind the retreating Sower into clean rear-line sight.
					if (SubStep == 0)
					{
						const FVector Vantage = ClampToRadius(SowerLoc - SowerFwd * 350.f, ValleyChaseLimitCm);
						MoveTowardKeepAim(*Self, Vantage, 50.f);
						PC.SetControlRotation(StaticAim);

						const bool bWellBehind = (Speed2D < 100.f) || (VelAlign >= 0.80f && FwdAlign >= 0.75f);
						const bool bReadyToPlant =
							!Self->Combat->IsZoomAiming()
							&& !Sower->IsExposed()
							&& bCleanFuelLOS
							&& bWellBehind
							&& TurnRate <= 45.f
							&& Dist >= 240.f && Dist <= 480.f
							&& Self->Combat->Action() == ECalAction::None
							&& Self->Combat->CooldownLeft(ECalAction::Fire) <= 0.f;

						if (bReadyToPlant)
						{
							SubStep = 1;
							AimSteadySince = 0.0;
							ActionTime = Now;
						}
					}
					// SubStep 1: Plant feet completely stationary so ServerOrigin == ClientOrigin,
					// hold steady velocity-led ControlRotation for 0.18s across 50ms lag, then fire Fire Arrow.
					else if (SubStep == 1)
					{
						const float LeadSec = Speed2D > 100.f ? FuelLeadSeconds() : 0.0f;
						const FVector LeadPoint = FuelAimBase + SowerVel * LeadSec;
						const FRotator LeadAim = SolveOverShoulderAim(Self->GetActorLocation(), LeadPoint);
						PC.SetControlRotation(LeadAim);

						const bool bLostWindow = !bCleanFuelLOS
							|| TurnRate > 65.f
							|| Dist > 650.f
							|| (Speed2D >= 100.f && VelAlign < 0.72f);
						if (bLostWindow)
						{
							SubStep = 0;
							AimSteadySince = 0.0;
							return;
						}

						const float SelfSpeed = Self->GetVelocity().Size2D();
						if (SelfSpeed > 18.f)
						{
							AimSteadySince = 0.0;
							return;
						}
						if (AimSteadySince <= 0.0)
						{
							AimSteadySince = Now;
						}
						if (Now - AimSteadySince >= 0.18
							&& Self->Combat->Action() == ECalAction::None
							&& Self->Combat->CooldownLeft(ECalAction::Fire) <= 0.f)
						{
							++FuelIgniteAttempts;
							UE_LOG(LogCalyx, Display,
								TEXT("MACHINECHECK SHOT role=1 stage=43 attempt=%d action=Fire target=Sower part=1 probePart=%d dist=%.0f sowerSpeed=%.0f sowerTurn=%.1f align=%.2f selfSpeed=%.0f zoom=%d hp=%d"),
								FuelIgniteAttempts, ProbePart, Dist, Speed2D, TurnRate, VelAlign, SelfSpeed,
								Self->Combat->IsZoomAiming() ? 1 : 0, Sower->Hp());
							Self->Combat->SkillPressed(0); // Fire Arrow
							ActionTime = Now;
							SubStep = 2;
							return;
						}
					}
					// SubStep 2: Await server fuse confirmation; bounded retry only if Sower still has safe HP margin.
					else if (SubStep == 2)
					{
						// The arrow leaves along the aim at the end of its draw, so keep leading the fuel until then.
						const bool bStillDrawing = Self->Combat->IsSkillDrawing() || Now - ActionTime < 0.1;
						const FRotator DrawAim = bStillDrawing && Speed2D > 100.f
							? SolveOverShoulderAim(Self->GetActorLocation(), FuelAimBase + SowerVel * FuelLeadSeconds()) : StaticAim;
						PC.SetControlRotation(DrawAim);
						// The half second of drawing, give or take the delay: the script wants the arrow to match one of these.
						if (Now - ActionTime >= 0.35 && Now - ActionTime <= 0.65)
							UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK LEAD attempt=%d pitch=%.4f yaw=%.4f"), FuelIgniteAttempts, DrawAim.Pitch, DrawAim.Yaw);
						if (Now - ActionTime >= 1.2)
						{
							if (LastReportedAttempt != FuelIgniteAttempts)
							{
								LastReportedAttempt = FuelIgniteAttempts;
								UE_LOG(LogCalyx, Display,
									TEXT("MACHINECHECK INFO role=1 fire_miss_or_body attempt=%d sowerHp=%d/%d fuse=%d consumed=%d lastHitDmg=%d lastHitPart=%d"),
									FuelIgniteAttempts, Sower->Hp(), Sower->MaxHp(),
									Sower->IsFuelFuseLit() ? 1 : 0, Sower->IsFuelConsumed() ? 1 : 0,
									Sower->LastHitDamage(), Sower->LastHitPart());
							}

							if (FuelIgniteAttempts >= MaxFuelIgniteAttempts)
							{
								return Finish(false, FString::Printf(
									TEXT("failed to ignite Sower fuel within %d bounded Fire Arrow attempts (hp=%d/%d lastPart=%d)"),
									FuelIgniteAttempts, Sower->Hp(), Sower->MaxHp(), Sower->LastHitPart()));
							}
							if (Sower->Hp() < 95)
							{
								return Finish(false, FString::Printf(
									TEXT("Sower HP (%d) too low after attempt %d to retry Fire Arrow safely before 2s fuse (lastPart=%d)"),
									Sower->Hp(), FuelIgniteAttempts, Sower->LastHitPart()));
							}
							// Follow Sower while Fire Arrow cooldown completes before final bounded attempt.
							const FVector Vantage = ClampToRadius(SowerLoc - SowerFwd * 360.f, ValleyChaseLimitCm);
							MoveTowardKeepAim(*Self, Vantage, 70.f);
							if (Self->Combat->CooldownLeft(ECalAction::Fire) <= 0.f)
							{
								SubStep = 0;
								AimSteadySince = 0.0;
							}
						}
					}

					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(
							TEXT("timed out igniting Sower exposed fuel (attempts=%d exposed=%d fuse=%d consumed=%d dist=%.0f probePart=%d speed=%.0f turn=%.1f hp=%d)"),
							FuelIgniteAttempts, Sower->IsPartExposed(1) ? 1 : 0, Sower->IsFuelFuseLit() ? 1 : 0,
							Sower->IsFuelConsumed() ? 1 : 0, Dist, ProbePart, Speed2D, TurnRate, Sower->Hp()));
					}
					return;
				}

				case EStage::R1_SowerVerifyBlast:
				{
					AimAt(PC, *Self, Sower->TargetCenter());
					if (Sower->IsFuelFuseLit())
					{
						bSawSowerFuseLit = true;
						CaptureShot(TEXT("sower_fuel_fuse"));
					}

					// Follow at comfortable distance without dealing damage while the 2.0s fuse ticks.
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), Sower->GetActorLocation());
					if (Dist > 480.f)
					{
						MoveTowardKeepAim(*Self, Sower->GetActorLocation(), 380.f);
					}

					if (Sower->IsFuelConsumed() && Sower->FuelBurstSerial() >= 1)
					{
						if (Sower->FuelBurstSerial() != 1)
						{
							return Finish(false, FString::Printf(TEXT("expected 1 fuel blast, saw %u"), Sower->FuelBurstSerial()));
						}
						if (Sower->IsFuelFuseLit())
						{
							return Finish(false, TEXT("fuel fuse remained lit after detonation"));
						}
						if (!Sower->IsPartBroken(1))
						{
							return Finish(false, TEXT("Sower fuel part bit 1 not marked broken after detonation"));
						}
						if (BlastSeenAt <= 0.0)
						{
							BlastSeenAt = Now;
						}
						if (Now - BlastSeenAt < 0.35)
						{
							return;
						}
						if (Sower->IsDead())
						{
							EnterStage(EStage::ClaimSower, Now);
							return;
						}
						// If Sower survived the 90-damage blast, finish cleanly with bounded Bow arrows.
						if (SubStep == 0 && StageShots < MaxFinishShots && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
						{
							Self->Combat->PrimaryPressed();
							ActionTime = Now;
							SubStep = 1;
						}
						else if (SubStep == 1 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
						{
							++StageShots;
							Self->Combat->PrimaryReleased();
							ActionTime = Now;
							SubStep = 2;
						}
						else if (SubStep == 2 && Now - ActionTime >= 0.35)
						{
							SubStep = 0;
						}
						return;
					}

					if (Sower->IsDead() && Sower->FuelBurstSerial() == 0)
					{
						return Finish(false, TEXT("Sower died before fuel fuse detonated"));
					}
					if (StageElapsed > 12.0)
					{
						return Finish(false, FString::Printf(TEXT("timed out waiting for Sower fuel detonation (fuse=%d consumed=%d burst=%u hp=%d)"),
							Sower->IsFuelFuseLit() ? 1 : 0, Sower->IsFuelConsumed() ? 1 : 0, Sower->FuelBurstSerial(), Sower->Hp()));
					}
					return;
				}

				default:
					break;
				}
			}

			// =================================================================
			// ROLE 2 FLOW (Late-joining Scout)
			// =================================================================
			if (Role == 2)
			{
				switch (Stage)
				{
				case EStage::R2_FanearParticipate:
				{
					if (Fanear->IsDead())
					{
						if (FanearHitsLanded < 1)
						{
							return Finish(false, TEXT("Fanear died before Role 2 landed a participating hit"));
						}
						EnterStage(EStage::ClaimFanear, Now);
						return;
					}

					const FVector FanearLoc = Fanear->GetActorLocation();
					AimAt(PC, *Self, Fanear->TargetCenter());
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), FanearLoc);

					if (Dist > 640.f)
					{
						const FVector Approach = ClampToClearing(FanearLoc + (Self->GetActorLocation() - FanearLoc).GetSafeNormal2D() * 480.f);
						MoveTowardKeepAim(*Self, Approach, 50.f);
						AimSteadySince = 0.0;
						return;
					}
					if (Dist < 320.f)
					{
						OrbitMachine(*Self, *Fanear, FanearHome, 460.f);
						return;
					}

					if (FanearHitsLanded >= 1)
					{
						SendParty(*State, PartyLine::FanearTagged);
					}

					if (AimSteadySince <= 0.0)
					{
						AimSteadySince = Now;
					}
					if (SubStep == 0 && StageShots < MaxFinishShots && Now - AimSteadySince >= 0.16
						&& Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
					{
						Self->Combat->PrimaryPressed();
						ActionTime = Now;
						SubStep = 1;
					}
					else if (SubStep == 1 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
					{
						++StageShots;
						Self->Combat->PrimaryReleased();
						ActionTime = Now;
						SubStep = 2;
					}
					else if (SubStep == 2 && Now - ActionTime >= 0.35)
					{
						SubStep = 0;
					}
					if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, FString::Printf(TEXT("Role 2 timed out participating on Fanear (hits=%d hp=%d/%d)"),
							FanearHitsLanded, Fanear->Hp(), Fanear->MaxHp()));
					}
					return;
				}

				case EStage::R2_SowerObserveAndAssist:
				{
					const FVector SowerLoc = Sower->GetActorLocation();
					const FVector SowerVel = Sower->GetVelocity();
					const float LeadSec = SowerVel.Size2D() > 100.f ? FuelLeadSeconds() : 0.0f;
					AimAt(PC, *Self, Sower->TargetCenter() + SowerVel * LeadSec);

					if (!Sower->IsPartBroken(0)
						&& (Sower->Phase() == EReachMachinePhase::Windup || Sower->Phase() == EReachMachinePhase::PrimaryAttack))
					{
						bSawSowerChargeBeforeBreak = true;
					}
					if (Sower->IsPartBroken(0))
					{
						if (SowerBreakEpoch == 0)
						{
							SowerBreakEpoch = Sower->Epoch();
						}
						if (!Sower->IsPartExposed(1) && !Sower->IsFuelConsumed() && !Sower->IsDead())
						{
							return Finish(false, TEXT("Role 2 did not see exposed fuel canister after Sower plow break"));
						}
						if (Sower->Phase() == EReachMachinePhase::Retreat)
						{
							bSawSowerRetreatAfterBreak = true;
						}
					}
					if (Sower->IsFuelFuseLit())
					{
						bSawSowerFuseLit = true;
					}

					// Stay in easy bow range after plow break, but NEVER fire before Role 1 lights the fuel fuse!
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), SowerLoc);
					if (Sower->IsPartBroken(0) && !Sower->IsFuelFuseLit() && !Sower->IsFuelConsumed() && Dist > 580.f)
					{
						MoveTowardKeepAim(*Self, SowerLoc, 460.f);
						AimSteadySince = 0.0;
					}

					// Once fuse is lit: plant feet briefly and fire ONE Fire Arrow (if HP >= 94) to prove duplicate
					// Fire does NOT double-fuse/blast, OR a light 20-dmg tap arrow (if HP >= 45) for participation credit.
					if (Sower->IsFuelFuseLit() && SowerHitsLanded == 0 && Role2FuseShots < MaxRole2FuseShots && !Sower->IsDead())
					{
						int32 ProbePart = INDEX_NONE;
						const FVector FuelAimBase = Sower->PartCenter(1) + FVector(0.f, 0.f, -3.f);
						const bool bFuelLOS = ProbeBowShotPart(*World, *Self, *Sower,
							SolveOverShoulderAim(Self->GetActorLocation(), FuelAimBase), ProbePart)
							&& (ProbePart == 1);
						const FVector AimTarget = (bFuelLOS ? FuelAimBase : Sower->TargetCenter()) + SowerVel * LeadSec;
						AimAt(PC, *Self, AimTarget);

						if (Self->GetVelocity().Size2D() > 25.f)
						{
							AimSteadySince = 0.0;
						}
						else
						{
							if (AimSteadySince <= 0.0)
							{
								AimSteadySince = Now;
							}
							if (Now - AimSteadySince >= 0.14 && Self->Combat->Action() == ECalAction::None)
							{
								if (Role2FuseShots == 0 && Sower->Hp() >= 94 && Self->Combat->CooldownLeft(ECalAction::Fire) <= 0.f)
								{
									++Role2FuseShots;
									UE_LOG(LogCalyx, Display,
										TEXT("MACHINECHECK SHOT role=2 stage=50 shot=%d action=Fire(dup_fuse_check) target=Sower fuelLOS=%d dist=%.0f hp=%d"),
										Role2FuseShots, bFuelLOS ? 1 : 0, Dist, Sower->Hp());
									Self->Combat->SkillPressed(0);
									ActionTime = Now;
								}
								else if (Sower->Hp() >= 45 && (Role2FuseShots == 0 || Now - ActionTime >= 0.65))
								{
									if (SubStep == 0 && !Self->Combat->IsDrawing())
									{
										Self->Combat->PrimaryPressed();
										ActionTime = Now;
										SubStep = 1;
									}
									// Let go sooner and the arrow waits on the string, then leaves along an older aim.
									else if (SubStep == 1 && (Self->Combat->Draw01() >= CalyxWeapons::Draw().MinTapDraw + 0.05f || Now - ActionTime >= 0.8))
									{
										++Role2FuseShots;
										UE_LOG(LogCalyx, Display,
											TEXT("MACHINECHECK SHOT role=2 stage=50 shot=%d action=Arrow(tag) target=Sower dist=%.0f hp=%d"),
											Role2FuseShots, Dist, Sower->Hp());
										Self->Combat->PrimaryReleased();
										ActionTime = Now;
										SubStep = 0;
									}
								}
							}
						}
					}

					// After single detonation, help finish Sower if it survived the 90-dmg blast.
					if (Sower->IsFuelConsumed() && Sower->FuelBurstSerial() == 1 && !Sower->IsDead())
					{
						if (BlastSeenAt <= 0.0)
						{
							BlastSeenAt = Now;
						}
						if (Now - BlastSeenAt >= 0.35 && StageShots < MaxFinishShots && Self->Combat->Action() == ECalAction::None && !Self->Combat->IsDrawing())
						{
							Self->Combat->PrimaryPressed();
							ActionTime = Now;
							SubStep = 10;
						}
						else if (SubStep == 10 && (Self->Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
						{
							++StageShots;
							Self->Combat->PrimaryReleased();
							SubStep = 0;
						}
					}

					if (Sower->IsDead())
					{
						if (!Sower->IsPartBroken(0) || !bSawSowerRetreatAfterBreak || !Sower->IsFuelConsumed() || Sower->FuelBurstSerial() != 1)
						{
							return Finish(false, FString::Printf(
								TEXT("Role 2 missing Sower invariants (plow=%d retreat=%d fuse=%d consumed=%d burst=%u)"),
								Sower->IsPartBroken(0) ? 1 : 0, bSawSowerRetreatAfterBreak ? 1 : 0,
								bSawSowerFuseLit ? 1 : 0, Sower->IsFuelConsumed() ? 1 : 0, Sower->FuelBurstSerial()));
						}
						if (SowerHitsLanded < 1)
						{
							return Finish(false, TEXT("Role 2 did not land a participating hit on Sower"));
						}
						EnterStage(EStage::ClaimSower, Now);
						return;
					}

					if (StageElapsed > 45.0)
					{
						return Finish(false, FString::Printf(TEXT("Role 2 timed out observing Sower (phase=%s mask=0x%02x fuse=%d burst=%u hp=%d)"),
							Sower->CurrentPhaseName(), static_cast<uint32>(Sower->BrokenMask()),
							Sower->IsFuelFuseLit() ? 1 : 0, Sower->FuelBurstSerial(), Sower->Hp()));
					}
					return;
				}

				default:
					break;
				}
			}

			// =================================================================
			// SHARED STAGES: ClaimFanear, ApproachSower, ClaimSower, WaitFinish
			// =================================================================
			if (Stage == EStage::ClaimFanear)
			{
				if (StepClaimWreck(PC, *Self, *Fanear, TEXT("fanear_wreck_claim"), FanearSalvageEarned, Now, StageElapsed))
				{
					SendParty(*State, Role == 1 ? PartyLine::FanearClaimed1 : PartyLine::FanearClaimed2);
					if (HasChat(*State, PartyLine::FanearClaimed1) && HasChat(*State, PartyLine::FanearClaimed2))
					{
						EnterStage(EStage::ApproachSower, Now);
					}
					else if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, TEXT("timed out waiting for partner to finish Fanear salvage claim"));
					}
				}
				return;
			}

			if (Stage == EStage::ApproachSower)
			{
				const FVector SowerLoc = Sower->GetActorLocation();
				const FVector DesiredOffset = (Role == 1) ? FVector(-720.f, -80.f, 0.f) : FVector(-680.f, -290.f, 0.f);
				const FVector Staging = ClampToClearing(SowerLoc + DesiredOffset);
				AimAt(PC, *Self, Sower->TargetCenter());

				if (MoveTowardKeepAim(*Self, Staging, 65.f))
				{
					if (Role == 2)
					{
						SendParty(*State, PartyLine::SowerReady);
						EnterStage(EStage::R2_SowerObserveAndAssist, Now);
					}
					else if (HasChat(*State, PartyLine::SowerReady))
					{
						if (Sower->IsPartBroken(0) || Sower->IsPartExposed(1) || Sower->IsDead() || Sower->FuelBurstSerial() != 0)
						{
							return Finish(false, FString::Printf(TEXT("Sower not intact at staging (mask=0x%02x dead=%d burst=%u)"),
								static_cast<uint32>(Sower->BrokenMask()), Sower->IsDead() ? 1 : 0, Sower->FuelBurstSerial()));
						}
						// A teammate may have killed the Fanear during our next draw.
						// Release held inputs before starting a fresh engagement.
						Self->Combat->CancelInput();
						EnterStage(EStage::R1_SowerProvokeAndWindup, Now);
					}
					else if (StageElapsed > DefaultStageLimitSec)
					{
						return Finish(false, TEXT("Role 1 timed out waiting for Role 2 at Sower staging"));
					}
				}
				else if (StageElapsed > DefaultStageLimitSec)
				{
					return Finish(false, FString::Printf(TEXT("failed to reach Sower staging (dist=%.0f)"),
						FVector::Dist2D(Self->GetActorLocation(), Staging)));
				}
				return;
			}

			if (Stage == EStage::ClaimSower)
			{
				if (StepClaimWreck(PC, *Self, *Sower, TEXT("sower_wreck_claim"), SowerSalvageEarned, Now, StageElapsed))
				{
					if (SowerSalvageEarned != 2)
					{
						return Finish(false, FString::Printf(TEXT("Sower salvage expected 2 (1 base + 1 plow), got %d"), SowerSalvageEarned));
					}
					SendParty(*State, Role == 1 ? PartyLine::SowerClaimed1 : PartyLine::SowerClaimed2);
					EnterStage(EStage::WaitFinish, Now);
				}
				return;
			}

			if (Stage == EStage::WaitFinish)
			{
				if (HasChat(*State, PartyLine::SowerClaimed1) && HasChat(*State, PartyLine::SowerClaimed2))
				{
					if (ActionTime <= 0.0)
					{
						ActionTime = Now;
					}
					if (Now - ActionTime >= 0.35)
					{
						if (Role == 1)
						{
							return Finish(true, FString::Printf(
								TEXT("fanear_break+lunge_no_pulse+sower_plow_interrupt_retreat+single_fuel_blast+salvage(fanear=%d,sower=%d,total=%d)"),
								FanearSalvageEarned, SowerSalvageEarned, Self->Hunt->Salvage));
						}
						return Finish(true, FString::Printf(
							TEXT("late_join_broken(mask=0x%02x,hp=%d/%d)+sower_retreat_single_blast+salvage(fanear=%d,sower=%d,total=%d)"),
							static_cast<uint32>(LateJoinFanearMask), LateJoinFanearHp, LateJoinFanearMaxHp,
							FanearSalvageEarned, SowerSalvageEarned, Self->Hunt->Salvage));
					}
				}
				else if (StageElapsed > DefaultStageLimitSec)
				{
					return Finish(false, TEXT("timed out waiting for partner final completion chat"));
				}
			}
		}
	};

	FClientRunner& ClientState()
	{
		static FClientRunner Runner;
		return Runner;
	}
} // namespace

bool IsServerEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxMachineCheck"));
	return bEnabled;
}

bool IsClientEnabled()
{
	static const bool bEnabled = ParseClientRole() > 0;
	return bEnabled;
}

void SpawnTestMachines(UWorld* World)
{
	if (!IsServerEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	FServerMonitor& S = ServerState();
	if (S.World.Get() != World)
	{
		S.Reset(World);
	}
	if (S.bSpawned)
	{
		return;
	}

	AReachMachine* Fanear = FindMachine(World, ECalMachine::Fanear);
	if (!Fanear)
	{
		Fanear = SpawnDeferredMachine(*World, ECalMachine::Fanear, FanearHome, 180.f);
	}
	AReachMachine* Sower = FindMachine(World, ECalMachine::Sower);
	if (!Sower)
	{
		Sower = SpawnDeferredMachine(*World, ECalMachine::Sower, SowerHome, 180.f);
	}

	S.Fanear = Fanear;
	S.Sower = Sower;
	S.bSpawned = (Fanear != nullptr && Sower != nullptr);

	if (S.bSpawned)
	{
		UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SERVER spawned fanear=(%.0f,%.0f,%.0f) sower=(%.0f,%.0f,%.0f)"),
			Fanear->GetActorLocation().X, Fanear->GetActorLocation().Y, Fanear->GetActorLocation().Z,
			Sower->GetActorLocation().X, Sower->GetActorLocation().Y, Sower->GetActorLocation().Z);
	}
}

void TickServer(UWorld* World, float /*Dt*/)
{
	if (!IsServerEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	FServerMonitor& S = ServerState();
	if (S.World.Get() != World)
	{
		S.Reset(World);
	}
	if (!S.bSpawned)
	{
		SpawnTestMachines(World);
	}
	if (S.bFinished || !S.Fanear.IsValid() || !S.Sower.IsValid())
	{
		return;
	}

	const AReachMachine* Fanear = S.Fanear.Get();
	const AReachMachine* Sower = S.Sower.Get();

	LogServerHitBreadcrumb(*Fanear, S.LastFanearHitSerial);
	LogServerHitBreadcrumb(*Sower, S.LastSowerHitSerial);

	// Gather live connected characters.
	TArray<ACalyxCharacter*, TInlineAllocator<4>> Players;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->Hunt)
		{
			Players.Add(*It);
		}
	}

	// ---- Authoritative Fanear checks ----
	if (!S.bFanearBrokePart && (Fanear->BrokenMask() & 0x03u) != 0)
	{
		S.bFanearBrokePart = true;
		S.FanearEpoch = Fanear->Epoch();
		UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SERVER fanear_part_broken mask=0x%02x hp=%d/%d"),
			static_cast<uint32>(Fanear->BrokenMask()), Fanear->Hp(), Fanear->MaxHp());
	}
	if (S.bFanearBrokePart && Fanear->Epoch() == S.FanearEpoch)
	{
		if (!Fanear->IsDead())
		{
			if (Fanear->Phase() == EReachMachinePhase::Windup || Fanear->Phase() == EReachMachinePhase::PrimaryAttack)
			{
				return S.Fail(FString::Printf(TEXT("Fanear entered Focused Pulse (%s) after fan break"), Fanear->CurrentPhaseName()));
			}
			if (Fanear->Phase() == EReachMachinePhase::SecondaryWindup || Fanear->Phase() == EReachMachinePhase::SecondaryAttack)
			{
				S.bFanearLungeAfterBreak = true;
			}
			if (Players.Num() >= 2 && !S.bSawLateJoinBrokenFanear)
			{
				S.bSawLateJoinBrokenFanear = true;
				UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SERVER late_join_observed players=%d fanear_mask=0x%02x hp=%d/%d"),
					Players.Num(), static_cast<uint32>(Fanear->BrokenMask()), Fanear->Hp(), Fanear->MaxHp());
			}
		}
		else
		{
			if (S.FanearExpectedSalvage == 0)
			{
				S.FanearExpectedSalvage = ExpectedSalvageFor(*Fanear);
			}
			for (const ACalyxCharacter* Player : Players)
			{
				const FString& Id = Player->HuntGuestId();
				if (Id.IsEmpty())
				{
					continue;
				}
				if (Fanear->EarnedSalvage(Player))
				{
					S.FanearEarnedGuests.Add(Id);
				}
			}
		}
	}

	// ---- Authoritative Sower checks ----
	if (!S.bSowerPlowBroke)
	{
		if (Sower->Phase() == EReachMachinePhase::Windup || Sower->Phase() == EReachMachinePhase::PrimaryAttack)
		{
			S.bSowerChargeBeforeBreak = true;
		}
		if (Sower->IsPartBroken(0))
		{
			S.bSowerPlowBroke = true;
			S.SowerEpoch = Sower->Epoch();
			S.bSowerCanisterExposed = Sower->IsPartExposed(1);
			S.bSowerInterruptedToRetreat = (Sower->Phase() == EReachMachinePhase::Retreat);
			UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SERVER sower_plow_broken chargeBefore=%d phase=%s exposed=%d hp=%d/%d"),
				S.bSowerChargeBeforeBreak ? 1 : 0, Sower->CurrentPhaseName(), S.bSowerCanisterExposed ? 1 : 0, Sower->Hp(), Sower->MaxHp());

			if (!S.bSowerChargeBeforeBreak)
			{
				return S.Fail(TEXT("Sower plow broke before Plow Charge began"));
			}
			if (!S.bSowerInterruptedToRetreat)
			{
				return S.Fail(FString::Printf(TEXT("Sower plow break did not interrupt into Retreat (phase=%s)"), Sower->CurrentPhaseName()));
			}
			if (!S.bSowerCanisterExposed)
			{
				return S.Fail(TEXT("Sower fuel canister not exposed on plow break"));
			}
		}
	}
	else if (Sower->Epoch() == S.SowerEpoch)
	{
		if (!Sower->IsDead()
			&& (Sower->Phase() == EReachMachinePhase::Windup || Sower->Phase() == EReachMachinePhase::PrimaryAttack))
		{
			return S.Fail(FString::Printf(TEXT("Sower entered Plow Charge (%s) after plow break"), Sower->CurrentPhaseName()));
		}
		if (Sower->IsFuelFuseLit())
		{
			S.bSowerFuseLit = true;
		}
		if (Sower->FuelBurstSerial() > 1)
		{
			return S.Fail(FString::Printf(TEXT("Sower fuel exploded %u times (expected 1)"), Sower->FuelBurstSerial()));
		}
		if (Sower->FuelBurstSerial() == 1 && Sower->IsFuelConsumed() && !Sower->IsFuelFuseLit())
		{
			S.bSowerSingleBlast = true;
		}
		if (Sower->IsDead())
		{
			if (S.SowerExpectedSalvage == 0)
			{
				S.SowerExpectedSalvage = ExpectedSalvageFor(*Sower);
			}
			for (const ACalyxCharacter* Player : Players)
			{
				const FString& Id = Player->HuntGuestId();
				if (Id.IsEmpty())
				{
					continue;
				}
				if (Sower->EarnedSalvage(Player))
				{
					S.SowerEarnedGuests.Add(Id);
				}
			}
		}
	}

	// ---- Authoritative salvage credit & no-duplicate monitor ----
	for (const ACalyxCharacter* Player : Players)
	{
		const FString& Id = Player->HuntGuestId();
		if (Id.IsEmpty())
		{
			continue;
		}
		const int32 Cur = Player->Hunt->Salvage;
		int32& Prev = S.ObservedSalvage.FindOrAdd(Id, 0);
		if (Cur < Prev)
		{
			return S.Fail(FString::Printf(TEXT("player %s salvage decreased (%d -> %d)"), *Player->SeatName(), Prev, Cur));
		}
		if (Cur > Prev)
		{
			const int32 Gain = Cur - Prev;
			Prev = Cur;
			if (S.FanearExpectedSalvage > 0 && !S.FanearClaimedGuests.Contains(Id) && Gain == S.FanearExpectedSalvage)
			{
				S.FanearClaimedGuests.Add(Id);
			}
			else if (S.SowerExpectedSalvage > 0 && !S.SowerClaimedGuests.Contains(Id) && Gain == S.SowerExpectedSalvage)
			{
				S.SowerClaimedGuests.Add(Id);
			}
			else
			{
				return S.Fail(FString::Printf(TEXT("unexpected or duplicate salvage gain=%d total=%d for %s (fanearExp=%d sowerExp=%d)"),
					Gain, Cur, *Player->SeatName(), S.FanearExpectedSalvage, S.SowerExpectedSalvage));
			}
		}
	}

	// Emit server pass once every authoritative invariant is proven across both guests.
	const bool bAllServerChecksPassed =
		S.bFanearBrokePart
		&& S.bFanearLungeAfterBreak
		&& S.bSawLateJoinBrokenFanear
		&& S.FanearEarnedGuests.Num() >= 2
		&& S.FanearClaimedGuests.Num() >= 2
		&& S.bSowerChargeBeforeBreak
		&& S.bSowerPlowBroke
		&& S.bSowerInterruptedToRetreat
		&& S.bSowerCanisterExposed
		&& S.bSowerFuseLit
		&& S.bSowerSingleBlast
		&& S.SowerEarnedGuests.Num() >= 2
		&& S.SowerClaimedGuests.Num() >= 2;

	if (bAllServerChecksPassed)
	{
		S.Pass(FString::Printf(
			TEXT("fanear_break+lunge_no_pulse+late_join+sower_interrupt_retreat+single_fuel_blast+claims(fanear=%d*%d,sower=%d*%d)"),
			S.FanearClaimedGuests.Num(), S.FanearExpectedSalvage,
			S.SowerClaimedGuests.Num(), S.SowerExpectedSalvage));
	}
}

void TickClient(ACalyxController& PC, float Dt)
{
	if (!IsClientEnabled() || !PC.IsLocalController())
	{
		return;
	}

	FClientRunner& Runner = ClientState();
	if (Runner.OwnerPC.Get() != &PC)
	{
		Runner.Init(PC, ParseClientRole());
	}
	Runner.Step(PC, Dt);
}
} // namespace ReachMachineCheck

#endif // WITH_EDITOR
