#include "CalyxHuntSaveCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxExperience.h"
#include "CalyxGear.h"
#include "CalyxMachineData.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxSocial.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ScrapHound.h"
#include "SeekerAppearanceComponent.h"
#include "AssetCompilingManager.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

namespace CalyxHuntSaveCheck
{
namespace
{
	constexpr double StartupTimeoutSec = 55.0;
	constexpr double StageTimeoutSec = 30.0;
	constexpr double FightStageTimeoutSec = 130.0;
	constexpr double Phase1TotalTimeoutSec = 220.0;
	constexpr double Phase2TotalTimeoutSec = 70.0;
	constexpr double Phase3TotalTimeoutSec = 45.0;
	constexpr float CombatQuietWaitSec = 3.25f;

	// Phase 2 close-while-playing checkpoint proof constraints (strictly below 30s periodic CheckpointIntervalSec).
	constexpr double ArrivalSettleSec = 0.65;
	constexpr double QuitPoseSettleSec = 0.40;
	constexpr float MinQuitMoveDistanceCm = 100.f;
	constexpr double MaxPlayingTimeBeforeQuitSec = 25.0;

	constexpr const TCHAR* HeroName = TEXT("Sora Briar");
	const FVector HoundHome(300.f, 0.f, 0.f);
	const FVector BowOpeningSpot(-500.f, -140.f, 0.f);
	const FVector SafeLogoutSpot(-720.f, -120.f, 0.f);

	FCalLook MakeHeroLook()
	{
		FCalLook L;
		L.Build = 1;
		L.Face = 3;
		L.Tone = 2;
		L.Style = 2;
		L.Hair = 4;
		L.Iris = 2;
		L.Freckles = 1;
		L.Mark = 1;
		L.Pigment = 1;
		L.Dye = 2;
		L.bHideHelmet = false;
		return L;
	}

	int32 ParsePhase()
	{
		int32 Phase = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxHuntSaveCheck="), Phase) && Phase >= 1 && Phase <= 3)
		{
			return Phase;
		}
		return 0;
	}

	FString ParseTestId()
	{
		FString Id;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileTest="), Id);
		return Id;
	}

	FString ParseShotsDir()
	{
		FString Dir;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxHuntSaveShots="), Dir);
		return Dir;
	}

	bool IsRenderClient()
	{
		return !FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))
			&& FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
	}

	const TCHAR* StepName(ECalProfileStep Step)
	{
		switch (Step)
		{
		case ECalProfileStep::Guest:   return TEXT("Guest");
		case ECalProfileStep::Choose:  return TEXT("Choose");
		case ECalProfileStep::Loading: return TEXT("Loading");
		case ECalProfileStep::Create:  return TEXT("Create");
		case ECalProfileStep::Ready:   return TEXT("Ready");
		case ECalProfileStep::Playing: return TEXT("Playing");
		case ECalProfileStep::Failed:  return TEXT("Failed");
		default:                       return TEXT("Unknown");
		}
	}

	bool StatsNearlyEqual(const FCalGearStats& A, const FCalGearStats& B)
	{
		constexpr float Eps = 1e-3f;
		return A.Armor == B.Armor
			&& A.Power == B.Power
			&& FMath::IsNearlyEqual(A.HitScale, B.HitScale, Eps)
			&& FMath::IsNearlyEqual(A.WeakScale, B.WeakScale, Eps)
			&& FMath::IsNearlyEqual(A.TearScale, B.TearScale, Eps)
			&& FMath::IsNearlyEqual(A.FrostScale, B.FrostScale, Eps)
			&& FMath::IsNearlyEqual(A.DamageTaken, B.DamageTaken, Eps)
			&& FMath::IsNearlyEqual(A.HealingScale, B.HealingScale, Eps)
			&& FMath::IsNearlyEqual(A.RegenScale, B.RegenScale, Eps)
			&& FMath::IsNearlyEqual(A.CooldownScale, B.CooldownScale, Eps)
			&& FMath::IsNearlyEqual(A.ThreatScale, B.ThreatScale, Eps);
	}

	bool ProgressEquivalent(const FCalProgress& A, const FCalProgress& B, FString& OutDiff)
	{
		if (A.Name != B.Name || !(A.Look == B.Look)
			|| A.XP != B.XP || A.SpearXP != B.SpearXP || A.BowXP != B.BowXP
			|| A.Shards != B.Shards || A.Salvage != B.Salvage || A.Revision != B.Revision)
		{
			OutDiff = FString::Printf(
				TEXT("scalar mismatch (Name '%s' vs '%s', XP %d/%d, BowXP %d/%d, SpearXP %d/%d, Shards %d/%d, Salvage %d/%d, Rev %d/%d)"),
				*A.Name, *B.Name, A.XP, B.XP, A.BowXP, B.BowXP, A.SpearXP, B.SpearXP,
				A.Shards, B.Shards, A.Salvage, B.Salvage, A.Revision, B.Revision);
			return false;
		}
		if (A.Items.Num() != B.Items.Num())
		{
			OutDiff = FString::Printf(TEXT("item count mismatch (%d vs %d)"), A.Items.Num(), B.Items.Num());
			return false;
		}
		for (const FCalItemRow& Row : A.Items)
		{
			const FCalItemRow* Match = CalyxGear::Find(B, Row.Id);
			if (!Match || !(*Match == Row))
			{
				OutDiff = FString::Printf(TEXT("item mismatch Guid=%s Kind=%u"),
					*Row.Id.ToString(EGuidFormats::Digits), static_cast<uint32>(Row.Kind));
				return false;
			}
		}
		return true;
	}

	const FCalItemRow* FindItemByKind(const FCalProgress& State, ECalItem Kind)
	{
		return State.Items.FindByPredicate([Kind](const FCalItemRow& Row)
		{
			return Row.Kind == Kind && Row.Quantity > 0;
		});
	}

	AScrapHound* FindHound(UWorld* World)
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

	bool IsGroundedAndSettled(const ACalyxCharacter& Self)
	{
		const UCharacterMovementComponent* Move = Self.GetCharacterMovement();
		return Move != nullptr
			&& Move->IsMovingOnGround()
			&& Self.GetVelocity().SizeSquared2D() < 4.f
			&& (!Self.Combat || (!Self.Combat->IsSwapping() && Self.Combat->Action() == ECalAction::None));
	}

	bool IsSafeGroundedMoveTarget(const UWorld& World, const ACalyxCharacter& Self, const FVector& StartLoc, const FVector& Candidate)
	{
		// Keep well clear of Scrap-Hound patrol/aggro (550 cm buffer) and inside the flat clearing rim.
		if (FVector::Dist2D(Candidate, HoundHome) < 700.f)
		{
			return false;
		}
		if (FVector2D(Candidate.X, Candidate.Y).Size() > 1650.f)
		{
			return false;
		}

		const UCapsuleComponent* Capsule = Self.GetCapsuleComponent();
		const float Radius = Capsule ? FMath::Max(10.f, Capsule->GetScaledCapsuleRadius()) : 38.f;
		const float HalfHeight = Capsule ? FMath::Max(20.f, Capsule->GetScaledCapsuleHalfHeight()) : 92.f;

		FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxQuitProofMove), false, &Self);
		const FVector Dest(Candidate.X, Candidate.Y, StartLoc.Z);
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius + 6.f, FMath::Max(16.f, HalfHeight - 8.f));

		FHitResult SweepHit;
		if (World.SweepSingleByChannel(SweepHit, StartLoc, Dest, FQuat::Identity, ECC_Pawn, Shape, Params))
		{
			return false;
		}
		if (World.OverlapBlockingTestByChannel(Dest, FQuat::Identity, ECC_Pawn, Shape, Params))
		{
			return false;
		}
		return true;
	}

	/** Picks an unobstructed safe nearby point (~165-171 cm away) in a free direction away from the Scrap-Hound. */
	FVector ChooseFreeNearbyTarget(const UWorld& World, const ACalyxCharacter& Self, const FVector& StartLoc)
	{
		static const FVector2D CandidateOffsets[] = {
			FVector2D(-165.f,  -45.f),
			FVector2D(-150.f,   90.f),
			FVector2D( -45.f, -165.f),
			FVector2D( -45.f,  165.f),
			FVector2D(-165.f,    0.f),
			FVector2D(   0.f, -165.f),
			FVector2D(   0.f,  165.f),
			FVector2D( 120.f, -120.f),
		};
		for (const FVector2D& Offset : CandidateOffsets)
		{
			const FVector Candidate(StartLoc.X + Offset.X, StartLoc.Y + Offset.Y, StartLoc.Z);
			if (IsSafeGroundedMoveTarget(World, Self, StartLoc, Candidate))
			{
				return Candidate;
			}
		}
		const FVector Away = FVector(StartLoc.X - HoundHome.X, StartLoc.Y - HoundHome.Y, 0.f).GetSafeNormal2D();
		const FVector Dir = Away.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : Away;
		return StartLoc + Dir * 160.f;
	}

	/** Exact match for CalyxStrikes.cpp over-shoulder sight ray: Origin + (0,0,55) + Right*48 + Up*22. */
	FRotator SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint)
	{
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

	void AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint)
	{
		PC.SetControlRotation(SolveOverShoulderAim(Self.GetActorLocation(), TargetPoint));
	}

	bool MoveToward(ACalyxController& PC, ACalyxCharacter& Self, const FVector& Target, float ToleranceCm, bool bSlowApproach)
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

	void KiteFromHound(ACalyxController& PC, ACalyxCharacter& Self, const AScrapHound& Hound)
	{
		const FVector At = Self.GetActorLocation();
		const FVector HoundLoc = Hound.GetActorLocation();
		const FVector Away = FVector(At.X - HoundLoc.X, At.Y - HoundLoc.Y, 0.f).GetSafeNormal2D();
		const float Dist = FVector::Dist2D(At, HoundLoc);

		const FVector FromHome = FVector(At.X - HoundHome.X, At.Y - HoundHome.Y, 0.f);
		const float HomeDist = FromHome.Size();
		const FVector Radial = HomeDist > 10.f ? (FromHome / HomeDist) : FVector(-1.f, 0.f, 0.f);
		const FVector TanCCW(-Radial.Y, Radial.X, 0.f);
		const FVector TanCW(Radial.Y, -Radial.X, 0.f);
		const FVector OrbitTan = (FVector::Dist2D(At + TanCCW * 300.f, HoundLoc) >= FVector::Dist2D(At + TanCW * 300.f, HoundLoc))
			? TanCCW : TanCW;

		constexpr float DesiredOrbitR = 720.f;
		const float RadialPull = FMath::Clamp((DesiredOrbitR - HomeDist) / 280.f, -0.85f, 0.85f);
		FVector MoveDir = (OrbitTan + Radial * RadialPull + Away * (Dist < 480.f ? 0.9f : 0.3f)).GetSafeNormal2D();
		if (MoveDir.IsNearlyZero())
		{
			MoveDir = Away.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : Away;
		}

		if (Dist < 340.f && Hound.GetPhase() == EScrapHoundPhase::Windup && Hound.Windup01() >= 0.55f
			&& Self.Combat && Self.Combat->CanDodge())
		{
			Self.Combat->CancelInput();
			Self.Dodge(MoveDir);
			return;
		}

		FRotator Face = MoveDir.Rotation();
		Face.Pitch = -8.f;
		Face.Roll = 0.f;
		PC.SetControlRotation(Face);
		Self.AddMovementInput(MoveDir, 1.f);
	}

	enum class EStage : uint8
	{
		WaitChoose = 0,

		// Phase 1: Create -> Real Bow Fight -> F Loot -> Dup F -> Out-of-Combat Equip -> Live Relogin -> Clean SignOut
		P1_OpenSlot1,
		P1_CreateHero,
		P1_EnterIfReady,
		P1_SwapToBowAndApproach,
		P1_FightHound,
		P1_ApproachAndLootViaF,
		P1_VerifyDuplicateFNoOp,
		P1_WaitOutOfCombatAndEquipMantle,
		P1_MoveToSafeSpotBeforeRelogin,
		P1_SignOutForRelogin,
		P1_ReloginOpenSlot1,
		P1_ReloginEnterAndVerify,
		P1_FinalCleanSignOut,

		// Phase 2: Fresh Server Restart -> Open Persisted Slot 1 -> Enter & Verify -> Optional Shot -> Move -> Settle -> Close While Playing
		P2_OpenPersistedSlot1,
		P2_EnterPersistedSlot1,
		P2_WaitArrivalSettled,
		P2_CaptureShotIfRendered,
		P2_MoveBeforeClose,
		P2_SettleAndCloseWhilePlaying,

		// Phase 3: Fresh Server/World Read After Shutdown -> Open -> Enter -> Verify Changed Restored Pose & Gear -> Clean SignOut
		P3_OpenPersistedSlot1,
		P3_EnterPersistedSlot1,
		P3_WaitRestoredPoseSettled,
		P3_CleanSignOut,

		Done,
	};

	struct FRunner
	{
		int32 Phase = 0;
		bool bInitialized = false;
		EStage Stage = EStage::WaitChoose;
		bool bSent = false;
		int32 SubStep = 0;

		double ProcessStarted = 0.0;
		double ActiveStarted = 0.0;
		double StageEntered = 0.0;
		double ActionTime = 0.0;
		double AimLockedAt = 0.0;
		double KiteStartedAt = 0.0;

		// Phase 2 close-while-playing movement & settle tracking
		double PlayingEnteredAt = 0.0;
		double SettleStartedAt = 0.0;
		FVector P2ArrivalPos = FVector::ZeroVector;
		FVector P2QuitTargetPos = FVector::ZeroVector;

		uint32 LastImpactSerial = 0;
		int32 HoundHitsLanded = 0;
		bool bJawBrokeDuringFight = false;
		uint8 KilledBrokenMask = 0;
		int32 ExpectedSalvageGain = 1;

		int32 PriorRevision = 0;
		int32 PreClaimSalvage = 0;
		int32 KillXP = 0; // what this Hound paid at its death. The wreck pays none.
		int32 PreClaimBowXP = 0;
		int32 PreClaimSpearXP = 0;
		int32 PreClaimShards = 0;

		int32 AfterClaimRevision = 0;
		int32 AfterClaimSalvage = 0;
		int32 AfterClaimXP = 0;
		int32 AfterClaimBowXP = 0;
		int32 AfterClaimShards = 0;
		int32 AfterClaimItems = 0;

		FGuid MantleId;
		FCalGearStats PreEquipBowStats;
		FCalProgress SnapshotAfterEquip;
		FCalOutfit OutfitAfterEquip;
		FCalOutfit ExpectedStarter;

		FString ShotsDir;
		bool bShotRequested = false;
		double ShotReadyAt = 0.0;

		// Summary fields for final PASS line (cross-checked across phases by check_hunt_save.py)
		int32 FinalSalvage = 0;
		int32 FinalXP = 0;
		int32 FinalBowXP = 0;
		int32 FinalRevision = 0;

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StageEntered = Now;
			bSent = false;
			SubStep = 0;
			ActionTime = 0.0;
			AimLockedAt = 0.0;
			KiteStartedAt = 0.0;
			SettleStartedAt = 0.0;
		}

		void Finish(bool bPassed, const FString& Detail)
		{
			if (Stage == EStage::Done)
			{
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("HUNTSAVECHECK %s phase=%d stage=%d %s"),
				bPassed ? TEXT("PASS") : TEXT("FAIL"), Phase, static_cast<int32>(Stage), *Detail);
			Stage = EStage::Done;
			FPlatformMisc::RequestExit(false);
		}

		void DrainHoundImpacts(const ACalyxCharacter& Self, const AScrapHound& Hound)
		{
			for (const FCalyxImpact& Imp : Self.RecentImpacts())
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

		static bool HasChatToken(const ACalyxPlayerState& PS, const TCHAR* Token)
		{
			return PS.GetVisibleChatHistory().ContainsByPredicate([Token](const FCalyxChatMessage& M)
			{
				return M.Text == Token;
			});
		}

		bool AssertStatsMatch(const UCalyxProfileComponent& Profile, const TCHAR* Context)
		{
			const FCalGearStats CompBow = Profile.Stats(true);
			const FCalGearStats RuleBow = CalyxGear::Stats(Profile.Progress(), true);
			if (!StatsNearlyEqual(CompBow, RuleBow))
			{
				Finish(false, FString::Printf(TEXT("%s Bow stats mismatch (Comp Armor=%d Power=%d vs Rule Armor=%d Power=%d)"),
					Context, CompBow.Armor, CompBow.Power, RuleBow.Armor, RuleBow.Power));
				return false;
			}
			const FCalGearStats CompSpear = Profile.Stats(false);
			const FCalGearStats RuleSpear = CalyxGear::Stats(Profile.Progress(), false);
			if (!StatsNearlyEqual(CompSpear, RuleSpear))
			{
				Finish(false, FString::Printf(TEXT("%s Spear stats mismatch (Comp Armor=%d Power=%d vs Rule Armor=%d Power=%d)"),
					Context, CompSpear.Armor, CompSpear.Power, RuleSpear.Armor, RuleSpear.Power));
				return false;
			}
			return true;
		}

		bool VerifyPersistedReady(const UCalyxProfileComponent& Profile, const TCHAR* Context)
		{
			const FCalProgress& P = Profile.Progress();
			const FCalItemRow* WornBack = CalyxGear::Worn(P, ECalSlot::Back);
			if (P.Name != HeroName
				|| !(P.Look == MakeHeroLook())
				|| P.XP < CalyxExperience::KillWorth(1)
				|| P.BowXP < 85
				|| P.SpearXP != 0
				|| P.Shards < 28
				|| P.Salvage < 1
				|| P.Revision < 3
				|| !WornBack || WornBack->Kind != ECalItem::HoundMantle)
			{
				Finish(false, FString::Printf(
					TEXT("%s persisted Ready state incomplete (Name='%s' XP=%d BowXP=%d SpearXP=%d Shards=%d Salvage=%d Rev=%d BackKind=%u)"),
					Context, *P.Name, P.XP, P.BowXP, P.SpearXP, P.Shards, P.Salvage, P.Revision,
					WornBack ? static_cast<uint32>(WornBack->Kind) : 0u));
				return false;
			}
			return true;
		}

		bool VerifyPersistedPlaying(const ACalyxCharacter& Self, const UCalyxProfileComponent& Profile, const TCHAR* Context)
		{
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;
			const FCalProgress& P = Profile.Progress();
			if (!Profile.AllowsPlay()
				|| !Profile.Worn().bActive
				|| !(Profile.Worn().Look == MakeHeroLook())
				|| Profile.Worn().Back != MantleDesign
				|| !(Profile.Worn() == CalyxGear::Outfit(P))
				|| Self.Weapon != ECalyxWeapon::Bow
				|| Self.Hunt->Salvage != P.Salvage)
			{
				Finish(false, FString::Printf(
					TEXT("%s persisted Playing state mismatch (back=%u weapon=%d huntSalvage=%d profileSalvage=%d)"),
					Context, Profile.Worn().Back, static_cast<int32>(Self.Weapon), Self.Hunt->Salvage, P.Salvage));
				return false;
			}
			if (!AssertStatsMatch(Profile, Context))
			{
				return false;
			}
			if (IsRenderClient() && (!IsValid(Self.Outfit) || !Self.Outfit->IsMantleEquipped()))
			{
				Finish(false, FString::Printf(TEXT("%s rendered client did not restore HoundMantle on USeekerAppearanceComponent"), Context));
				return false;
			}
			FinalSalvage = P.Salvage;
			FinalXP = P.XP;
			FinalBowXP = P.BowXP;
			FinalRevision = P.Revision;
			return true;
		}

		void Tick(ACalyxController& PC)
		{
			if (Stage == EStage::Done)
			{
				return;
			}

			const double Now = FPlatformTime::Seconds();
			if (!bInitialized)
			{
				bInitialized = true;
				Phase = ParsePhase();
				ShotsDir = ParseShotsDir();
				ProcessStarted = Now;
				StageEntered = Now;
				ExpectedStarter = CalyxGear::Outfit(CalyxGear::Starter(HeroName, MakeHeroLook()));
				UE_LOG(LogCalyx, Display, TEXT("HUNTSAVECHECK START phase=%d testId=%s render=%d"),
					Phase, *ParseTestId(), IsRenderClient() ? 1 : 0);
			}

			if (ActiveStarted <= 0.0)
			{
				if (Now - ProcessStarted > StartupTimeoutSec)
				{
					Finish(false, FString::Printf(TEXT("timed out waiting %.0fs to connect and reach Choose"), StartupTimeoutSec));
					return;
				}
			}
			else
			{
				const double TotalLimit = (Phase == 1) ? Phase1TotalTimeoutSec
					: ((Phase == 2) ? Phase2TotalTimeoutSec : Phase3TotalTimeoutSec);
				if (Now - ActiveStarted > TotalLimit)
				{
					Finish(false, FString::Printf(TEXT("timed out after %.1fs in phase=%d"), Now - ActiveStarted, Phase));
					return;
				}
			}

			UWorld* World = PC.GetWorld();
			if (!World || World->GetNetMode() != NM_Client)
			{
				return;
			}

			ACalyxCharacter* Self = Cast<ACalyxCharacter>(PC.GetPawn());
			ACalyxPlayerState* PS = PC.GetPlayerState<ACalyxPlayerState>();
			if (!IsValid(Self) || !IsValid(Self->Profile) || !IsValid(Self->Combat)
				|| !IsValid(Self->Hunt) || !IsValid(PS) || !Self->IsLocallyControlled())
			{
				return;
			}

			UCalyxProfileComponent& Profile = *Self->Profile;
			if (Profile.Step() == ECalProfileStep::Failed)
			{
				Finish(false, FString::Printf(TEXT("entered ECalProfileStep::Failed notice='%s'"), *Profile.Notice()));
				return;
			}

			const float Z = Self->GetActorLocation().Z;
			if (Z < -400.f || Z > 950.f)
			{
				Finish(false, FString::Printf(TEXT("character out of vertical bounds pos=%s"), *Self->GetActorLocation().ToCompactString()));
				return;
			}

			AScrapHound* Hound = FindHound(World);
			if (Hound && Phase == 1)
			{
				DrainHoundImpacts(*Self, *Hound);
			}

			const double CurrentStageLimit = (Stage == EStage::P1_FightHound) ? FightStageTimeoutSec : StageTimeoutSec;
			if (Stage != EStage::WaitChoose && Now - StageEntered > CurrentStageLimit)
			{
				Finish(false, FString::Printf(
					TEXT("stage timeout (%.1fs) step=%s busy=%d rev=%d salvage=%d xp=%d bowXp=%d hits=%d houndHp=%d/%d pos=%s psName='%s' notice='%s'"),
					Now - StageEntered, StepName(Profile.Step()), Profile.Busy() ? 1 : 0,
					Profile.Progress().Revision, Profile.Progress().Salvage, Profile.Progress().XP,
					Profile.Progress().BowXP, HoundHitsLanded,
					Hound ? Hound->Hp : -1, Hound ? Hound->MaxHp : -1,
					*Self->GetActorLocation().ToCompactString(), *PS->GetGuestDisplayName(), *Profile.Notice()));
				return;
			}

			if (Stage == EStage::WaitChoose)
			{
				if (!Profile.Enabled() || Profile.Step() != ECalProfileStep::Choose)
				{
					return;
				}
				if (Profile.AllowsPlay() || Profile.Playing() || Profile.Worn().bActive)
				{
					Finish(false, TEXT("profile must not allow play or show active outfit while in Choose"));
					return;
				}
				ActiveStarted = Now;
				if (Phase == 1)
				{
					EnterStage(EStage::P1_OpenSlot1, Now);
				}
				else if (Phase == 2)
				{
					EnterStage(EStage::P2_OpenPersistedSlot1, Now);
				}
				else
				{
					EnterStage(EStage::P3_OpenPersistedSlot1, Now);
				}
				return;
			}

			if (Phase == 1)
			{
				TickPhase1(PC, World, *Self, *PS, Profile, Hound, Now);
			}
			else if (Phase == 2)
			{
				TickPhase2(PC, World, *Self, *PS, Profile, Now);
			}
			else
			{
				TickPhase3(PC, World, *Self, *PS, Profile, Now);
			}
		}

		// =====================================================================
		// Phase 1: Create -> Real Fight -> F Loot -> Dup F -> Equip -> Relogin
		// =====================================================================

		void TickPhase1(
			ACalyxController& PC,
			UWorld* World,
			ACalyxCharacter& Self,
			ACalyxPlayerState& PS,
			UCalyxProfileComponent& Profile,
			AScrapHound* Hound,
			double Now)
		{
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;

			switch (Stage)
			{
			case EStage::P1_OpenSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(1);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					Finish(false, TEXT("Slot 1 already existed on a fresh -CalyxProfileTest DB"));
					return;
				}
				if (Profile.Step() == ECalProfileStep::Create && Profile.LocalSlot() == 1)
				{
					EnterStage(EStage::P1_CreateHero, Now);
				}
				return;

			case EStage::P1_CreateHero:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerCreate(HeroName, MakeHeroLook());
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					EnterStage(EStage::P1_EnterIfReady, Now);
					return;
				}
				if (Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == HeroName)
				{
					EnterStage(EStage::P1_SwapToBowAndApproach, Now);
				}
				return;

			case EStage::P1_EnterIfReady:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == HeroName)
				{
					EnterStage(EStage::P1_SwapToBowAndApproach, Now);
				}
				return;

			case EStage::P1_SwapToBowAndApproach:
			{
				if (!Hound) return;
				if (!bSent)
				{
					const FCalProgress& P = Profile.Progress();
					if (!Profile.AllowsPlay() || !(Profile.Worn() == ExpectedStarter)
						|| P.XP != 0 || P.BowXP != 0 || P.SpearXP != 0 || P.Salvage != 0
						|| FindItemByKind(P, ECalItem::HoundMantle) != nullptr)
					{
						Finish(false, FString::Printf(TEXT("Unexpected starter state XP=%d BowXP=%d Salvage=%d Back=%u"),
							P.XP, P.BowXP, P.Salvage, Profile.Worn().Back));
						return;
					}
					if (!Profile.AllowsSkill(true, 0) || !Profile.AllowsSkill(true, 1) || !Profile.AllowsSkill(true, 2)
						|| Profile.AllowsSkill(true, 3))
					{
						Finish(false, TEXT("Starter Mastery 1 must allow Bow skills 0..2 and lock slot 3"));
						return;
					}
					if (!AssertStatsMatch(Profile, TEXT("Starter"))) return;
					bSent = true;
					if (Self.Weapon != ECalyxWeapon::Bow)
					{
						Self.SwapWeapon();
					}
				}
				if (Self.Weapon != ECalyxWeapon::Bow || Self.Combat->IsSwapping())
				{
					return;
				}
				if (MoveToward(PC, Self, BowOpeningSpot, 45.f, true))
				{
					AimAt(PC, Self, Hound->JawCenter());
					UE_LOG(LogCalyx, Display, TEXT("HUNTSAVECHECK MILESTONE phase=1 bow_ready_for_hunt houndHp=%d/%d"),
						Hound->Hp, Hound->MaxHp);
					EnterStage(EStage::P1_FightHound, Now);
				}
				return;
			}

			case EStage::P1_FightHound:
			{
				if (!Hound) return;
				if (Self.Hunt->IsDefeated())
				{
					Finish(false, TEXT("Seeker was defeated by Scrap-Hound during live fight"));
					return;
				}
				if (Hound->IsJawBroken())
				{
					bJawBrokeDuringFight = true;
				}
				if (Hound->IsDead())
				{
					Self.Combat->CancelInput();
					Self.SetAiming(false);
					if (HoundHitsLanded < 2)
					{
						Finish(false, FString::Printf(TEXT("Hound died without real hit receipts (hits=%d)"), HoundHitsLanded));
						return;
					}
					KilledBrokenMask = Hound->BrokenMask();
					const int32 BrokenCount = ((KilledBrokenMask & 1u) ? 1 : 0) + ((KilledBrokenMask & 2u) ? 1 : 0);
					ExpectedSalvageGain = 1 + BrokenCount;

					const FCalProgress& P = Profile.Progress();
					PriorRevision = P.Revision;
					PreClaimSalvage = P.Salvage;
					CalyxExperience::FKill Kill;
					Kill.Level = Hound->Level();
					Kill.Weight = CalyxMachines::Get(ECalMachine::Hound).XpWeight;
					Kill.Tier = CalyxMachines::Tier(Hound->Tier()).Xp;
					Kill.Parts = BrokenCount;
					KillXP = FMath::RoundToInt32(CalyxExperience::Worth(Kill) * CalyxExperience::GapScale(Kill.Level - 1));
					PreClaimBowXP = P.BowXP;
					PreClaimSpearXP = P.SpearXP;
					PreClaimShards = P.Shards;

					UE_LOG(LogCalyx, Display,
						TEXT("HUNTSAVECHECK MILESTONE phase=1 hound_killed hits=%d jawBroken=%d brokenMask=%u expectedSalvage=%d hp=%d"),
						HoundHitsLanded, bJawBrokeDuringFight ? 1 : 0, static_cast<uint32>(KilledBrokenMask),
						ExpectedSalvageGain, Self.Hunt->Hp);
					EnterStage(EStage::P1_ApproachAndLootViaF, Now);
					return;
				}

				const float Dist = FVector::Dist2D(Self.GetActorLocation(), Hound->GetActorLocation());
				const bool bNeedEmergencyDodge = (Dist < 340.f
					&& Hound->GetPhase() == EScrapHoundPhase::Windup
					&& Hound->Windup01() >= 0.55f
					&& Self.Combat->CanDodge());
				const bool bShouldKite = bNeedEmergencyDodge
					|| (Dist < 400.f && !Hound->IsStaggered() && !Self.Combat->IsDrawing()
						&& Self.Combat->Action() == ECalAction::None
						&& (KiteStartedAt <= 0.0 || Now - KiteStartedAt < 1.15));

				if (bShouldKite)
				{
					if (KiteStartedAt <= 0.0)
					{
						KiteStartedAt = Now;
					}
					KiteFromHound(PC, Self, *Hound);
					AimLockedAt = 0.0;
					SubStep = 0;
					return;
				}
				if (Dist >= 460.f || (KiteStartedAt > 0.0 && Now - KiteStartedAt >= 1.15))
				{
					KiteStartedAt = 0.0;
				}

				// Aim at Jaw weakpoint while intact, then Torso once snapped.
				const FVector TargetPt = Hound->IsJawBroken() ? Hound->TargetCenter() : Hound->JawCenter();
				AimAt(PC, Self, TargetPt);
				if (AimLockedAt <= 0.0)
				{
					AimLockedAt = Now;
				}
				if (Now - AimLockedAt < 0.22 || Self.Combat->Action() != ECalAction::None)
				{
					return;
				}

				if (!Self.Combat->IsDrawing())
				{
					if (SubStep == 1 && Now - ActionTime >= 0.55)
					{
						SubStep = 0;
					}
					// Use only Mastery-unlocked Bow skills: Frost (1) -> Tear (2) -> Fire (0).
					constexpr int32 BowSkills[] = { 1, 2, 0 };
					bool bCast = false;
					for (int32 SlotIdx : BowSkills)
					{
						if (Profile.AllowsSkill(true, SlotIdx) && Self.Combat->CooldownLeftForSlot(SlotIdx) <= 0.f)
						{
							Self.Combat->SkillPressed(SlotIdx);
							ActionTime = Now;
							SubStep = 0;
							bCast = true;
							break;
						}
					}
					if (!bCast && (SubStep == 0 || (SubStep == 2 && Now - ActionTime >= 0.42)))
					{
						Self.Combat->PrimaryPressed();
						ActionTime = Now;
						SubStep = 1;
					}
				}
				else if (SubStep == 1 && (Self.Combat->Draw01() >= 0.95f || Now - ActionTime >= 1.6))
				{
					Self.Combat->PrimaryReleased();
					ActionTime = Now;
					SubStep = 2;
				}
				return;
			}

			case EStage::P1_ApproachAndLootViaF:
			{
				if (!Hound || !Hound->IsDead())
				{
					Finish(false, TEXT("Scrap-Hound disappeared or respawned before F loot completed"));
					return;
				}
				if (!bSent)
				{
					if (!MoveToward(PC, Self, Hound->GetActorLocation(), 210.f, true))
					{
						return;
					}
					if (!Self.Hunt->CanSalvage(Hound) || Profile.Busy())
					{
						return;
					}
					// Claim holding the other weapon. XP belongs to the contributor's shot.
					if (Self.Combat->IsSwapping() || Self.Combat->Action() != ECalAction::None) return;
					if (Self.Weapon != ECalyxWeapon::Spear)
					{
						Self.SwapWeapon();
						return;
					}
					UE_LOG(LogCalyx, Display, TEXT("HUNTSAVECHECK MILESTONE phase=1 bow_kill_claim_held_spear"));
					bSent = true;
					Self.Hunt->ServerInteract(); // Real F press
					return;
				}

				if (Profile.Busy()) return;
				const FCalProgress& P = Profile.Progress();
				const FCalItemRow* MantleRow = FindItemByKind(P, ECalItem::HoundMantle);
				if (P.Revision <= PriorRevision || !MantleRow)
				{
					return;
				}

				const int32 BrokenCount = ((KilledBrokenMask & 1u) ? 1 : 0) + ((KilledBrokenMask & 2u) ? 1 : 0);
				const int32 MinExpectedBowXp = 85 + BrokenCount * 15;
				const int32 MinExpectedShards = 28 + BrokenCount * 6;

				if (P.Salvage != PreClaimSalvage + ExpectedSalvageGain || Self.Hunt->Salvage != P.Salvage)
				{
					Finish(false, FString::Printf(
						TEXT("Salvage mismatch after F loot (profile=%d hunt=%d expected=%d brokenMask=%u)"),
						P.Salvage, Self.Hunt->Salvage, PreClaimSalvage + ExpectedSalvageGain, static_cast<uint32>(KilledBrokenMask)));
					return;
				}
				if (P.XP != KillXP
					|| P.BowXP < PreClaimBowXP + MinExpectedBowXp
					|| P.SpearXP != PreClaimSpearXP
					|| P.Shards < PreClaimShards + MinExpectedShards)
				{
					Finish(false, FString::Printf(
						TEXT("Progression mismatch after F loot (XP=%d, the kill pays %d, BowXP=%d SpearXP=%d Shards=%d)"),
						P.XP, KillXP, P.BowXP, P.SpearXP, P.Shards));
					return;
				}
				if (MantleRow->Equipped != ECalSlot::None || Profile.Worn().Back != 0)
				{
					Finish(false, FString::Printf(TEXT("Earned HoundMantle should enter bag before manual equip (slot=%u back=%u)"),
						static_cast<uint32>(MantleRow->Equipped), Profile.Worn().Back));
					return;
				}
				if (Self.Hunt->CanSalvage(Hound))
				{
					Finish(false, TEXT("Hound wreck remained salvageable after successful F claim"));
					return;
				}

				MantleId = MantleRow->Id;
				AfterClaimRevision = P.Revision;
				AfterClaimSalvage = P.Salvage;
				AfterClaimXP = P.XP;
				AfterClaimBowXP = P.BowXP;
				AfterClaimShards = P.Shards;
				AfterClaimItems = P.Items.Num();

				UE_LOG(LogCalyx, Display,
					TEXT("HUNTSAVECHECK MILESTONE phase=1 f_loot_committed salvage=%d xp=%d bowXp=%d spearXp=%d shards=%d rev=%d"),
					P.Salvage, P.XP, P.BowXP, P.SpearXP, P.Shards, P.Revision);
				EnterStage(EStage::P1_VerifyDuplicateFNoOp, Now);
				return;
			}

			case EStage::P1_VerifyDuplicateFNoOp:
			{
				if (!bSent)
				{
					if (Profile.Busy()) return;
					if (Hound && FVector::Dist2D(Self.GetActorLocation(), Hound->GetActorLocation()) > AScrapHound::LootClaimRadius - 60.f)
					{
						Finish(false, TEXT("Drifted out of corpse range before duplicate F check"));
						return;
					}
					// Send duplicate F followed by a reliable /say echo barrier to prove server processed both in order.
					Self.Hunt->ServerInteract();
					ECalyxChatChannel OutChan = ECalyxChatChannel::Say;
					PS.SubmitChatInput(TEXT("/say dup_f_barrier"), ECalyxChatChannel::Say, OutChan);
					bSent = true;
					return;
				}

				if (Profile.Busy() || !HasChatToken(PS, TEXT("dup_f_barrier")))
				{
					return;
				}

				const FCalProgress& P = Profile.Progress();
				if (P.Salvage != AfterClaimSalvage
					|| Self.Hunt->Salvage != AfterClaimSalvage
					|| P.XP != AfterClaimXP
					|| P.BowXP != AfterClaimBowXP
					|| P.Shards != AfterClaimShards
					|| P.Items.Num() != AfterClaimItems
					|| P.Revision != AfterClaimRevision
					|| Profile.Worn().Back != 0)
				{
					Finish(false, FString::Printf(
						TEXT("Duplicate F mutated progress (salvage %d->%d hunt=%d xp %d->%d items %d->%d rev %d->%d back=%u)"),
						AfterClaimSalvage, P.Salvage, Self.Hunt->Salvage, AfterClaimXP, P.XP,
						AfterClaimItems, P.Items.Num(), AfterClaimRevision, P.Revision, Profile.Worn().Back));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("HUNTSAVECHECK MILESTONE phase=1 duplicate_f_noop_verified salvage=%d rev=%d"),
					P.Salvage, P.Revision);
				EnterStage(EStage::P1_WaitOutOfCombatAndEquipMantle, Now);
				return;
			}

			case EStage::P1_WaitOutOfCombatAndEquipMantle:
			{
				if (!bSent)
				{
					if (Profile.Busy()) return;
					if (Self.Combat->IsSwapping()) return;
					if (Self.Weapon != ECalyxWeapon::Bow)
					{
						Self.SwapWeapon();
						return;
					}
					if (Self.Combat->Action() != ECalAction::None
						|| Self.Combat->IsSwapping()
						|| Self.Combat->IsDrawing()
						|| Self.Combat->IsAiming()
						|| Self.bAiming
						|| Self.IsDodging())
					{
						Self.Combat->CancelInput();
						Self.SetAiming(false);
						return;
					}
					if (Self.Hunt->LastHitTime > -50.f
						&& (World->GetTimeSeconds() - Self.Hunt->LastHitTime) < CombatQuietWaitSec)
					{
						return;
					}
					PreEquipBowStats = Profile.Stats(true);
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(MantleId, true);
					return;
				}

				if (Profile.Busy()) return;
				if (Profile.Progress().Revision <= PriorRevision)
				{
					return;
				}

				const FCalProgress& P = Profile.Progress();
				const FCalItemRow* WornBack = CalyxGear::Worn(P, ECalSlot::Back);
				if (!WornBack || WornBack->Id != MantleId || WornBack->Kind != ECalItem::HoundMantle)
				{
					Finish(false, FString::Printf(TEXT("HoundMantle not equipped in Back slot after ServerEquip (notice='%s')"),
						*Profile.Notice()));
					return;
				}
				if (!Profile.Worn().bActive || Profile.Worn().Back != MantleDesign || !(Profile.Worn() == CalyxGear::Outfit(P)))
				{
					Finish(false, FString::Printf(TEXT("Profile outfit mismatch after equipping HoundMantle (back=%u expected=%u)"),
						Profile.Worn().Back, MantleDesign));
					return;
				}
				if (!AssertStatsMatch(Profile, TEXT("Post-equip"))) return;

				const FCalGearStats PostEquipStats = Profile.Stats(true);
				// What this mantle gives. A rolled one has its own numbers, and bonus stats can add to both.
				int32 MantleArmor = CalyxGear::Armor(*WornBack), MantlePower = CalyxGear::Power(*WornBack);
				for (const FCalAffix& Affix : WornBack->Affixes)
				{
					if (Affix.Stat == ECalAffix::Guard) MantleArmor += Affix.Value;
					else if (Affix.Stat == ECalAffix::Might) MantlePower += Affix.Value;
				}
				if (PostEquipStats.Armor != PreEquipBowStats.Armor + MantleArmor
					|| PostEquipStats.Power != PreEquipBowStats.Power + MantlePower)
				{
					Finish(false, FString::Printf(
						TEXT("Equipping HoundMantle did not apply expected Armor(+%d)/Power(+%d) delta (Armor %d->%d Power %d->%d)"),
						MantleArmor, MantlePower, PreEquipBowStats.Armor, PostEquipStats.Armor,
						PreEquipBowStats.Power, PostEquipStats.Power));
					return;
				}
				if (IsRenderClient() && (!IsValid(Self.Outfit) || !Self.Outfit->IsMantleEquipped()))
				{
					Finish(false, TEXT("Rendered client did not show HoundMantle on USeekerAppearanceComponent"));
					return;
				}

				SnapshotAfterEquip = P;
				OutfitAfterEquip = Profile.Worn();
				FinalSalvage = P.Salvage;
				FinalXP = P.XP;
				FinalBowXP = P.BowXP;
				FinalRevision = P.Revision;

				UE_LOG(LogCalyx, Display,
					TEXT("HUNTSAVECHECK MILESTONE phase=1 mantle_equipped back=%u armor=%d->%d power=%d->%d mantleShown=%d rev=%d"),
					Profile.Worn().Back, PreEquipBowStats.Armor, PostEquipStats.Armor,
					PreEquipBowStats.Power, PostEquipStats.Power,
					(IsValid(Self.Outfit) && Self.Outfit->IsMantleEquipped()) ? 1 : 0, P.Revision);
				EnterStage(EStage::P1_MoveToSafeSpotBeforeRelogin, Now);
				return;
			}

			case EStage::P1_MoveToSafeSpotBeforeRelogin:
				// Walk clear of Hound spawn so checkpoint is grounded in the safe clearing before signing out.
				if (MoveToward(PC, Self, SafeLogoutSpot, 60.f, false))
				{
					EnterStage(EStage::P1_SignOutForRelogin, Now);
				}
				return;

			case EStage::P1_SignOutForRelogin:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerSignOut();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Choose)
				{
					if (Profile.AllowsPlay() || Profile.LocalSlot() != 0 || Profile.Worn().bActive || Profile.Progress().Items.Num() != 0)
					{
						Finish(false, TEXT("ServerSignOut did not cleanly clear local profile state"));
						return;
					}
					EnterStage(EStage::P1_ReloginOpenSlot1, Now);
				}
				return;

			case EStage::P1_ReloginOpenSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(1);
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Ready)
				{
					FString Diff;
					if (Profile.LocalSlot() != 1 || !ProgressEquivalent(Profile.Progress(), SnapshotAfterEquip, Diff))
					{
						Finish(false, FString::Printf(TEXT("Relogin Ready progress mismatch: %s"), *Diff));
						return;
					}
					EnterStage(EStage::P1_ReloginEnterAndVerify, Now);
				}
				return;

			case EStage::P1_ReloginEnterAndVerify:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == HeroName)
				{
					FString Diff;
					if (!Profile.AllowsPlay()
						|| !(Profile.Worn() == OutfitAfterEquip)
						|| !ProgressEquivalent(Profile.Progress(), SnapshotAfterEquip, Diff)
						|| Self.Weapon != ECalyxWeapon::Bow
						|| Self.Hunt->Salvage != SnapshotAfterEquip.Salvage)
					{
						Finish(false, FString::Printf(
							TEXT("Live relogin Playing state mismatch (weapon=%d huntSalvage=%d diff='%s')"),
							static_cast<int32>(Self.Weapon), Self.Hunt->Salvage, *Diff));
						return;
					}
					if (!AssertStatsMatch(Profile, TEXT("Post-relogin"))) return;
					UE_LOG(LogCalyx, Display, TEXT("HUNTSAVECHECK MILESTONE phase=1 live_relogin_verified back=%u weapon=Bow"),
						Profile.Worn().Back);
					EnterStage(EStage::P1_FinalCleanSignOut, Now);
				}
				return;

			case EStage::P1_FinalCleanSignOut:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerSignOut();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Choose)
				{
					Finish(true, FString::Printf(
						TEXT("salvage=%d xp=%d bowXp=%d rev=%d jawBroken=%d hits=%d"),
						FinalSalvage, FinalXP, FinalBowXP, FinalRevision,
						bJawBrokeDuringFight ? 1 : 0, HoundHitsLanded));
				}
				return;

			default:
				break;
			}
		}

		// =====================================================================
		// Phase 2: Fresh Server Restart -> Ordinary Move -> Close While Playing
		// =====================================================================

		void TickPhase2(
			ACalyxController& PC,
			UWorld* World,
			ACalyxCharacter& Self,
			ACalyxPlayerState& PS,
			UCalyxProfileComponent& Profile,
			double Now)
		{
			switch (Stage)
			{
			case EStage::P2_OpenPersistedSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(1);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Create)
				{
					Finish(false, TEXT("Slot 1 opened in Create instead of Ready after server restart (persistence lost)"));
					return;
				}
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					if (!VerifyPersistedReady(Profile, TEXT("Phase 2 restart")))
					{
						return;
					}
					EnterStage(EStage::P2_EnterPersistedSlot1, Now);
				}
				return;

			case EStage::P2_EnterPersistedSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == HeroName)
				{
					if (!VerifyPersistedPlaying(Self, Profile, TEXT("Phase 2 restart")))
					{
						return;
					}
					PlayingEnteredAt = Now;
					EnterStage(EStage::P2_WaitArrivalSettled, Now);
				}
				return;

			case EStage::P2_WaitArrivalSettled:
				// Wait briefly after Playing begins so the initial server teleport ReplicatedMovement settles before sampling arrival.
				if (Now - StageEntered < ArrivalSettleSec || !IsGroundedAndSettled(Self))
				{
					return;
				}
				P2ArrivalPos = Self.GetActorLocation();
				P2QuitTargetPos = ChooseFreeNearbyTarget(*World, Self, P2ArrivalPos);
				if (IsRenderClient() && !ShotsDir.IsEmpty())
				{
					EnterStage(EStage::P2_CaptureShotIfRendered, Now);
				}
				else
				{
					EnterStage(EStage::P2_MoveBeforeClose, Now);
				}
				return;

			case EStage::P2_CaptureShotIfRendered:
				if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
				{
					return;
				}
				if (!bShotRequested)
				{
					if (ShotReadyAt <= 0.0)
					{
						ShotReadyAt = Now + 0.6;
						return;
					}
					if (Now < ShotReadyAt) return;
					FScreenshotRequest::RequestScreenshot(ShotsDir / TEXT("hunt_save_mantle.png"), true, false);
					bShotRequested = true;
					return;
				}
				if (!FScreenshotRequest::IsScreenshotRequested())
				{
					EnterStage(EStage::P2_MoveBeforeClose, Now);
				}
				return;

			case EStage::P2_MoveBeforeClose:
				// Walk to a distinct unobstructed nearby spot (~165 cm) via ordinary movement before closing while playing.
				if (MoveToward(PC, Self, P2QuitTargetPos, 20.f, true))
				{
					EnterStage(EStage::P2_SettleAndCloseWhilePlaying, Now);
				}
				return;

			case EStage::P2_SettleAndCloseWhilePlaying:
			{
				if (Profile.Busy() || !Profile.Playing())
				{
					return;
				}
				if (!IsGroundedAndSettled(Self))
				{
					SettleStartedAt = 0.0;
					return;
				}
				if (SettleStartedAt <= 0.0)
				{
					SettleStartedAt = Now;
					return;
				}
				if (Now - SettleStartedAt < QuitPoseSettleSec)
				{
					return;
				}

				const FVector FinalLoc = Self.GetActorLocation();
				const float Moved2D = FVector::Dist2D(FinalLoc, P2ArrivalPos);
				const double PlayingElapsed = Now - PlayingEnteredAt;
				if (Moved2D < MinQuitMoveDistanceCm)
				{
					Finish(false, FString::Printf(
						TEXT("Phase 2 ordinary movement before close did not reach minimum displacement (moved2d=%.1f < %.1f, from=%s to=%s)"),
						Moved2D, MinQuitMoveDistanceCm, *P2ArrivalPos.ToCompactString(), *FinalLoc.ToCompactString()));
					return;
				}
				if (PlayingElapsed >= MaxPlayingTimeBeforeQuitSec)
				{
					Finish(false, FString::Printf(
						TEXT("Phase 2 close-while-playing exceeded pre-periodic-save budget (elapsed=%.2fs >= %.1fs; periodic timer is 30s)"),
						PlayingElapsed, MaxPlayingTimeBeforeQuitSec));
					return;
				}

				// Closing the last game window without signing out must flush this new checkpoint during orderly shutdown.
				UE_LOG(LogCalyx, Display,
					TEXT("HUNTSAVECHECK MILESTONE phase=2 closing_while_playing elapsed=%.2f from=[%.2f,%.2f,%.2f] to=[%.2f,%.2f,%.2f] moved2d=%.1f"),
					PlayingElapsed,
					P2ArrivalPos.X, P2ArrivalPos.Y, P2ArrivalPos.Z,
					FinalLoc.X, FinalLoc.Y, FinalLoc.Z,
					Moved2D);
				Finish(true, FString::Printf(
					TEXT("salvage=%d xp=%d bowXp=%d rev=%d"),
					FinalSalvage, FinalXP, FinalBowXP, FinalRevision));
				return;
			}

			default:
				break;
			}
		}

		// =====================================================================
		// Phase 3: Fresh Process/World Read After Shutdown (No Redundant Fight)
		// =====================================================================

		void TickPhase3(
			ACalyxController& PC,
			UWorld* World,
			ACalyxCharacter& Self,
			ACalyxPlayerState& PS,
			UCalyxProfileComponent& Profile,
			double Now)
		{
			(void)PC;
			(void)World;

			switch (Stage)
			{
			case EStage::P3_OpenPersistedSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(1);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Create)
				{
					Finish(false, TEXT("Slot 1 opened in Create instead of Ready on Phase 3 fresh read after quit-while-playing"));
					return;
				}
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					if (!VerifyPersistedReady(Profile, TEXT("Phase 3 fresh read")))
					{
						return;
					}
					EnterStage(EStage::P3_EnterPersistedSlot1, Now);
				}
				return;

			case EStage::P3_EnterPersistedSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == HeroName)
				{
					if (!VerifyPersistedPlaying(Self, Profile, TEXT("Phase 3 fresh read")))
					{
						return;
					}
					EnterStage(EStage::P3_WaitRestoredPoseSettled, Now);
				}
				return;

			case EStage::P3_WaitRestoredPoseSettled:
			{
				if (Now - StageEntered < ArrivalSettleSec || !IsGroundedAndSettled(Self))
				{
					return;
				}
				const FVector RestoredLoc = Self.GetActorLocation();
				UE_LOG(LogCalyx, Display,
					TEXT("HUNTSAVECHECK MILESTONE phase=3 restored_after_quit pos=[%.2f,%.2f,%.2f] back=%u weapon=%d"),
					RestoredLoc.X, RestoredLoc.Y, RestoredLoc.Z,
					Profile.Worn().Back, static_cast<int32>(Self.Weapon));
				EnterStage(EStage::P3_CleanSignOut, Now);
				return;
			}

			case EStage::P3_CleanSignOut:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerSignOut();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Choose)
				{
					Finish(true, FString::Printf(
						TEXT("salvage=%d xp=%d bowXp=%d rev=%d"),
						FinalSalvage, FinalXP, FinalBowXP, FinalRevision));
				}
				return;

			default:
				break;
			}
		}
	};

	FRunner& Runner()
	{
		static FRunner State;
		return State;
	}
}

bool IsClientEnabled()
{
	return ParsePhase() > 0;
}

void TickClient(ACalyxController& PC, float Dt)
{
	(void)Dt;
	if (!IsClientEnabled())
	{
		return;
	}
	Runner().Tick(PC);
}

} // namespace CalyxHuntSaveCheck

#endif // WITH_EDITOR
