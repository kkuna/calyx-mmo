#include "CalyxProfileCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxExperience.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxSocial.h"
#include "CalyxTrainingDummy.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"
#include "HuntPlayerComponent.h"
#include "SeekerAppearanceComponent.h"
#include "AssetCompilingManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

namespace CalyxProfileCheck
{
namespace
{
	constexpr double StartupTimeoutSec = 55.0;
	constexpr double StageTimeoutSec = 25.0;
	constexpr double ExtendedWaitStageTimeoutSec = 38.0;
	constexpr double Phase1ClientTimeoutSec = 110.0;
	constexpr double Phase2ClientTimeoutSec = 105.0;
	constexpr double ServerTimeoutSec = 145.0;
	constexpr double ChatPaceWindowSec = 4.25;
	constexpr int32 ChatPaceMaxInWindow = 4;

	// Deterministic Bow Fire Arrow combat proof pacing against ACalyxTrainingDummy (outside 370 cm pulse radius).
	constexpr float DummyBowStandoffCm = 445.f;
	constexpr float DummyPulseSafeMinCm = 400.f;
	constexpr double AimSettleSec = 0.40;
	constexpr double FireQuietAfterShotSec = 0.75;
	constexpr double FireCooldownSafetySec = 6.25;

	constexpr const TCHAR* Player1Name = TEXT("Vespera Vale");
	constexpr const TCHAR* Player1DupCaseVariant = TEXT("vEsPeRa VaLe");
	constexpr const TCHAR* Player2Name = TEXT("Tarek Stone");
	constexpr const TCHAR* Player3Name = TEXT("Lyra Reed");

	// Distinct grounded safe Reach spots (clear of default spawn and >1100 cm from Scrap-Hound).
	const FVector SafeCheckpoint1(-820.f, 130.f, 0.f);
	const FVector SafeCheckpoint2(-790.f, -240.f, 0.f);

	// Distinct valid appearances across all FCalLook fields.
	FCalLook MakeLook1()
	{
		FCalLook L;
		L.Build = 0;
		L.Face = 0;
		L.Tone = 0;
		L.Style = 0;
		L.Hair = 0;
		L.Iris = 0;
		L.Freckles = 0;
		L.Mark = 0;
		L.Pigment = 0;
		L.Dye = 1;
		L.bHideHelmet = false;
		return L;
	}

	FCalLook MakeLook2()
	{
		FCalLook L;
		L.Build = 2;
		L.Face = 4;
		L.Tone = 6;
		L.Style = 3;
		L.Hair = 7;
		L.Iris = 5;
		L.Freckles = 2;
		L.Mark = 4;
		L.Pigment = 3;
		L.Dye = 6;
		L.bHideHelmet = true;
		return L;
	}

	FCalLook MakeLook3()
	{
		FCalLook L;
		L.Build = 1;
		L.Face = 2;
		L.Tone = 4;
		L.Style = 1;
		L.Hair = 5;
		L.Iris = 3;
		L.Freckles = 1;
		L.Mark = 2;
		L.Pigment = 2;
		L.Dye = 4;
		L.bHideHelmet = false;
		return L;
	}

	int32 ParseServerPhase()
	{
		int32 Phase = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileCheck="), Phase) && (Phase == 1 || Phase == 2))
		{
			return Phase;
		}
		return 0;
	}

	int32 ParseClientRole()
	{
		int32 Role = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileCheckRole="), Role) && Role >= 1 && Role <= 3)
		{
			return Role;
		}
		return 0;
	}

	bool IsGroupedClientMode()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("CalyxProfileGroup"))
			&& FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))
			&& !IsRunningDedicatedServer();
	}

	int32 ParseClientPhase()
	{
		int32 Phase = 1;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxProfilePhase="), Phase);
		return (Phase == 2) ? 2 : 1;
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
		FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileShots="), Dir);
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

	FString DescribeOutfit(const FCalOutfit& O)
	{
		return FString::Printf(
			TEXT("active=%d build=%u face=%u tone=%u style=%u hair=%u dye=%u hideHelm=%d gear=[H:%u C:%u G:%u L:%u B:%u]"),
			O.bActive ? 1 : 0, O.Look.Build, O.Look.Face, O.Look.Tone, O.Look.Style, O.Look.Hair,
			O.Look.Dye, O.Look.bHideHelmet ? 1 : 0, O.Head, O.Chest, O.Gloves, O.Legs, O.Back);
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

	/** Order-independent item comparison so SQLite SELECT ordering never causes a false mismatch. */
	bool ProgressEquivalent(const FCalProgress& A, const FCalProgress& B, FString& OutDiff)
	{
		if (A.Name != B.Name || !(A.Look == B.Look)
			|| A.XP != B.XP || A.SpearXP != B.SpearXP || A.BowXP != B.BowXP
			|| A.Shards != B.Shards || A.Salvage != B.Salvage || A.Revision != B.Revision)
		{
			OutDiff = FString::Printf(
				TEXT("scalar mismatch (Name '%s' vs '%s', XP %d vs %d, SpearXP %d vs %d, BowXP %d vs %d, Shards %d vs %d, Salvage %d vs %d, Rev %d vs %d)"),
				*A.Name, *B.Name, A.XP, B.XP, A.SpearXP, B.SpearXP, A.BowXP, B.BowXP,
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
				OutDiff = FString::Printf(TEXT("item mismatch for Guid=%s Kind=%u"),
					*Row.Id.ToString(EGuidFormats::DigitsWithHyphensLower), static_cast<uint32>(Row.Kind));
				return false;
			}
		}
		return true;
	}

	FString SerializeSnapshotJson(const ACalyxCharacter& Char)
	{
		const FCalProgress& P = Char.Profile->Progress();
		const FVector Loc = Char.GetActorLocation();
		const int32 Hp = Char.Hunt ? Char.Hunt->Hp : UHuntPlayerComponent::MaxHp;
		const float Stamina = Char.Combat
			? FMath::Clamp(Char.Combat->Stamina01() * CalyxCombatConstants::MaxStamina, 0.f, CalyxCombatConstants::MaxStamina)
			: CalyxCombatConstants::MaxStamina;
		const int32 Weapon = (Char.Weapon == ECalyxWeapon::Bow) ? 1 : 0;

		FString ItemsJson = TEXT("[");
		for (int32 i = 0; i < P.Items.Num(); ++i)
		{
			const FCalItemRow& Row = P.Items[i];
			if (i > 0)
			{
				ItemsJson += TEXT(",");
			}
			FString CoilsJson = TEXT("[");
			for (int32 c = 0; c < Row.Coils.Num(); ++c)
			{
				if (c > 0)
				{
					CoilsJson += TEXT(",");
				}
				CoilsJson.AppendInt(static_cast<int32>(Row.Coils[c]));
			}
			CoilsJson += TEXT("]");
			// Written the way the store keeps it, so the script can compare the two as they are.
			FString Roll;
			for (const FCalAffix& Affix : Row.Affixes)
			{
				Roll += FString::Printf(TEXT("%s%d:%d"), Roll.IsEmpty() ? TEXT("") : TEXT(","), static_cast<int32>(Affix.Stat), Affix.Value);
			}
			if (Row.ItemLevel > 0) Roll = FString::Printf(TEXT("%d;"), static_cast<int32>(Row.ItemLevel)) + Roll;
			ItemsJson += FString::Printf(
				TEXT("{\"uid\":\"%s\",\"kind\":%d,\"slot\":%d,\"qty\":%d,\"coils\":%s,\"quality\":%d,\"roll\":\"%s\"}"),
				*Row.Id.ToString(EGuidFormats::DigitsWithHyphensLower),
				static_cast<int32>(Row.Kind),
				static_cast<int32>(Row.Equipped),
				Row.Quantity,
				*CoilsJson,
				static_cast<int32>(CalyxGear::Quality(Row)),
				*Roll);
		}
		ItemsJson += TEXT("]");

		return FString::Printf(
			TEXT("{\"name\":\"%s\",\"xp\":%d,\"spearXp\":%d,\"bowXp\":%d,\"shards\":%d,\"salvage\":%d,\"rev\":%d,\"hp\":%d,\"stamina\":%.2f,\"weapon\":%d,\"pos\":[%.2f,%.2f,%.2f],\"items\":%s}"),
			*P.Name, P.XP, P.SpearXP, P.BowXP, P.Shards, P.Salvage, P.Revision,
			Hp, Stamina, Weapon, Loc.X, Loc.Y, Loc.Z, *ItemsJson);
	}

	const FCalItemRow* FindFirstItemOfKind(const FCalProgress& State, ECalItem Kind)
	{
		return State.Items.FindByPredicate([Kind](const FCalItemRow& Row)
		{
			return Row.Kind == Kind && Row.Quantity > 0;
		});
	}

	bool HasAnySocketedCoil(const FCalProgress& State)
	{
		return State.Items.ContainsByPredicate([](const FCalItemRow& Row)
		{
			return Row.Equipped != ECalSlot::None && Row.Coils.Num() > 0;
		});
	}

	/** Uses pure CalyxGear::Socket value rules on a scratch copy to pick a valid (Host, Coil) pair.
	 *  Prefers Bow first so the FocusCoil directly powers live authoritative Bow combat shots. */
	bool FindValidSocketPair(
		const FCalProgress& State,
		FGuid& OutHostId,
		FGuid& OutCoilId,
		ECalItem& OutCoilKind,
		FString& OutLastError)
	{
		OutHostId.Invalidate();
		OutCoilId.Invalidate();
		OutCoilKind = ECalItem::None;

		const ECalSlot PreferredSlots[] = { ECalSlot::Secondary, ECalSlot::Chest, ECalSlot::Primary };
		for (ECalSlot Slot : PreferredSlots)
		{
			const FCalItemRow* Host = CalyxGear::Worn(State, Slot);
			if (!Host || CalyxGear::Info(Host->Kind).Sockets <= Host->Coils.Num())
			{
				continue;
			}
			for (const FCalItemRow& Candidate : State.Items)
			{
				if (!CalyxGear::IsCoil(Candidate.Kind) || Candidate.Equipped != ECalSlot::None || Candidate.Quantity <= 0)
				{
					continue;
				}
				FCalProgress Scratch = State;
				FString Err;
				if (CalyxGear::Socket(Scratch, Host->Id, Candidate.Id, Err))
				{
					OutHostId = Host->Id;
					OutCoilId = Candidate.Id;
					OutCoilKind = Candidate.Kind;
					return true;
				}
				OutLastError = Err;
			}
		}
		return false;
	}

	bool VerifyRemotePrivateStateHidden(const UCalyxProfileComponent& Remote, FString& OutReason)
	{
		const FCalProgress& P = Remote.Progress();
		if (!P.Name.IsEmpty() || P.Items.Num() > 0 || P.XP != 0 || P.SpearXP != 0 || P.BowXP != 0
			|| P.Shards != 0 || P.Salvage != 0 || P.Revision != 0)
		{
			OutReason = FString::Printf(
				TEXT("owner-only private Progress leaked to remote client (Name='%s' Items=%d XP=%d SpearXP=%d BowXP=%d Shards=%d Salvage=%d Rev=%d)"),
				*P.Name, P.Items.Num(), P.XP, P.SpearXP, P.BowXP, P.Shards, P.Salvage, P.Revision);
			return false;
		}
		if (Remote.LocalSlot() != 0)
		{
			OutReason = FString::Printf(TEXT("owner-only LocalSlot=%d leaked to remote client"), Remote.LocalSlot());
			return false;
		}
		if (!Remote.Notice().IsEmpty())
		{
			OutReason = FString::Printf(TEXT("owner-only Notice='%s' leaked to remote client"), *Remote.Notice());
			return false;
		}
		return true;
	}

	bool VerifyStatsMatchGearRules(const UCalyxProfileComponent& Profile, FString& OutReason)
	{
		const FCalGearStats CompSpear = Profile.Stats(false);
		const FCalGearStats RuleSpear = CalyxGear::Stats(Profile.Progress(), false);
		if (!StatsNearlyEqual(CompSpear, RuleSpear))
		{
			OutReason = FString::Printf(
				TEXT("Spear Stats mismatch (Comp Armor=%d Power=%d vs Rules Armor=%d Power=%d)"),
				CompSpear.Armor, CompSpear.Power, RuleSpear.Armor, RuleSpear.Power);
			return false;
		}
		const FCalGearStats CompBow = Profile.Stats(true);
		const FCalGearStats RuleBow = CalyxGear::Stats(Profile.Progress(), true);
		if (!StatsNearlyEqual(CompBow, RuleBow))
		{
			OutReason = FString::Printf(
				TEXT("Bow Stats mismatch (Comp Armor=%d Power=%d vs Rules Armor=%d Power=%d)"),
				CompBow.Armor, CompBow.Power, RuleBow.Armor, RuleBow.Power);
			return false;
		}
		return true;
	}

	bool HasVisibleWardrobeMesh(const ACalyxCharacter& Char, const TCHAR* MeshAssetName)
	{
		TInlineComponentArray<USkeletalMeshComponent*> Comps(&Char);
		for (const USkeletalMeshComponent* Comp : Comps)
		{
			if (IsValid(Comp) && Comp->IsRegistered() && Comp->IsVisible())
			{
				if (const USkeletalMesh* Asset = Comp->GetSkeletalMeshAsset())
				{
					if (Asset->GetName().Equals(MeshAssetName, ESearchCase::CaseSensitive))
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	bool VerifyAppearanceComponent(
		const ACalyxCharacter& Char,
		const FCalOutfit& ExpectedOutfit,
		uint8 ExpectedShownHead,
		bool bExpectedWearsGuards,
		bool bExpectedMantle,
		FString& OutReason)
	{
		const USeekerAppearanceComponent* App = Char.Outfit.Get();
		if (!IsValid(App))
		{
			OutReason = TEXT("USeekerAppearanceComponent is null or invalid");
			return false;
		}
		if (!App->ShowsProfile())
		{
			OutReason = TEXT("USeekerAppearanceComponent::ShowsProfile() is false for active profile");
			return false;
		}
		if (App->ShownHead() != ExpectedShownHead)
		{
			OutReason = FString::Printf(TEXT("USeekerAppearanceComponent::ShownHead()=%u expected=%u"),
				App->ShownHead(), ExpectedShownHead);
			return false;
		}
		if (App->WearsGuards() != bExpectedWearsGuards)
		{
			OutReason = FString::Printf(TEXT("USeekerAppearanceComponent::WearsGuards()=%d expected=%d"),
				App->WearsGuards() ? 1 : 0, bExpectedWearsGuards ? 1 : 0);
			return false;
		}
		if (App->IsMantleEquipped() != bExpectedMantle)
		{
			OutReason = FString::Printf(TEXT("USeekerAppearanceComponent::IsMantleEquipped()=%d expected=%d"),
				App->IsMantleEquipped() ? 1 : 0, bExpectedMantle ? 1 : 0);
			return false;
		}
		if (App->Build() != ExpectedOutfit.Look.Build)
		{
			OutReason = FString::Printf(TEXT("USeekerAppearanceComponent::Build()=%u expected=%u"),
				App->Build(), ExpectedOutfit.Look.Build);
			return false;
		}
		if (!(App->AppliedProfile() == ExpectedOutfit))
		{
			OutReason = FString::Printf(TEXT("USeekerAppearanceComponent::AppliedProfile()=[%s] != expected=[%s]"),
				*DescribeOutfit(App->AppliedProfile()), *DescribeOutfit(ExpectedOutfit));
			return false;
		}
		return true;
	}

	/** Matches CalyxStrikes.cpp: Sight = Origin + (0,0,55) + Right*48 + Up*22. */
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

	void AimAtCrown(ACalyxController& PC, const ACalyxCharacter& Self, const ACalyxTrainingDummy& Dummy)
	{
		PC.SetControlRotation(SolveOverShoulderAim(Self.GetActorLocation(), Dummy.GetCrownWorldLocation()));
	}

	ACalyxTrainingDummy* FindTrainingDummy(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				return *It;
			}
		}
		return nullptr;
	}

	bool MoveToward(ACalyxController& PC, ACalyxCharacter& Self, const FVector& Target, float ToleranceCm)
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
		Self.AddMovementInput(Dir, Dist <= 60.f ? (185.f / 550.f) : 1.f);
		return false;
	}

	bool IsGroundedAndSettled(const ACalyxCharacter& Char)
	{
		const UCharacterMovementComponent* Move = Char.GetCharacterMovement();
		return Move != nullptr
			&& Move->IsMovingOnGround()
			&& Char.GetVelocity().SizeSquared2D() < 4.f
			&& (!Char.Combat || !Char.Combat->IsSwapping());
	}

	ACalyxCharacter* FindRemotePawnByLook(UWorld* World, const ACalyxCharacter* Self, const FCalLook& TargetLook)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			ACalyxCharacter* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == Self || !IsValid(Candidate->Profile))
			{
				continue;
			}
			const FCalOutfit& O = Candidate->Profile->Worn();
			if (O.bActive && O.Look == TargetLook)
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	ACalyxCharacter* FindRemotePawnByDisplayName(UWorld* World, const ACalyxCharacter* Self, const TCHAR* Name)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			ACalyxCharacter* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == Self || !IsValid(Candidate->Profile))
			{
				continue;
			}
			const ACalyxPlayerState* PS = Candidate->GetPlayerState<ACalyxPlayerState>();
			if (PS && PS->GetGuestDisplayName().Equals(Name, ESearchCase::CaseSensitive))
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	ACalyxCharacter* FindServerPawnBySlot(UWorld* World, int32 SlotNum)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			ACalyxCharacter* Candidate = *It;
			if (IsValid(Candidate) && IsValid(Candidate->Profile) && Candidate->Profile->LocalSlot() == SlotNum)
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	// =========================================================================
	// Authoritative Server Monitor & Explicit Non-Combat Award Fixture
	// =========================================================================

	struct FServerProgressSnapshot
	{
		int32 XP = 0;
		int32 SpearXP = 0;
		int32 BowXP = 0;
		int32 Shards = 0;
		int32 Salvage = 0;
		int32 ItemCount = 0;

		static FServerProgressSnapshot Capture(const FCalProgress& P)
		{
			FServerProgressSnapshot S;
			S.XP = P.XP;
			S.SpearXP = P.SpearXP;
			S.BowXP = P.BowXP;
			S.Shards = P.Shards;
			S.Salvage = P.Salvage;
			S.ItemCount = P.Items.Num();
			return S;
		}

		bool operator==(const FServerProgressSnapshot&) const = default;
	};

	struct FServerRunner
	{
		TWeakObjectPtr<UWorld> World;
		int32 Phase = 0;
		FString TestId;
		bool bInitialized = false;
		bool bFinished = false;
		double StartTime = 0.0;
		double DisconnectReadyAt = 0.0;

		// Phase 1 explicit non-combat award fixture state
		TWeakObjectPtr<ACalyxCharacter> Slot1Pawn;
		bool bBullAwardSent = false;
		bool bBullAwardDone = false;
		bool bBullReplaySent = false;
		bool bBullReplayDone = false;
		bool bHoundAwardSent = false;
		bool bHoundAwardDone = false;
		bool bFanearAwardSent = false;
		bool bFanearAwardDone = false;
		FServerProgressSnapshot PreBullSnap;
		FServerProgressSnapshot PostBullSnap;
		FServerProgressSnapshot PreHoundSnap;
		FServerProgressSnapshot PreFanearSnap;
		int32 AwardRetryCount = 0;

		// Phase 1 authoritative combat damage scaling proof on ACalyxTrainingDummy
		uint32 LastDummyHitId = 0;
		int32 ServerBaselineFireDmg = 0;
		int32 ServerEquippedFireDmg = 0;
		int32 ServerCoiledFireDmg = 0;
		bool bPhase1SawCombatScaling = false;

		// Phase 1 server-observed progression, distinct gear & sign-out/re-entry milestones
		bool bPhase1SawBothPlaying = false;
		bool bPhase1SawEquip = false;
		bool bPhase1SawSlot2Equip = false;
		bool bPhase1SawSocket = false;
		bool bPhase1SawSignOut = false;
		bool bPhase1SawRelogin = false;
		bool bPhase1SnapshotsLogged = false;

		// Phase 2 server-observed persistence + late observer milestones
		bool bPhase2SawSlot1 = false;
		bool bPhase2SawSlot2 = false;
		bool bPhase2SawSlot3 = false;
		bool bPhase2SawUnequip = false;
		bool bPhase2SawWardrobeDone = false;

		void Reset(UWorld* InWorld, int32 InPhase)
		{
			*this = FServerRunner();
			World = InWorld;
			Phase = InPhase;
			TestId = ParseTestId();
			bInitialized = true;
			StartTime = FPlatformTime::Seconds();
			UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER START phase=%d testId=%s"), Phase, *TestId);
		}

		void Fail(const FString& Detail)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			UE_LOG(LogCalyx, Error, TEXT("PROFILECHECK SERVER FAIL phase=%d %s"), Phase, *Detail);
			FPlatformMisc::RequestExit(false);
		}

		void Pass(const FString& Detail)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER PASS phase=%d %s"), Phase, *Detail);
			FPlatformMisc::RequestExit(false);
		}

		void EmitSlotSnapshot(int32 InPhase, int32 SlotNum, const ACalyxCharacter* Char) const
		{
			if (!IsValid(Char) || !IsValid(Char->Profile))
			{
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SNAPSHOT phase=%d slot=%d %s"),
				InPhase, SlotNum, *SerializeSnapshotJson(*Char));
		}

		void RequestCleanShutdownWhenEmpty(UWorld* InWorld, double Now, const FString& Summary)
		{
			AGameModeBase* GM = InWorld ? InWorld->GetAuthGameMode() : nullptr;
			const int32 LivePlayers = GM ? GM->GetNumPlayers() : 0;
			if (LivePlayers > 0)
			{
				DisconnectReadyAt = 0.0;
				return;
			}
			if (DisconnectReadyAt <= 0.0)
			{
				if (Phase == 1 && !bPhase1SnapshotsLogged)
				{
					bPhase1SnapshotsLogged = true;
					EmitSlotSnapshot(1, 1, FindServerPawnBySlot(InWorld, 1));
					EmitSlotSnapshot(1, 2, FindServerPawnBySlot(InWorld, 2));
				}
				// Checkpoint any active pawns before soft shutdown so SQLite flushes cleanly.
				for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
				{
					if (IsValid(*It) && IsValid(It->Profile) && It->Profile->Playing() && !It->Profile->Busy())
					{
						It->Profile->ServerCheckpoint();
					}
				}
				DisconnectReadyAt = Now + 0.35;
				return;
			}
			if (Now >= DisconnectReadyAt)
			{
				Pass(Summary);
			}
		}

		void ObserveDummyCombatHits(UWorld* InWorld)
		{
			ACalyxTrainingDummy* Dummy = FindTrainingDummy(InWorld);
			if (!Dummy)
			{
				return;
			}
			const FTrainingHitFeedback& Hit = Dummy->GetLastHit();
			if (Hit.HitId == 0 || Hit.HitId == LastDummyHitId)
			{
				return;
			}
			LastDummyHitId = Hit.HitId;

			// Burn ticks arrive with Action == ECalAction::None; only primary Fire Arrow hits carry ECalAction::Fire.
			if (Hit.Action != ECalAction::Fire || Hit.Damage <= 0)
			{
				return;
			}
			if (!Hit.IsWeak() || Hit.IsExposed())
			{
				Fail(FString::Printf(
					TEXT("Server TrainingDummy Fire Arrow hit had unexpected flags (dmg=%d weak=%d exposed=%d)"),
					Hit.Damage, Hit.IsWeak() ? 1 : 0, Hit.IsExposed() ? 1 : 0));
				return;
			}

			if (!bPhase1SawEquip && ServerBaselineFireDmg == 0)
			{
				ServerBaselineFireDmg = Hit.Damage;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 combat_baseline_hit dmg=%d dummyHp=%d"),
					ServerBaselineFireDmg, Dummy->GetHp());
			}
			else if (bPhase1SawEquip && !bPhase1SawSocket && ServerEquippedFireDmg == 0)
			{
				ServerEquippedFireDmg = Hit.Damage;
				if (ServerBaselineFireDmg <= 0 || ServerEquippedFireDmg <= ServerBaselineFireDmg)
				{
					Fail(FString::Printf(
						TEXT("Server combat damage did not increase after equipping gear (baseline=%d equipped=%d)"),
						ServerBaselineFireDmg, ServerEquippedFireDmg));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 combat_equipped_hit dmg=%d baseline=%d dummyHp=%d"),
					ServerEquippedFireDmg, ServerBaselineFireDmg, Dummy->GetHp());
			}
			else if (bPhase1SawSocket && ServerCoiledFireDmg == 0)
			{
				ServerCoiledFireDmg = Hit.Damage;
				if (ServerEquippedFireDmg <= 0 || ServerCoiledFireDmg <= ServerEquippedFireDmg)
				{
					Fail(FString::Printf(
						TEXT("Server combat damage did not increase after socketing FocusCoil (equipped=%d coiled=%d)"),
						ServerEquippedFireDmg, ServerCoiledFireDmg));
					return;
				}
				bPhase1SawCombatScaling = true;
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK SERVER MILESTONE phase=1 combat_damage_scaling_verified baseline=%d equipped=%d coiled=%d"),
					ServerBaselineFireDmg, ServerEquippedFireDmg, ServerCoiledFireDmg);
			}
		}

		void TickPhase1(UWorld* InWorld, double Now)
		{
			ACalyxCharacter* P1 = FindServerPawnBySlot(InWorld, 1);
			ACalyxCharacter* P2 = FindServerPawnBySlot(InWorld, 2);

			if (!bPhase1SawBothPlaying)
			{
				if (P1 && P2 && P1->Profile->Playing() && P2->Profile->Playing())
				{
					bPhase1SawBothPlaying = true;
					Slot1Pawn = P1;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 both_slots_playing slot1='%s' slot2='%s'"),
						*P1->Profile->Progress().Name, *P2->Profile->Progress().Name);
				}
				return;
			}

			// Step 1: Explicit server-only non-combat test fixture for bellow_bull (parts=3).
			if (!bBullAwardSent && P1 && P1->Profile->Playing() && !P1->Profile->Busy())
			{
				const FString BullKey = FString::Printf(TEXT("profilecheck:%s:slot1:bull"), *TestId);
				PreBullSnap = FServerProgressSnapshot::Capture(P1->Profile->Progress());
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK SERVER FIXTURE [NON-COMBAT TEST ONLY]: calling UCalyxProfileComponent::ServerAward(Key='%s', Kind='bellow_bull', Parts=3) on slot=1 to test progression, equip, coil socket, and persistence independently of combat"),
					*BullKey);

				TWeakObjectPtr<ACalyxCharacter> WeakP1(P1);
				// A wreck pays no experience, so the kill behind it is paid first. The award waits for that save.
				CalyxExperience::FKill Kill;
				Kill.Machine = TEXT("bellow_bull");
				Kill.Life = BullKey;
				Kill.Level = CalyxGear::Level(PreBullSnap.XP);
				Kill.BossKills = CalyxExperience::BullKills;
				CalyxExperience::FHunter Hunter;
				Hunter.Level = Kill.Level;
				Hunter.bStruck = true;
				P1->Profile->ServerGain(CalyxExperience::Share(Kill, { Hunter })[0]);
				if (P1->Profile->ServerAward(BullKey, TEXT("bellow_bull"), 3, [this, WeakP1, BullKey](bool bOk)
				{
					if (bFinished)
					{
						return;
					}
					ACalyxCharacter* Char = WeakP1.Get();
					if (!bOk || !IsValid(Char) || !IsValid(Char->Profile))
					{
						Fail(FString::Printf(TEXT("ServerAward fixture '%s' failed (bOk=%d)"), *BullKey, bOk ? 1 : 0));
						return;
					}
					const FCalProgress& Prog = Char->Profile->Progress();
					PostBullSnap = FServerProgressSnapshot::Capture(Prog);
					if (PostBullSnap.XP <= PreBullSnap.XP
						|| PostBullSnap.Shards <= PreBullSnap.Shards
						|| PostBullSnap.Salvage < PreBullSnap.Salvage + 3
						|| (PostBullSnap.SpearXP <= PreBullSnap.SpearXP && PostBullSnap.BowXP <= PreBullSnap.BowXP))
					{
						Fail(FString::Printf(
							TEXT("bellow_bull award did not advance XP/Mastery/Shards/Salvage (XP %d->%d Shards %d->%d Salvage %d->%d)"),
							PreBullSnap.XP, PostBullSnap.XP, PreBullSnap.Shards, PostBullSnap.Shards,
							PreBullSnap.Salvage, PostBullSnap.Salvage));
						return;
					}
					if (!FindFirstItemOfKind(Prog, ECalItem::BullGauntlets))
					{
						Fail(TEXT("bellow_bull award did not grant ECalItem::BullGauntlets"));
						return;
					}
					FGuid HostId, CoilId;
					ECalItem CoilKind = ECalItem::None;
					FString Err;
					if (!FindValidSocketPair(Prog, HostId, CoilId, CoilKind, Err))
					{
						Fail(FString::Printf(TEXT("bellow_bull award did not grant a socketable coil (lastErr='%s')"), *Err));
						return;
					}
					bBullAwardDone = true;
					UE_LOG(LogCalyx, Display,
						TEXT("PROFILECHECK SERVER MILESTONE phase=1 bull_award_committed xp=%d spearXp=%d bowXp=%d shards=%d salvage=%d items=%d rev=%d"),
						Prog.XP, Prog.SpearXP, Prog.BowXP, Prog.Shards, Prog.Salvage, Prog.Items.Num(), Prog.Revision);
				}))
				{
					bBullAwardSent = true;
					AwardRetryCount = 0;
				}
				else if (++AwardRetryCount > 60)
				{
					Fail(TEXT("ServerAward returned false repeatedly for bellow_bull fixture"));
				}
				return;
			}

			// Step 2: Replay identical GrantKey to verify idempotent duplicate-award protection.
			if (bBullAwardDone && !bBullReplaySent && P1 && P1->Profile->Playing() && !P1->Profile->Busy())
			{
				const FString BullKey = FString::Printf(TEXT("profilecheck:%s:slot1:bull"), *TestId);
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK SERVER FIXTURE [NON-COMBAT TEST ONLY]: replaying identical grant key '%s' via ServerAward to verify idempotent duplicate protection"),
					*BullKey);

				TWeakObjectPtr<ACalyxCharacter> WeakP1(P1);
				if (P1->Profile->ServerAward(BullKey, TEXT("bellow_bull"), 3, [this, WeakP1, BullKey](bool bOk)
				{
					if (bFinished)
					{
						return;
					}
					ACalyxCharacter* Char = WeakP1.Get();
					if (!IsValid(Char) || !IsValid(Char->Profile))
					{
						Fail(TEXT("Slot 1 pawn disappeared during idempotent replay check"));
						return;
					}
					const FServerProgressSnapshot AfterReplay = FServerProgressSnapshot::Capture(Char->Profile->Progress());
					if (!(AfterReplay == PostBullSnap))
					{
						Fail(FString::Printf(
							TEXT("Duplicate ServerAward key '%s' mutated progress (XP %d->%d Shards %d->%d Salvage %d->%d Items %d->%d)"),
							*BullKey, PostBullSnap.XP, AfterReplay.XP, PostBullSnap.Shards, AfterReplay.Shards,
							PostBullSnap.Salvage, AfterReplay.Salvage, PostBullSnap.ItemCount, AfterReplay.ItemCount));
						return;
					}
					bBullReplayDone = true;
					UE_LOG(LogCalyx, Display,
						TEXT("PROFILECHECK SERVER MILESTONE phase=1 idempotent_replay_verified callbackOk=%d xp=%d shards=%d salvage=%d items=%d"),
						bOk ? 1 : 0, AfterReplay.XP, AfterReplay.Shards, AfterReplay.Salvage, AfterReplay.ItemCount);
				}))
				{
					bBullReplaySent = true;
					AwardRetryCount = 0;
				}
				else if (++AwardRetryCount > 60)
				{
					Fail(TEXT("ServerAward returned false repeatedly during idempotent replay check"));
				}
				return;
			}

			// Step 3: Explicit server-only non-combat fixture for hound (parts=1) so Slot 1 receives HoundMantle (Back=2).
			if (bBullReplayDone && !bHoundAwardSent && P1 && P1->Profile->Playing() && !P1->Profile->Busy())
			{
				const FString HoundKey = FString::Printf(TEXT("profilecheck:%s:slot1:hound"), *TestId);
				PreHoundSnap = FServerProgressSnapshot::Capture(P1->Profile->Progress());
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK SERVER FIXTURE [NON-COMBAT TEST ONLY]: calling UCalyxProfileComponent::ServerAward(Key='%s', Kind='hound', Parts=1) on slot=1 to grant HoundMantle for Back=2 wardrobe coverage"),
					*HoundKey);

				TWeakObjectPtr<ACalyxCharacter> WeakP1(P1);
				if (P1->Profile->ServerAward(HoundKey, TEXT("hound"), 1, [this, WeakP1, HoundKey](bool bOk)
				{
					if (bFinished)
					{
						return;
					}
					ACalyxCharacter* Char = WeakP1.Get();
					if (!bOk || !IsValid(Char) || !IsValid(Char->Profile))
					{
						Fail(FString::Printf(TEXT("ServerAward fixture '%s' failed (bOk=%d)"), *HoundKey, bOk ? 1 : 0));
						return;
					}
					const FCalProgress& Prog = Char->Profile->Progress();
					if (Prog.Salvage < PreHoundSnap.Salvage + 2 || !FindFirstItemOfKind(Prog, ECalItem::HoundMantle))
					{
						Fail(FString::Printf(TEXT("hound award did not grant HoundMantle + >=2 salvage (salvage %d->%d)"),
							PreHoundSnap.Salvage, Prog.Salvage));
						return;
					}
					bHoundAwardDone = true;
					UE_LOG(LogCalyx, Display,
						TEXT("PROFILECHECK SERVER MILESTONE phase=1 hound_award_committed shards=%d salvage=%d items=%d rev=%d"),
						Prog.Shards, Prog.Salvage, Prog.Items.Num(), Prog.Revision);
				}))
				{
					bHoundAwardSent = true;
					AwardRetryCount = 0;
				}
				else if (++AwardRetryCount > 60)
				{
					Fail(TEXT("ServerAward returned false repeatedly for hound fixture"));
				}
				return;
			}

			// Step 4: Explicit server-only non-combat fixture for fanear (parts=1) so Slot 1 earns real ForgeVisor (Head=2).
			if (bHoundAwardDone && !bFanearAwardSent && P1 && P1->Profile->Playing() && !P1->Profile->Busy())
			{
				const FString FanearKey = FString::Printf(TEXT("profilecheck:%s:slot1:fanear"), *TestId);
				PreFanearSnap = FServerProgressSnapshot::Capture(P1->Profile->Progress());
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK SERVER FIXTURE [NON-COMBAT TEST ONLY]: calling UCalyxProfileComponent::ServerAward(Key='%s', Kind='fanear', Parts=1) on slot=1 to grant ForgeVisor for Head=2 worn-vs-hidden coverage"),
					*FanearKey);

				TWeakObjectPtr<ACalyxCharacter> WeakP1(P1);
				if (P1->Profile->ServerAward(FanearKey, TEXT("fanear"), 1, [this, WeakP1, FanearKey](bool bOk)
				{
					if (bFinished)
					{
						return;
					}
					ACalyxCharacter* Char = WeakP1.Get();
					if (!bOk || !IsValid(Char) || !IsValid(Char->Profile))
					{
						Fail(FString::Printf(TEXT("ServerAward fixture '%s' failed (bOk=%d)"), *FanearKey, bOk ? 1 : 0));
						return;
					}
					const FCalProgress& Prog = Char->Profile->Progress();
					if (Prog.Salvage < PreFanearSnap.Salvage + 2 || !FindFirstItemOfKind(Prog, ECalItem::ForgeVisor))
					{
						Fail(FString::Printf(TEXT("fanear award did not grant ForgeVisor + >=2 salvage (salvage %d->%d)"),
							PreFanearSnap.Salvage, Prog.Salvage));
						return;
					}
					bFanearAwardDone = true;
					UE_LOG(LogCalyx, Display,
						TEXT("PROFILECHECK SERVER MILESTONE phase=1 fanear_award_committed shards=%d salvage=%d items=%d rev=%d"),
						Prog.Shards, Prog.Salvage, Prog.Items.Num(), Prog.Revision);
				}))
				{
					bFanearAwardSent = true;
					AwardRetryCount = 0;
				}
				else if (++AwardRetryCount > 60)
				{
					Fail(TEXT("ServerAward returned false repeatedly for fanear fixture"));
				}
				return;
			}

			if (!bFanearAwardDone)
			{
				return;
			}

			ObserveDummyCombatHits(InWorld);
			if (bFinished)
			{
				return;
			}

			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;
			const uint8 CopperDesign = CalyxGear::Info(ECalItem::CopperGuards).Design;
			const uint8 CharmDesign = CalyxGear::Info(ECalItem::ReedCharm).Design;

			if (!bPhase1SawEquip && P1 && P1->Profile->Playing()
				&& P1->Profile->Worn().Head == VisorDesign
				&& !P1->Profile->Worn().Look.bHideHelmet
				&& P1->Profile->Worn().Gloves == BullDesign
				&& P1->Profile->Worn().Back == MantleDesign)
			{
				bPhase1SawEquip = true;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 slot1_equipped head=%u gloves=%u back=%u"),
					VisorDesign, BullDesign, MantleDesign);
			}

			if (!bPhase1SawSlot2Equip && P2 && P2->Profile->Playing())
			{
				const FCalItemRow* P2Head = CalyxGear::Worn(P2->Profile->Progress(), ECalSlot::Head);
				if (P2Head && P2Head->Kind == ECalItem::ReedCrown
					&& P2->Profile->Worn().Look.bHideHelmet
					&& P2->Profile->Worn().Head == 0
					&& P2->Profile->Worn().Gloves == CopperDesign
					&& P2->Profile->Worn().Back == CharmDesign)
				{
					bPhase1SawSlot2Equip = true;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 slot2_equipped_distinct headHidden=1 gloves=%u back=%u"),
						CopperDesign, CharmDesign);
				}
			}

			if (bPhase1SawEquip && !bPhase1SawSocket && P1 && P1->Profile->Playing()
				&& HasAnySocketedCoil(P1->Profile->Progress()))
			{
				bPhase1SawSocket = true;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 slot1_socketed rev=%d"),
					P1->Profile->Progress().Revision);
			}

			// Authoritative sign-out proof: Slot 1 pawn must hold Slot=0, !Playing(), Step=Choose, !Worn().bActive,
			// and no pawn in the world may hold Slot 1. (Remote peers lose net relevance per ACalyxCharacter::IsNetRelevantFor.)
			if (bPhase1SawSocket && bPhase1SawCombatScaling && bPhase1SawSlot2Equip && !bPhase1SawSignOut)
			{
				const ACalyxCharacter* OrigP1 = Slot1Pawn.Get();
				if (IsValid(OrigP1) && IsValid(OrigP1->Profile)
					&& OrigP1->Profile->LocalSlot() == 0
					&& !OrigP1->Profile->Playing()
					&& OrigP1->Profile->Step() == ECalProfileStep::Choose
					&& !OrigP1->Profile->Worn().bActive
					&& FindServerPawnBySlot(InWorld, 1) == nullptr)
				{
					bPhase1SawSignOut = true;
					UE_LOG(LogCalyx, Display,
						TEXT("PROFILECHECK SERVER MILESTONE phase=1 slot1_signed_out slot=0 playing=0 step=Choose"));
				}
			}

			if (bPhase1SawSignOut && !bPhase1SawRelogin && P1 && P1->Profile->Playing()
				&& P1->Profile->LocalSlot() == 1
				&& P1->Profile->Worn().Head == VisorDesign
				&& !P1->Profile->Worn().Look.bHideHelmet
				&& P1->Profile->Worn().Gloves == BullDesign
				&& P1->Profile->Worn().Back == MantleDesign
				&& P1->Weapon == ECalyxWeapon::Bow
				&& HasAnySocketedCoil(P1->Profile->Progress()))
			{
				bPhase1SawRelogin = true;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=1 slot1_relogged rev=%d weapon=Bow"),
					P1->Profile->Progress().Revision);
			}

			if (bPhase1SawRelogin)
			{
				RequestCleanShutdownWhenEmpty(
					InWorld, Now,
					TEXT("create+collision+awards+idempotent+visor+distinct_gear+combat_damage_scaling+socket+logout+relogin+clean_exit"));
			}
		}

		void TickPhase2(UWorld* InWorld, double Now)
		{
			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;
			const uint8 CopperDesign = CalyxGear::Info(ECalItem::CopperGuards).Design;
			const uint8 CharmDesign = CalyxGear::Info(ECalItem::ReedCharm).Design;
			ACalyxCharacter* P1 = FindServerPawnBySlot(InWorld, 1);
			ACalyxCharacter* P2 = FindServerPawnBySlot(InWorld, 2);
			ACalyxCharacter* P3 = FindServerPawnBySlot(InWorld, 3);

			if (!bPhase2SawSlot1 && P1 && P1->Profile->Playing())
			{
				const FCalProgress& Prog = P1->Profile->Progress();
				const FCalItemRow* WornHead = CalyxGear::Worn(Prog, ECalSlot::Head);
				if (Prog.Name != Player1Name
					|| !(Prog.Look == MakeLook1())
					|| Prog.XP <= 0
					|| Prog.Shards <= 0
					|| Prog.Salvage < 7
					|| P1->Weapon != ECalyxWeapon::Bow
					|| !WornHead || WornHead->Kind != ECalItem::ForgeVisor
					|| P1->Profile->Worn().Head != VisorDesign
					|| P1->Profile->Worn().Look.bHideHelmet
					|| P1->Profile->Worn().Gloves != BullDesign
					|| P1->Profile->Worn().Back != MantleDesign
					|| !HasAnySocketedCoil(Prog))
				{
					Fail(FString::Printf(
						TEXT("Persisted Slot 1 state mismatch on server restart (Name='%s' XP=%d Shards=%d Salvage=%d Weapon=%d Head=%u HideHelm=%d Gloves=%u Back=%u Socketed=%d)"),
						*Prog.Name, Prog.XP, Prog.Shards, Prog.Salvage, static_cast<int32>(P1->Weapon),
						P1->Profile->Worn().Head, P1->Profile->Worn().Look.bHideHelmet ? 1 : 0,
						P1->Profile->Worn().Gloves, P1->Profile->Worn().Back, HasAnySocketedCoil(Prog) ? 1 : 0));
					return;
				}
				bPhase2SawSlot1 = true;
				EmitSlotSnapshot(2, 1, P1);
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=2 slot1_persisted_verified rev=%d head=%u"),
					Prog.Revision, P1->Profile->Worn().Head);
			}

			if (!bPhase2SawSlot2 && P2 && P2->Profile->Playing())
			{
				const FCalProgress& Prog = P2->Profile->Progress();
				const FCalItemRow* WornHead = CalyxGear::Worn(Prog, ECalSlot::Head);
				if (Prog.Name != Player2Name
					|| !(Prog.Look == MakeLook2())
					|| Prog.Shards != 0
					|| P2->Weapon != ECalyxWeapon::Spear
					|| !WornHead || WornHead->Kind != ECalItem::ReedCrown
					|| P2->Profile->Worn().Head != 0
					|| P2->Profile->Worn().Gloves != CopperDesign
					|| P2->Profile->Worn().Back != CharmDesign)
				{
					Fail(FString::Printf(
						TEXT("Persisted Slot 2 state mismatch on server restart (Name='%s' Shards=%d Weapon=%d Head=%u Gloves=%u Back=%u)"),
						*Prog.Name, Prog.Shards, static_cast<int32>(P2->Weapon),
						P2->Profile->Worn().Head, P2->Profile->Worn().Gloves, P2->Profile->Worn().Back));
					return;
				}
				bPhase2SawSlot2 = true;
				EmitSlotSnapshot(2, 2, P2);
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=2 slot2_persisted_verified rev=%d gloves=%u back=%u"),
					Prog.Revision, P2->Profile->Worn().Gloves, P2->Profile->Worn().Back);
			}

			if (bPhase2SawSlot1 && bPhase2SawSlot2 && !bPhase2SawSlot3 && P3 && P3->Profile->Playing())
			{
				if (P3->Profile->Progress().Name != Player3Name || !(P3->Profile->Progress().Look == MakeLook3()))
				{
					Fail(FString::Printf(TEXT("Late observer Slot 3 mismatch (Name='%s')"), *P3->Profile->Progress().Name));
					return;
				}
				bPhase2SawSlot3 = true;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=2 late_observer_joined"));
			}

			if (bPhase2SawSlot3 && !bPhase2SawUnequip && P1 && P1->Profile->Playing()
				&& P1->Profile->Worn().Gloves == 0
				&& P1->Profile->Worn().Head == VisorDesign)
			{
				bPhase2SawUnequip = true;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=2 slot1_wardrobe_unequip"));
			}

			if (bPhase2SawUnequip && !bPhase2SawWardrobeDone && P1 && P1->Profile->Playing())
			{
				const FCalItemRow* WornHead = CalyxGear::Worn(P1->Profile->Progress(), ECalSlot::Head);
				if (P1->Profile->Worn().Gloves == BullDesign
					&& P1->Profile->Worn().Look.bHideHelmet
					&& P1->Profile->Worn().Head == 0
					&& WornHead && WornHead->Kind == ECalItem::ForgeVisor
					&& P1->Weapon == ECalyxWeapon::Spear)
				{
					bPhase2SawWardrobeDone = true;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK SERVER MILESTONE phase=2 slot1_wardrobe_complete visorHiddenWhileEquipped=1"));
				}
			}

			if (bPhase2SawWardrobeDone)
			{
				RequestCleanShutdownWhenEmpty(
					InWorld, Now,
					TEXT("restart_persistence+late_observer+visor_worn_vs_hidden+wardrobe+clean_exit"));
			}
		}

		void Tick(UWorld* InWorld)
		{
			if (bFinished || !InWorld)
			{
				return;
			}
			const double Now = FPlatformTime::Seconds();
			if (Now - StartTime > ServerTimeoutSec)
			{
				Fail(FString::Printf(
					TEXT("timed out after %.1fs (p1: both=%d bull=%d replay=%d hound=%d fanear=%d equip=%d s2eq=%d sock=%d dmg=%d/%d/%d out=%d relog=%d | p2: s1=%d s2=%d s3=%d uneq=%d ward=%d)"),
					Now - StartTime,
					bPhase1SawBothPlaying ? 1 : 0, bBullAwardDone ? 1 : 0, bBullReplayDone ? 1 : 0,
					bHoundAwardDone ? 1 : 0, bFanearAwardDone ? 1 : 0, bPhase1SawEquip ? 1 : 0,
					bPhase1SawSlot2Equip ? 1 : 0, bPhase1SawSocket ? 1 : 0,
					ServerBaselineFireDmg, ServerEquippedFireDmg, ServerCoiledFireDmg,
					bPhase1SawSignOut ? 1 : 0, bPhase1SawRelogin ? 1 : 0,
					bPhase2SawSlot1 ? 1 : 0, bPhase2SawSlot2 ? 1 : 0, bPhase2SawSlot3 ? 1 : 0,
					bPhase2SawUnequip ? 1 : 0, bPhase2SawWardrobeDone ? 1 : 0));
				return;
			}
			if (Phase == 1)
			{
				TickPhase1(InWorld, Now);
			}
			else if (Phase == 2)
			{
				TickPhase2(InWorld, Now);
			}
		}
	};

	FServerRunner& ServerRunner()
	{
		static FServerRunner State;
		return State;
	}

	// =========================================================================
	// Client Integration Test State Machine (Isolated Per-World FClientRunner)
	// =========================================================================

	enum class EStage : uint8
	{
		WaitConnected = 0,

		// ---- Phase 1, Role 1 (Slot 1: Vespera Vale) ----
		P1R1_OpenSlot1,
		P1R1_CreateProfile,
		P1R1_EnterIfReady,
		P1R1_WaitPeer2Starter,
		P1R1_WaitServerAwards,
		P1R1_ApproachDummyAndSwapBow,
		P1R1_CombatBaselineShot,
		P1R1_LocalPreviewAndWaitRemoteCheck,
		P1R1_CancelPreviewAndWaitRemoteCheck,
		P1R1_EquipForgeVisor,
		P1R1_EquipBullGauntlets,
		P1R1_EquipHoundMantle,
		P1R1_WaitPeer2SawEquip,
		P1R1_CombatEquippedShot,
		P1R1_SocketCoil,
		P1R1_CombatCoiledShot,
		P1R1_WaitPeer2ReadyLogout,
		P1R1_SignOut,
		P1R1_WaitPeer2AckLogout,
		P1R1_ReloginOpenSlot1,
		P1R1_ReloginEnter,
		P1R1_PrepareCheckpointAndSignal,
		P1R1_WaitPhase1Done,

		// ---- Phase 1, Role 2 (Slot 2: Tarek Stone) ----
		P1R2_WaitPeer1Active,
		P1R2_RejectLockedSlot1,
		P1R2_OpenSlot2,
		P1R2_RejectDuplicateNameCaseVariant,
		P1R2_CreateProfile,
		P1R2_EnterIfReady,
		P1R2_WaitPreviewActiveAndAssertIsolated,
		P1R2_WaitPreviewCanceledAndAssertIntact,
		P1R2_WaitEquipAndAssertPublicPrivate,
		P1R2_EquipReedCrown,
		P1R2_EquipCopperGuards,
		P1R2_EquipReedCharm,
		P1R2_WaitSocketAndAssertPrivate,
		P1R2_WaitOwnerSignOutAndAck,
		P1R2_ReacquirePeer1AndPrepareCheckpoint,
		P1R2_FinishPhase1,

		// ---- Phase 2, Role 1 (Persisted Slot 1 + Wardrobe Exercise) ----
		P2R1_OpenPersistedSlot1,
		P2R1_EnterPersistedSlot1,
		P2R1_WaitPeer2Persisted,
		P2R1_WaitLateObserverSynced,
		P2R1_UnequipBullGauntlets,
		P2R1_WaitLateObserverSawUnequip,
		P2R1_ReequipBullGauntlets,
		P2R1_ToggleHideHelmetAndSwapWeapon,
		P2R1_WaitWardrobeFinished,

		// ---- Phase 2, Role 2 (Persisted Slot 2 + Observer) ----
		P2R2_OpenPersistedSlot2,
		P2R2_EnterPersistedSlot2,
		P2R2_WaitPeer1Persisted,
		P2R2_WaitLateObserverJoined,
		P2R2_WaitWardrobeFinished,

		// ---- Phase 2, Role 3 (Late Observer, Slot 3: Lyra Reed) ----
		P2R3_OpenSlot3,
		P2R3_CreateProfile,
		P2R3_EnterIfReady,
		P2R3_VerifyPersistedPeers,
		P2R3_WaitPeer1Unequip,
		P2R3_WaitPeer1WardrobeUpdate,
		P2R3_CaptureShotIfRendered,
		P2R3_Finish,

		Done,
	};

	void NotifyRoleFinished(int32 Phase, int32 Role, bool bPassed, bool bGrouped);

	struct FClientRunner
	{
		int32 Role = 0;
		int32 Phase = 1;
		bool bGrouped = false;
		TWeakObjectPtr<UWorld> BoundWorld;
		bool bInitialized = false;
		EStage Stage = EStage::WaitConnected;
		bool bSent = false;

		double ProcessStartTime = 0.0;
		double ActiveStartTime = 0.0;
		double StageEnteredTime = 0.0;

		FString PriorNotice;
		int32 PriorRevision = 0;
		int32 PriorCoilCount = 0;

		FCalOutfit ExpectedStarter1;
		FCalOutfit ExpectedStarter2;
		FCalOutfit ExpectedEquipped2;
		FCalOutfit ExpectedStarter3;
		int32 StarterItemCount = 0;
		FCalOutfit CommittedBeforePreview;
		FCalProgress SnapshotBeforeLogout;
		FCalOutfit OutfitBeforeLogout;
		FCalGearStats PreHideHelmetSpearStats;
		FCalGearStats PreHideHelmetBowStats;

		FGuid ForgeVisorId;
		FGuid BullGauntletsId;
		FGuid HoundMantleId;
		FGuid SocketHostId;
		FGuid SocketCoilId;
		ECalItem SocketCoilKind = ECalItem::None;

		FGuid Role2CrownId;
		FGuid Role2GuardsId;
		FGuid Role2CharmId;
		FCalGearStats Role2PreCrownStats;

		// Live authoritative combat damage proof state (Phase 1 Role 1 against ACalyxTrainingDummy)
		uint32 LastImpactSerial = 0;
		double LastFireSentTime = -100.0;
		int32 BaselineFireWeakDmg = 0;
		int32 EquippedFireWeakDmg = 0;
		int32 CoiledFireWeakDmg = 0;

		TWeakObjectPtr<ACalyxCharacter> Peer1Pawn;
		TWeakObjectPtr<ACalyxCharacter> Peer2Pawn;
		TWeakObjectPtr<ACalyxCharacter> Peer3Pawn;

		TSet<FString> SentChatTokens;
		TArray<double> ChatSentTimes;

		FString ShotsDir;
		bool bShotRequested = false;
		double ShotReadyAt = 0.0;

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StageEnteredTime = Now;
			bSent = false;
		}

		void Finish(bool bPassed, const FString& Detail)
		{
			if (Stage == EStage::Done)
			{
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK %s phase=%d role=%d stage=%d %s"),
				bPassed ? TEXT("PASS") : TEXT("FAIL"), Phase, Role, static_cast<int32>(Stage), *Detail);
			Stage = EStage::Done;
			NotifyRoleFinished(Phase, Role, bPassed, bGrouped);
		}

		bool CanPaceChat(double Now)
		{
			const double Cutoff = Now - ChatPaceWindowSec;
			int32 Drop = 0;
			while (Drop < ChatSentTimes.Num() && ChatSentTimes[Drop] <= Cutoff)
			{
				++Drop;
			}
			if (Drop > 0)
			{
				ChatSentTimes.RemoveAt(0, Drop, EAllowShrinking::No);
			}
			return ChatSentTimes.Num() < ChatPaceMaxInWindow;
		}

		bool SendTokenOnce(ACalyxPlayerState& PS, const TCHAR* Token, double Now)
		{
			const FString Key(Token);
			if (SentChatTokens.Contains(Key))
			{
				return true;
			}
			if (!CanPaceChat(Now))
			{
				return false;
			}
			ECalyxChatChannel OutChan = ECalyxChatChannel::Say;
			if (!PS.SubmitChatInput(FString::Printf(TEXT("/say %s"), Token), ECalyxChatChannel::Say, OutChan))
			{
				Finish(false, FString::Printf(TEXT("SubmitChatInput rejected '/say %s'"), Token));
				return false;
			}
			SentChatTokens.Add(Key);
			ChatSentTimes.Add(Now);
			return true;
		}

		static bool HasToken(const ACalyxPlayerState& PS, const TCHAR* Token)
		{
			const TArray<FCalyxChatMessage> History = PS.GetVisibleChatHistory();
			return History.ContainsByPredicate([Token](const FCalyxChatMessage& M)
			{
				return M.Text == Token;
			});
		}

		void SyncImpactSerial(const ACalyxCharacter& Self)
		{
			for (const FCalyxImpact& Imp : Self.RecentImpacts())
			{
				if (Imp.Serial > LastImpactSerial)
				{
					LastImpactSerial = Imp.Serial;
				}
			}
		}

		/** Returns >0 on primary Fire Arrow weakpoint impact on Dummy, <0 on unexpected non-weak primary hit, 0 while waiting. */
		int32 PollFireWeakImpact(const ACalyxCharacter& Self, const ACalyxTrainingDummy& Dummy, double Now)
		{
			for (const FCalyxImpact& Imp : Self.RecentImpacts())
			{
				if (Imp.Serial <= LastImpactSerial)
				{
					continue;
				}
				LastImpactSerial = Imp.Serial;
				if (Imp.Target.Get() != &Dummy || Imp.Action != ECalAction::Fire || Imp.Amount <= 0)
				{
					continue;
				}
				if (Imp.bWeak)
				{
					return Imp.Amount;
				}
				// Burn ticks fire at >= 0.75s after primary impact; an early non-weak Fire receipt means the primary arrow missed the crown.
				if (Now - LastFireSentTime < 0.55)
				{
					return -Imp.Amount;
				}
			}
			return 0;
		}

		bool AssertRemotePrivacy(const ACalyxCharacter* Remote, const TCHAR* Label)
		{
			if (!IsValid(Remote) || !IsValid(Remote->Profile))
			{
				Finish(false, FString::Printf(TEXT("%s pawn missing or invalid"), Label));
				return false;
			}
			FString Reason;
			if (!VerifyRemotePrivateStateHidden(*Remote->Profile, Reason))
			{
				Finish(false, FString::Printf(TEXT("%s: %s"), Label, *Reason));
				return false;
			}
			return true;
		}

		bool AssertOwnStats(const UCalyxProfileComponent& Profile, const TCHAR* Context)
		{
			FString Reason;
			if (!VerifyStatsMatchGearRules(Profile, Reason))
			{
				Finish(false, FString::Printf(TEXT("%s: %s"), Context, *Reason));
				return false;
			}
			return true;
		}

		bool AssertAppearance(
			const ACalyxCharacter& Char,
			const FCalOutfit& ExpectedOutfit,
			uint8 ExpectedShownHead,
			bool bExpectedWearsGuards,
			bool bExpectedMantle,
			const TCHAR* Context)
		{
			FString Reason;
			if (!VerifyAppearanceComponent(Char, ExpectedOutfit, ExpectedShownHead, bExpectedWearsGuards, bExpectedMantle, Reason))
			{
				Finish(false, FString::Printf(TEXT("%s: %s"), Context, *Reason));
				return false;
			}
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
				Phase = ParseClientPhase();
				ShotsDir = ParseShotsDir();
				ProcessStartTime = Now;
				StageEnteredTime = Now;
				const FCalProgress Starter1 = CalyxGear::Starter(Player1Name, MakeLook1());
				StarterItemCount = Starter1.Items.Num();
				ExpectedStarter1 = CalyxGear::Outfit(Starter1);
				FCalProgress Starter2 = CalyxGear::Starter(Player2Name, MakeLook2());
				ExpectedStarter2 = CalyxGear::Outfit(Starter2);
				{
					FString GearErr;
					if (const FCalItemRow* R = FindFirstItemOfKind(Starter2, ECalItem::ReedCrown))
					{
						CalyxGear::Equip(Starter2, R->Id, true, GearErr);
					}
					if (const FCalItemRow* R = FindFirstItemOfKind(Starter2, ECalItem::CopperGuards))
					{
						CalyxGear::Equip(Starter2, R->Id, true, GearErr);
					}
					if (const FCalItemRow* R = FindFirstItemOfKind(Starter2, ECalItem::ReedCharm))
					{
						CalyxGear::Equip(Starter2, R->Id, true, GearErr);
					}
				}
				ExpectedEquipped2 = CalyxGear::Outfit(Starter2);
				ExpectedStarter3 = CalyxGear::Outfit(CalyxGear::Starter(Player3Name, MakeLook3()));
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK START phase=%d role=%d grouped=%d testId=%s render=%d"),
					Phase, Role, bGrouped ? 1 : 0, *ParseTestId(), IsRenderClient() ? 1 : 0);
			}

			if (ActiveStartTime <= 0.0)
			{
				if (Now - ProcessStartTime > StartupTimeoutSec)
				{
					Finish(false, FString::Printf(TEXT("timed out waiting %.0fs to connect and reach Choose"), StartupTimeoutSec));
					return;
				}
			}
			else
			{
				const double PhaseLimit = (Phase == 1) ? Phase1ClientTimeoutSec : Phase2ClientTimeoutSec;
				if (Now - ActiveStartTime > PhaseLimit)
				{
					Finish(false, FString::Printf(TEXT("timed out after %.1fs in phase=%d"), Now - ActiveStartTime, Phase));
					return;
				}
			}

			UWorld* World = PC.GetWorld();
			if (!World || World->GetNetMode() != NM_Client)
			{
				return;
			}

			ACalyxCharacter* Char = Cast<ACalyxCharacter>(PC.GetPawn());
			ACalyxPlayerState* PS = PC.GetPlayerState<ACalyxPlayerState>();
			if (!IsValid(Char) || !IsValid(Char->Profile) || !IsValid(PS) || !Char->IsLocallyControlled())
			{
				return;
			}

			UCalyxProfileComponent& Profile = *Char->Profile;

			if (Profile.Step() == ECalProfileStep::Failed)
			{
				Finish(false, FString::Printf(TEXT("entered ECalProfileStep::Failed notice='%s'"), *Profile.Notice()));
				return;
			}

			const bool bExtendedStage = (Stage == EStage::P2R1_WaitLateObserverSynced
				|| Stage == EStage::P2R2_WaitLateObserverJoined
				|| Stage == EStage::P1R2_WaitSocketAndAssertPrivate);
			const double StageLimit = bExtendedStage ? ExtendedWaitStageTimeoutSec : StageTimeoutSec;
			if (Stage != EStage::WaitConnected && Now - StageEnteredTime > StageLimit)
			{
				Finish(false, FString::Printf(
					TEXT("stage timeout (%.1fs) step=%s busy=%d slot=%d rev=%d psName='%s' pos=%s weapon=%d dmg=%d/%d/%d notice='%s' worn=[%s]"),
					Now - StageEnteredTime, StepName(Profile.Step()), Profile.Busy() ? 1 : 0,
					Profile.LocalSlot(), Profile.Progress().Revision, *PS->GetGuestDisplayName(),
					*Char->GetActorLocation().ToCompactString(), static_cast<int32>(Char->Weapon),
					BaselineFireWeakDmg, EquippedFireWeakDmg, CoiledFireWeakDmg,
					*Profile.Notice(), *DescribeOutfit(Profile.Worn())));
				return;
			}

			if (Stage == EStage::WaitConnected)
			{
				if (!Profile.Enabled() || Profile.Step() != ECalProfileStep::Choose)
				{
					return;
				}
				if (Profile.AllowsPlay() || Profile.Playing())
				{
					Finish(false, TEXT("AllowsPlay/Playing must be false while in ECalProfileStep::Choose"));
					return;
				}
				if (Profile.Worn().bActive)
				{
					Finish(false, TEXT("Worn().bActive must be false before entering a profile"));
					return;
				}
				ActiveStartTime = Now;
				if (Phase == 1)
				{
					EnterStage(Role == 1 ? EStage::P1R1_OpenSlot1 : EStage::P1R2_WaitPeer1Active, Now);
				}
				else
				{
					EnterStage(Role == 1 ? EStage::P2R1_OpenPersistedSlot1
						: (Role == 2 ? EStage::P2R2_OpenPersistedSlot2 : EStage::P2R3_OpenSlot3), Now);
				}
				return;
			}

			if (Phase == 1)
			{
				if (Role == 1)
				{
					TickPhase1Role1(PC, World, *Char, *PS, Profile, Now);
				}
				else if (Role == 2)
				{
					TickPhase1Role2(PC, World, *Char, *PS, Profile, Now);
				}
			}
			else
			{
				if (Role == 1)
				{
					TickPhase2Role1(World, *Char, *PS, Profile, Now);
				}
				else if (Role == 2)
				{
					TickPhase2Role2(World, *Char, *PS, Profile, Now);
				}
				else if (Role == 3)
				{
					TickPhase2Role3(PC, World, *Char, *PS, Profile, Now);
				}
			}
		}

		// =====================================================================
		// Phase 1 — Role 1 (Slot 1: Vespera Vale)
		// =====================================================================

		void TickPhase1Role1(ACalyxController& PC, UWorld* World, ACalyxCharacter& Char, ACalyxPlayerState& PS, UCalyxProfileComponent& Profile, double Now)
		{
			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;

			switch (Stage)
			{
			case EStage::P1R1_OpenSlot1:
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
					if (Profile.AllowsPlay())
					{
						Finish(false, TEXT("AllowsPlay must be false while in Create"));
						return;
					}
					EnterStage(EStage::P1R1_CreateProfile, Now);
				}
				return;

			case EStage::P1R1_CreateProfile:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerCreate(Player1Name, MakeLook1());
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 create_transition=Ready"));
					EnterStage(EStage::P1R1_EnterIfReady, Now);
					return;
				}
				if (Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player1Name)
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 create_transition=Playing"));
					EnterStage(EStage::P1R1_WaitPeer2Starter, Now);
				}
				return;

			case EStage::P1R1_EnterIfReady:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player1Name)
				{
					EnterStage(EStage::P1R1_WaitPeer2Starter, Now);
				}
				return;

			case EStage::P1R1_WaitPeer2Starter:
			{
				if (!Profile.AllowsPlay() || !Profile.Worn().bActive)
				{
					Finish(false, TEXT("Role 1 in Playing must have AllowsPlay and active Worn"));
					return;
				}
				if (Profile.Progress().Name != Player1Name || !(Profile.Progress().Look == MakeLook1()))
				{
					Finish(false, FString::Printf(TEXT("Role 1 created state mismatch Name='%s'"), *Profile.Progress().Name));
					return;
				}
				if (!(Profile.Worn() == ExpectedStarter1))
				{
					Finish(false, FString::Printf(TEXT("Role 1 starter Worn mismatch got=[%s] expected=[%s]"),
						*DescribeOutfit(Profile.Worn()), *DescribeOutfit(ExpectedStarter1)));
					return;
				}
				if (!AssertAppearance(Char, ExpectedStarter1, 0, false, false, TEXT("Role 1 starter")))
				{
					return;
				}
				if (!AssertOwnStats(Profile, TEXT("Role 1 starter")))
				{
					return;
				}
				ACalyxCharacter* Peer2 = FindRemotePawnByLook(World, &Char, MakeLook2());
				if (!Peer2 || !Peer2->Profile->HasBegunPlay()) return;
				const ACalyxPlayerState* Peer2PS = Peer2->GetPlayerState<ACalyxPlayerState>();
				if (!Peer2PS || Peer2PS->GetGuestDisplayName() != Player2Name) return;
				if (!(Peer2->Profile->Worn() == ExpectedStarter2)) return;
				if (!AssertRemotePrivacy(Peer2, TEXT("Role1->Peer2 starter"))) return;
				if (!AssertAppearance(*Peer2, ExpectedStarter2, 0, false, false, TEXT("Role1->Peer2 starter"))) return;
				Peer2Pawn = Peer2;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 observed_peer2_starter"));
				EnterStage(EStage::P1R1_WaitServerAwards, Now);
				return;
			}

			case EStage::P1R1_WaitServerAwards:
			{
				if (Profile.Busy()) return;
				const FCalProgress& Prog = Profile.Progress();
				const FCalItemRow* BullRow = FindFirstItemOfKind(Prog, ECalItem::BullGauntlets);
				const FCalItemRow* MantleRow = FindFirstItemOfKind(Prog, ECalItem::HoundMantle);
				const FCalItemRow* VisorRow = FindFirstItemOfKind(Prog, ECalItem::ForgeVisor);
				FGuid HostId, CoilId;
				ECalItem CoilKind = ECalItem::None;
				FString Err;
				// The Bull's own dice can give all three pieces. Seven salvage means the Hound and the Fanear are in too.
				if (!BullRow || !MantleRow || !VisorRow || Prog.Salvage < 7 || !FindValidSocketPair(Prog, HostId, CoilId, CoilKind, Err))
				{
					return;
				}
				if (Prog.XP <= 0 || Prog.Shards <= 0 || Prog.Salvage < 7
					|| (Prog.SpearXP <= 0 && Prog.BowXP <= 0) || Prog.Revision <= 1)
				{
					Finish(false, FString::Printf(TEXT("Role 1 award progression incomplete XP=%d Shards=%d Salvage=%d Rev=%d"),
						Prog.XP, Prog.Shards, Prog.Salvage, Prog.Revision));
					return;
				}
				const int32 PlayerLevel = CalyxGear::Level(Prog.XP);
				const int32 BullReq = CalyxGear::Info(ECalItem::BullGauntlets).Level;
				const int32 VisorReq = CalyxGear::Info(ECalItem::ForgeVisor).Level;
				if (PlayerLevel < BullReq || PlayerLevel < VisorReq)
				{
					Finish(false, FString::Printf(TEXT("Awarded gear level req not met (level=%d bullReq=%d visorReq=%d XP=%d)"),
						PlayerLevel, BullReq, VisorReq, Prog.XP));
					return;
				}
				ForgeVisorId = VisorRow->Id;
				BullGauntletsId = BullRow->Id;
				HoundMantleId = MantleRow->Id;
				SocketHostId = HostId;
				SocketCoilId = CoilId;
				SocketCoilKind = CoilKind;
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK MILESTONE phase=1 role=1 awards_received xp=%d level=%d shards=%d salvage=%d rev=%d"),
					Prog.XP, PlayerLevel, Prog.Shards, Prog.Salvage, Prog.Revision);
				EnterStage(EStage::P1R1_ApproachDummyAndSwapBow, Now);
				return;
			}

			case EStage::P1R1_ApproachDummyAndSwapBow:
			{
				ACalyxTrainingDummy* Dummy = FindTrainingDummy(World);
				if (!Dummy || !Char.Combat) return;
				if (!bSent)
				{
					bSent = true;
					if (Char.Weapon != ECalyxWeapon::Bow)
					{
						Char.SwapWeapon();
					}
				}
				const FVector DummyLoc = Dummy->GetActorLocation();
				const FVector DummyFwd = Dummy->GetActorForwardVector().GetSafeNormal2D();
				const FVector BowSpot = DummyLoc + DummyFwd * DummyBowStandoffCm;
				if (!MoveToward(PC, Char, BowSpot, 25.f))
				{
					return;
				}
				if (Char.Weapon != ECalyxWeapon::Bow || !IsGroundedAndSettled(Char))
				{
					return;
				}
				if (FVector::Dist2D(Char.GetActorLocation(), DummyLoc) < DummyPulseSafeMinCm)
				{
					Finish(false, FString::Printf(TEXT("Bow combat spot too close to TrainingDummy pulse (dist=%.1f)"),
						FVector::Dist2D(Char.GetActorLocation(), DummyLoc)));
					return;
				}
				AimAtCrown(PC, Char, *Dummy);
				SyncImpactSerial(Char);
				EnterStage(EStage::P1R1_CombatBaselineShot, Now);
				return;
			}

			case EStage::P1R1_CombatBaselineShot:
			{
				ACalyxTrainingDummy* Dummy = FindTrainingDummy(World);
				if (!Dummy || !Char.Combat) return;
				AimAtCrown(PC, Char, *Dummy);

				if (!bSent)
				{
					if (Now - StageEnteredTime < AimSettleSec
						|| Char.Combat->Action() != ECalAction::None
						|| Char.Combat->IsSwapping()
						|| Char.Combat->CooldownLeft(ECalAction::Fire) > 0.f)
					{
						return;
					}
					if (Dummy->IsDown() || Dummy->IsExposed())
					{
						Finish(false, FString::Printf(TEXT("TrainingDummy not clean before baseline shot (down=%d exposed=%d)"),
							Dummy->IsDown() ? 1 : 0, Dummy->IsExposed() ? 1 : 0));
						return;
					}
					SyncImpactSerial(Char);
					bSent = true;
					LastFireSentTime = Now;
					Char.Combat->SkillPressed(0); // Fire Arrow at Crown weakpoint (fixed base damage, no DrawAlpha jitter, no Exposed)
					return;
				}

				if (BaselineFireWeakDmg == 0)
				{
					const int32 Hit = PollFireWeakImpact(Char, *Dummy, Now);
					if (Hit < 0)
					{
						Finish(false, FString::Printf(TEXT("Baseline Fire Arrow struck body instead of Crown weakpoint (dmg=%d pos=%s)"),
							-Hit, *Char.GetActorLocation().ToCompactString()));
						return;
					}
					if (Hit > 0)
					{
						BaselineFireWeakDmg = Hit;
					}
					else
					{
						return;
					}
				}

				if (Char.Combat->Action() != ECalAction::None || Now - LastFireSentTime < FireQuietAfterShotSec)
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 combat_baseline_fire_weak dmg=%d dummyHp=%d"),
					BaselineFireWeakDmg, Dummy->GetHp());
				EnterStage(EStage::P1R1_LocalPreviewAndWaitRemoteCheck, Now);
				return;
			}

			case EStage::P1R1_LocalPreviewAndWaitRemoteCheck:
			{
				if (!bSent)
				{
					CommittedBeforePreview = Profile.Worn();
					FCalOutfit Draft = CommittedBeforePreview;
					Draft.Head = VisorDesign;
					Draft.Gloves = BullDesign;
					Draft.Back = MantleDesign;
					Draft.Look.Dye = 7;
					Profile.Preview(Draft);
					if (!(Profile.Worn() == CommittedBeforePreview))
					{
						Finish(false, TEXT("Local Preview mutated committed Worn() outfit"));
						return;
					}
					if (!AssertAppearance(Char, Draft, VisorDesign, true, true, TEXT("Role 1 local preview")))
					{
						return;
					}
					if (!SendTokenOnce(PS, TEXT("p1_preview_active"), Now)) return;
					bSent = true;
					return;
				}
				if (!(Profile.Worn() == CommittedBeforePreview))
				{
					Finish(false, TEXT("Committed Worn() drifted during active local Preview"));
					return;
				}
				if (HasToken(PS, TEXT("p2_preview_isolated")))
				{
					EnterStage(EStage::P1R1_CancelPreviewAndWaitRemoteCheck, Now);
				}
				return;
			}

			case EStage::P1R1_CancelPreviewAndWaitRemoteCheck:
				if (!bSent)
				{
					Profile.EndPreview();
					if (!(Profile.Worn() == CommittedBeforePreview))
					{
						Finish(false, TEXT("EndPreview altered committed Worn() outfit"));
						return;
					}
					if (!AssertAppearance(Char, CommittedBeforePreview, 0, false, false, TEXT("Role 1 preview cancel")))
					{
						return;
					}
					if (!SendTokenOnce(PS, TEXT("p1_preview_canceled"), Now)) return;
					bSent = true;
					return;
				}
				if (HasToken(PS, TEXT("p2_cancel_ok")))
				{
					EnterStage(EStage::P1R1_EquipForgeVisor, Now);
				}
				return;

			case EStage::P1R1_EquipForgeVisor:
				if (!bSent)
				{
					if (Profile.Busy() || (Char.Combat && Char.Combat->Action() != ECalAction::None)) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(ForgeVisorId, true);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Row = CalyxGear::Find(Profile.Progress(), ForgeVisorId);
					if (!Row || Row->Equipped != ECalSlot::Head || Profile.Worn().Head != VisorDesign || Profile.Worn().Look.bHideHelmet)
					{
						Finish(false, FString::Printf(TEXT("ForgeVisor equip did not commit (worn.Head=%u expected=%u hideHelm=%d notice='%s')"),
							Profile.Worn().Head, VisorDesign, Profile.Worn().Look.bHideHelmet ? 1 : 0, *Profile.Notice()));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), VisorDesign, false, false, TEXT("Role 1 after ForgeVisor equip"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 1 after ForgeVisor equip"))) return;
					EnterStage(EStage::P1R1_EquipBullGauntlets, Now);
				}
				return;

			case EStage::P1R1_EquipBullGauntlets:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(BullGauntletsId, true);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Row = CalyxGear::Find(Profile.Progress(), BullGauntletsId);
					if (!Row || Row->Equipped != ECalSlot::Gloves || Profile.Worn().Gloves != BullDesign)
					{
						Finish(false, FString::Printf(TEXT("BullGauntlets equip did not commit (worn.Gloves=%u expected=%u notice='%s')"),
							Profile.Worn().Gloves, BullDesign, *Profile.Notice()));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), VisorDesign, true, false, TEXT("Role 1 after BullGauntlets equip"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 1 after BullGauntlets equip"))) return;
					EnterStage(EStage::P1R1_EquipHoundMantle, Now);
				}
				return;

			case EStage::P1R1_EquipHoundMantle:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(HoundMantleId, true);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Row = CalyxGear::Find(Profile.Progress(), HoundMantleId);
					if (!Row || Row->Equipped != ECalSlot::Back || Profile.Worn().Back != MantleDesign)
					{
						Finish(false, FString::Printf(TEXT("HoundMantle equip did not commit (worn.Back=%u expected=%u notice='%s')"),
							Profile.Worn().Back, MantleDesign, *Profile.Notice()));
						return;
					}
					if (!(Profile.Worn() == CalyxGear::Outfit(Profile.Progress())))
					{
						Finish(false, TEXT("Worn() diverged from CalyxGear::Outfit(Progress()) after equip"));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), VisorDesign, true, true, TEXT("Role 1 after HoundMantle equip"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 1 after HoundMantle equip"))) return;
					EnterStage(EStage::P1R1_WaitPeer2SawEquip, Now);
				}
				return;

			case EStage::P1R1_WaitPeer2SawEquip:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p1_equipped"), Now)) return;
					bSent = true;
				}
				if (HasToken(PS, TEXT("p2_saw_equip")))
				{
					EnterStage(EStage::P1R1_CombatEquippedShot, Now);
				}
				return;

			case EStage::P1R1_CombatEquippedShot:
			{
				ACalyxTrainingDummy* Dummy = FindTrainingDummy(World);
				if (!Dummy || !Char.Combat) return;
				AimAtCrown(PC, Char, *Dummy);

				if (!bSent)
				{
					if (Now - StageEnteredTime < AimSettleSec
						|| Now - LastFireSentTime < FireCooldownSafetySec
						|| Char.Combat->CooldownLeft(ECalAction::Fire) > 0.f
						|| Char.Combat->Action() != ECalAction::None
						|| Char.Combat->IsSwapping())
					{
						return;
					}
					if (Dummy->IsDown() || Dummy->IsExposed())
					{
						Finish(false, FString::Printf(TEXT("TrainingDummy not clean before equipped shot (down=%d exposed=%d)"),
							Dummy->IsDown() ? 1 : 0, Dummy->IsExposed() ? 1 : 0));
						return;
					}
					SyncImpactSerial(Char);
					bSent = true;
					LastFireSentTime = Now;
					Char.Combat->SkillPressed(0);
					return;
				}

				if (EquippedFireWeakDmg == 0)
				{
					const int32 Hit = PollFireWeakImpact(Char, *Dummy, Now);
					if (Hit < 0)
					{
						Finish(false, FString::Printf(TEXT("Equipped Fire Arrow struck body instead of Crown weakpoint (dmg=%d)"), -Hit));
						return;
					}
					if (Hit > 0)
					{
						EquippedFireWeakDmg = Hit;
						if (EquippedFireWeakDmg <= BaselineFireWeakDmg)
						{
							Finish(false, FString::Printf(
								TEXT("Authoritative Fire Arrow weakpoint damage did not increase after equipping ForgeVisor+BullGauntlets+HoundMantle (baseline=%d equipped=%d)"),
								BaselineFireWeakDmg, EquippedFireWeakDmg));
							return;
						}
					}
					else
					{
						return;
					}
				}

				if (Char.Combat->Action() != ECalAction::None || Now - LastFireSentTime < FireQuietAfterShotSec)
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 combat_equipped_fire_weak dmg=%d baseline=%d dummyHp=%d"),
					EquippedFireWeakDmg, BaselineFireWeakDmg, Dummy->GetHp());
				EnterStage(EStage::P1R1_SocketCoil, Now);
				return;
			}

			case EStage::P1R1_SocketCoil:
				if (!bSent)
				{
					if (Profile.Busy() || (Char.Combat && Char.Combat->Action() != ECalAction::None)) return;
					const FCalItemRow* Host = CalyxGear::Find(Profile.Progress(), SocketHostId);
					if (!Host)
					{
						Finish(false, TEXT("Socket host item vanished before ServerSocket"));
						return;
					}
					PriorRevision = Profile.Progress().Revision;
					PriorCoilCount = Host->Coils.Num();
					bSent = true;
					Profile.ServerSocket(SocketHostId, SocketCoilId);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Host = CalyxGear::Find(Profile.Progress(), SocketHostId);
					if (!Host || Host->Coils.Num() != PriorCoilCount + 1 || !Host->Coils.Contains(SocketCoilKind))
					{
						Finish(false, FString::Printf(TEXT("Mod coil did not persist on host item (notice='%s')"), *Profile.Notice()));
						return;
					}
					if (!AssertOwnStats(Profile, TEXT("Role 1 after ServerSocket"))) return;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 socket_committed hostSlot=%u coils=%d rev=%d"),
						static_cast<uint32>(Host->Equipped), Host->Coils.Num(), Profile.Progress().Revision);
					EnterStage(EStage::P1R1_CombatCoiledShot, Now);
				}
				return;

			case EStage::P1R1_CombatCoiledShot:
			{
				ACalyxTrainingDummy* Dummy = FindTrainingDummy(World);
				if (!Dummy || !Char.Combat) return;
				AimAtCrown(PC, Char, *Dummy);

				if (!bSent)
				{
					if (Now - StageEnteredTime < AimSettleSec
						|| Now - LastFireSentTime < FireCooldownSafetySec
						|| Char.Combat->CooldownLeft(ECalAction::Fire) > 0.f
						|| Char.Combat->Action() != ECalAction::None
						|| Char.Combat->IsSwapping())
					{
						return;
					}
					if (Dummy->IsDown() || Dummy->IsExposed())
					{
						Finish(false, FString::Printf(TEXT("TrainingDummy not clean before coiled shot (down=%d exposed=%d)"),
							Dummy->IsDown() ? 1 : 0, Dummy->IsExposed() ? 1 : 0));
						return;
					}
					SyncImpactSerial(Char);
					bSent = true;
					LastFireSentTime = Now;
					Char.Combat->SkillPressed(0);
					return;
				}

				if (CoiledFireWeakDmg == 0)
				{
					const int32 Hit = PollFireWeakImpact(Char, *Dummy, Now);
					if (Hit < 0)
					{
						Finish(false, FString::Printf(TEXT("Coiled Fire Arrow struck body instead of Crown weakpoint (dmg=%d)"), -Hit));
						return;
					}
					if (Hit > 0)
					{
						CoiledFireWeakDmg = Hit;
						if (CoiledFireWeakDmg <= EquippedFireWeakDmg)
						{
							Finish(false, FString::Printf(
								TEXT("Authoritative Fire Arrow weakpoint damage did not increase after socketing FocusCoil (equipped=%d coiled=%d)"),
								EquippedFireWeakDmg, CoiledFireWeakDmg));
							return;
						}
					}
					else
					{
						return;
					}
				}

				if (Char.Combat->Action() != ECalAction::None || Now - LastFireSentTime < FireQuietAfterShotSec)
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 combat_coiled_fire_weak dmg=%d equipped=%d baseline=%d dummyHp=%d"),
					CoiledFireWeakDmg, EquippedFireWeakDmg, BaselineFireWeakDmg, Dummy->GetHp());
				EnterStage(EStage::P1R1_WaitPeer2ReadyLogout, Now);
				return;
			}

			case EStage::P1R1_WaitPeer2ReadyLogout:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p1_socketed"), Now)) return;
					bSent = true;
				}
				if (HasToken(PS, TEXT("p2_ready_logout")))
				{
					SnapshotBeforeLogout = Profile.Progress();
					OutfitBeforeLogout = Profile.Worn();
					EnterStage(EStage::P1R1_SignOut, Now);
				}
				return;

			case EStage::P1R1_SignOut:
				if (!bSent)
				{
					if (Profile.Busy() || (Char.Combat && Char.Combat->Action() != ECalAction::None)) return;
					bSent = true;
					Profile.ServerSignOut();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Choose)
				{
					if (Profile.Playing() || Profile.AllowsPlay() || Profile.LocalSlot() != 0
						|| Profile.Worn().bActive || Profile.Progress().Items.Num() != 0)
					{
						Finish(false, FString::Printf(
							TEXT("ServerSignOut left stale owner profile state (slot=%d playing=%d active=%d items=%d)"),
							Profile.LocalSlot(), Profile.Playing() ? 1 : 0,
							Profile.Worn().bActive ? 1 : 0, Profile.Progress().Items.Num()));
						return;
					}
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 owner_signed_out slot=0 step=Choose"));
					EnterStage(EStage::P1R1_WaitPeer2AckLogout, Now);
				}
				return;

			case EStage::P1R1_WaitPeer2AckLogout:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p1_signed_out"), Now)) return;
					bSent = true;
				}
				if (HasToken(PS, TEXT("p2_ack_logout")))
				{
					EnterStage(EStage::P1R1_ReloginOpenSlot1, Now);
				}
				return;

			case EStage::P1R1_ReloginOpenSlot1:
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
					if (Profile.LocalSlot() != 1 || !ProgressEquivalent(Profile.Progress(), SnapshotBeforeLogout, Diff))
					{
						Finish(false, FString::Printf(
							TEXT("Relogin Ready progress differed from pre-logout state (slot=%d diff=%s)"),
							Profile.LocalSlot(), *Diff));
						return;
					}
					EnterStage(EStage::P1R1_ReloginEnter, Now);
				}
				return;

			case EStage::P1R1_ReloginEnter:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player1Name)
				{
					FString Diff;
					if (!Profile.AllowsPlay()
						|| !(Profile.Worn() == OutfitBeforeLogout)
						|| Profile.Worn().Head != VisorDesign
						|| !ProgressEquivalent(Profile.Progress(), SnapshotBeforeLogout, Diff))
					{
						Finish(false, FString::Printf(
							TEXT("Relogin Playing state mismatch (name='%s' diff='%s' worn=[%s])"),
							*PS.GetGuestDisplayName(), *Diff, *DescribeOutfit(Profile.Worn())));
						return;
					}
					if (!AssertAppearance(Char, OutfitBeforeLogout, VisorDesign, true, true, TEXT("Role 1 after relogin"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 1 after relogin"))) return;
					if (ACalyxCharacter* Peer2 = FindRemotePawnByDisplayName(World, &Char, Player2Name))
					{
						Peer2Pawn = Peer2;
						if (!AssertRemotePrivacy(Peer2, TEXT("Role1->Peer2 after relogin"))) return;
						if (Peer2->Profile->HasBegunPlay() && Peer2->Profile->Worn() == ExpectedEquipped2)
						{
							if (!AssertAppearance(*Peer2, ExpectedEquipped2, 0, true, false, TEXT("Role1->Peer2 distinct gear after relogin"))) return;
						}
					}
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=1 relogged_full_state"));
					EnterStage(EStage::P1R1_PrepareCheckpointAndSignal, Now);
				}
				return;

			case EStage::P1R1_PrepareCheckpointAndSignal:
				// Hold Bow and settle at a distinct safe Reach checkpoint so Phase 2 verifies non-default weapon + position.
				if (!bSent)
				{
					bSent = true;
					if (Char.Weapon != ECalyxWeapon::Bow)
					{
						Char.SwapWeapon();
					}
				}
				if (!MoveToward(PC, Char, SafeCheckpoint1, 35.f))
				{
					return;
				}
				if (Char.Weapon != ECalyxWeapon::Bow || !IsGroundedAndSettled(Char))
				{
					return;
				}
				EnterStage(EStage::P1R1_WaitPhase1Done, Now);
				return;

			case EStage::P1R1_WaitPhase1Done:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p1_relogged"), Now)) return;
					bSent = true;
				}
				if (HasToken(PS, TEXT("p2_phase1_done")))
				{
					Finish(true, FString::Printf(
						TEXT("create+preview_cancel+visor+equip+socket+combat_dmg=%d/%d/%d+logout+relogin+checkpoint+privacy"),
						BaselineFireWeakDmg, EquippedFireWeakDmg, CoiledFireWeakDmg));
				}
				return;

			default:
				break;
			}
		}

		// =====================================================================
		// Phase 1 — Role 2 (Slot 2: Tarek Stone + Slot Lock + Duplicate Name + Distinct Gear)
		// =====================================================================

		void TickPhase1Role2(ACalyxController& PC, UWorld* World, ACalyxCharacter& Char, ACalyxPlayerState& PS, UCalyxProfileComponent& Profile, double Now)
		{
			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;
			const uint8 CopperDesign = CalyxGear::Info(ECalItem::CopperGuards).Design;
			const uint8 CharmDesign = CalyxGear::Info(ECalItem::ReedCharm).Design;

			switch (Stage)
			{
			case EStage::P1R2_WaitPeer1Active:
			{
				ACalyxCharacter* Peer1 = FindRemotePawnByLook(World, &Char, MakeLook1());
				if (!Peer1 || !Peer1->Profile->HasBegunPlay()) return;
				const ACalyxPlayerState* Peer1PS = Peer1->GetPlayerState<ACalyxPlayerState>();
				if (!Peer1PS || Peer1PS->GetGuestDisplayName() != Player1Name) return;
				if (!(Peer1->Profile->Worn() == ExpectedStarter1)) return;
				if (!AssertRemotePrivacy(Peer1, TEXT("Role2->Peer1 initial"))) return;
				if (!AssertAppearance(*Peer1, ExpectedStarter1, 0, false, false, TEXT("Role2->Peer1 initial"))) return;
				Peer1Pawn = Peer1;
				EnterStage(EStage::P1R2_RejectLockedSlot1, Now);
				return;
			}

			case EStage::P1R2_RejectLockedSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorNotice = Profile.Notice();
					bSent = true;
					Profile.ServerOpen(1);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() != ECalProfileStep::Choose || Profile.LocalSlot() == 1)
				{
					Finish(false, FString::Printf(TEXT("ServerOpen(1) succeeded while Slot 1 was held by Role 1 (step=%s slot=%d)"),
						StepName(Profile.Step()), Profile.LocalSlot()));
					return;
				}
				if (!Profile.Notice().IsEmpty() && Profile.Notice() != PriorNotice)
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 slot1_lock_rejected notice='%s'"), *Profile.Notice());
					EnterStage(EStage::P1R2_OpenSlot2, Now);
				}
				return;

			case EStage::P1R2_OpenSlot2:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(2);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					Finish(false, TEXT("Slot 2 already existed on a fresh -CalyxProfileTest DB"));
					return;
				}
				if (Profile.Step() == ECalProfileStep::Create && Profile.LocalSlot() == 2)
				{
					EnterStage(EStage::P1R2_RejectDuplicateNameCaseVariant, Now);
				}
				return;

			case EStage::P1R2_RejectDuplicateNameCaseVariant:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorNotice = Profile.Notice();
					bSent = true;
					Profile.ServerCreate(Player1DupCaseVariant, MakeLook2());
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready || Profile.Step() == ECalProfileStep::Playing)
				{
					Finish(false, FString::Printf(TEXT("Duplicate name case variant '%s' was wrongly accepted"), Player1DupCaseVariant));
					return;
				}
				if (Profile.Step() == ECalProfileStep::Create
					&& !Profile.Notice().IsEmpty()
					&& Profile.Notice() != PriorNotice)
				{
					if (Profile.AllowsPlay())
					{
						Finish(false, TEXT("AllowsPlay must remain false after duplicate name rejection"));
						return;
					}
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 duplicate_name_rejected notice='%s'"), *Profile.Notice());
					EnterStage(EStage::P1R2_CreateProfile, Now);
				}
				return;

			case EStage::P1R2_CreateProfile:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerCreate(Player2Name, MakeLook2());
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 create_transition=Ready"));
					EnterStage(EStage::P1R2_EnterIfReady, Now);
					return;
				}
				if (Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player2Name)
				{
					if (!Profile.AllowsPlay() || !(Profile.Worn() == ExpectedStarter2))
					{
						Finish(false, FString::Printf(TEXT("Role 2 Playing starter mismatch [%s]"), *DescribeOutfit(Profile.Worn())));
						return;
					}
					if (!AssertOwnStats(Profile, TEXT("Role 2 starter"))) return;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 create_transition=Playing"));
					EnterStage(EStage::P1R2_WaitPreviewActiveAndAssertIsolated, Now);
				}
				return;

			case EStage::P1R2_EnterIfReady:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player2Name)
				{
					if (!Profile.AllowsPlay() || !(Profile.Worn() == ExpectedStarter2))
					{
						Finish(false, FString::Printf(TEXT("Role 2 Enter starter mismatch [%s]"), *DescribeOutfit(Profile.Worn())));
						return;
					}
					if (!AssertOwnStats(Profile, TEXT("Role 2 starter"))) return;
					EnterStage(EStage::P1R2_WaitPreviewActiveAndAssertIsolated, Now);
				}
				return;

			case EStage::P1R2_WaitPreviewActiveAndAssertIsolated:
			{
				ACalyxCharacter* Peer1 = Peer1Pawn.Get();
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile))
				{
					Finish(false, TEXT("Peer 1 pawn vanished before preview isolation check"));
					return;
				}
				if (Peer1->Profile->Worn().Look.Dye == 7 || Peer1->Profile->Worn().Head != 0)
				{
					Finish(false, TEXT("Local-only Preview dye/visor leaked over network to Role 2"));
					return;
				}
				if (!HasToken(PS, TEXT("p1_preview_active"))) return;
				if (!(Peer1->Profile->Worn() == ExpectedStarter1))
				{
					Finish(false, FString::Printf(TEXT("Peer 1 preview leaked to Role 2: [%s]"), *DescribeOutfit(Peer1->Profile->Worn())));
					return;
				}
				if (!AssertAppearance(*Peer1, ExpectedStarter1, 0, false, false, TEXT("Role2->Peer1 during preview"))) return;
				if (!AssertRemotePrivacy(Peer1, TEXT("Role2->Peer1 during preview"))) return;
				if (SendTokenOnce(PS, TEXT("p2_preview_isolated"), Now))
				{
					EnterStage(EStage::P1R2_WaitPreviewCanceledAndAssertIntact, Now);
				}
				return;
			}

			case EStage::P1R2_WaitPreviewCanceledAndAssertIntact:
			{
				if (!HasToken(PS, TEXT("p1_preview_canceled"))) return;
				ACalyxCharacter* Peer1 = Peer1Pawn.Get();
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile) || !(Peer1->Profile->Worn() == ExpectedStarter1))
				{
					Finish(false, TEXT("Peer 1 committed outfit changed after preview cancel"));
					return;
				}
				if (!AssertAppearance(*Peer1, ExpectedStarter1, 0, false, false, TEXT("Role2->Peer1 after preview cancel"))) return;
				if (SendTokenOnce(PS, TEXT("p2_cancel_ok"), Now))
				{
					EnterStage(EStage::P1R2_WaitEquipAndAssertPublicPrivate, Now);
				}
				return;
			}

			case EStage::P1R2_WaitEquipAndAssertPublicPrivate:
			{
				if (!HasToken(PS, TEXT("p1_equipped"))) return;
				ACalyxCharacter* Peer1 = Peer1Pawn.Get();
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile)) return;
				const FCalOutfit& O = Peer1->Profile->Worn();
				if (!O.bActive || !(O.Look == MakeLook1()) || O.Head != VisorDesign || O.Gloves != BullDesign || O.Back != MantleDesign)
				{
					return;
				}
				if (!AssertAppearance(*Peer1, O, VisorDesign, true, true, TEXT("Role2->Peer1 after equip"))) return;
				if (!AssertRemotePrivacy(Peer1, TEXT("Role2->Peer1 after equip"))) return;
				if (SendTokenOnce(PS, TEXT("p2_saw_equip"), Now))
				{
					const FCalProgress& P = Profile.Progress();
					const FCalItemRow* CrownRow = FindFirstItemOfKind(P, ECalItem::ReedCrown);
					const FCalItemRow* GuardsRow = FindFirstItemOfKind(P, ECalItem::CopperGuards);
					const FCalItemRow* CharmRow = FindFirstItemOfKind(P, ECalItem::ReedCharm);
					if (!CrownRow || !GuardsRow || !CharmRow)
					{
						Finish(false, TEXT("Role 2 missing starter bag pieces (ReedCrown/CopperGuards/ReedCharm)"));
						return;
					}
					Role2CrownId = CrownRow->Id;
					Role2GuardsId = GuardsRow->Id;
					Role2CharmId = CharmRow->Id;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 saw_peer1_equipped visor=%u"), VisorDesign);
					EnterStage(EStage::P1R2_EquipReedCrown, Now);
				}
				return;
			}

			case EStage::P1R2_EquipReedCrown:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					Role2PreCrownStats = Profile.Stats(false);
					bSent = true;
					Profile.ServerEquip(Role2CrownId, true);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Row = CalyxGear::Find(Profile.Progress(), Role2CrownId);
					if (!Row || Row->Equipped != ECalSlot::Head
						|| !Profile.Worn().Look.bHideHelmet
						|| Profile.Worn().Head != 0)
					{
						Finish(false, FString::Printf(
							TEXT("Role 2 ReedCrown equip with bHideHelmet=true mismatch (worn.Head=%u hideHelm=%d notice='%s')"),
							Profile.Worn().Head, Profile.Worn().Look.bHideHelmet ? 1 : 0, *Profile.Notice()));
						return;
					}
					if (Profile.Stats(false).Armor <= Role2PreCrownStats.Armor)
					{
						Finish(false, TEXT("Role 2 hidden ReedCrown failed to grant Armor stats"));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), 0, false, false, TEXT("Role 2 hidden ReedCrown"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 2 after ReedCrown equip"))) return;
					EnterStage(EStage::P1R2_EquipCopperGuards, Now);
				}
				return;

			case EStage::P1R2_EquipCopperGuards:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(Role2GuardsId, true);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Row = CalyxGear::Find(Profile.Progress(), Role2GuardsId);
					if (!Row || Row->Equipped != ECalSlot::Gloves || Profile.Worn().Gloves != CopperDesign)
					{
						Finish(false, FString::Printf(TEXT("Role 2 CopperGuards equip mismatch (worn.Gloves=%u expected=%u)"),
							Profile.Worn().Gloves, CopperDesign));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), 0, true, false, TEXT("Role 2 after CopperGuards equip"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 2 after CopperGuards equip"))) return;
					EnterStage(EStage::P1R2_EquipReedCharm, Now);
				}
				return;

			case EStage::P1R2_EquipReedCharm:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(Role2CharmId, true);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Progress().Revision > PriorRevision)
				{
					const FCalItemRow* Row = CalyxGear::Find(Profile.Progress(), Role2CharmId);
					if (!Row || Row->Equipped != ECalSlot::Back || Profile.Worn().Back != CharmDesign
						|| !(Profile.Worn() == ExpectedEquipped2))
					{
						Finish(false, FString::Printf(TEXT("Role 2 ReedCharm equip mismatch [%s]"), *DescribeOutfit(Profile.Worn())));
						return;
					}
					if (!AssertAppearance(Char, ExpectedEquipped2, 0, true, false, TEXT("Role 2 distinct gear complete"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 2 after ReedCharm equip"))) return;
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 equipped_distinct_gear crownHidden=1 guards=%u charm=%u"),
						CopperDesign, CharmDesign);
					EnterStage(EStage::P1R2_WaitSocketAndAssertPrivate, Now);
				}
				return;

			case EStage::P1R2_WaitSocketAndAssertPrivate:
			{
				if (!HasToken(PS, TEXT("p1_socketed"))) return;
				if (!AssertRemotePrivacy(Peer1Pawn.Get(), TEXT("Role2->Peer1 after socket"))) return;
				if (SendTokenOnce(PS, TEXT("p2_ready_logout"), Now))
				{
					EnterStage(EStage::P1R2_WaitOwnerSignOutAndAck, Now);
				}
				return;
			}

			case EStage::P1R2_WaitOwnerSignOutAndAck:
			{
				// ACalyxCharacter::IsNetRelevantFor excludes non-playing peers from remote replication,
				// so Role 1's proxy may freeze or close channel during sign-out. Rely on owner + server
				// sign-out proof, verify privacy only if proxy is still present, and drop cached pointer.
				if (!HasToken(PS, TEXT("p1_signed_out"))) return;
				if (ACalyxCharacter* MaybePeer1 = Peer1Pawn.Get(); IsValid(MaybePeer1) && IsValid(MaybePeer1->Profile))
				{
					if (!AssertRemotePrivacy(MaybePeer1, TEXT("Role2->Peer1 during sign-out"))) return;
				}
				Peer1Pawn.Reset();
				if (SendTokenOnce(PS, TEXT("p2_ack_logout"), Now))
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 acked_peer1_logout_relevance_safe"));
					EnterStage(EStage::P1R2_ReacquirePeer1AndPrepareCheckpoint, Now);
				}
				return;
			}

			case EStage::P1R2_ReacquirePeer1AndPrepareCheckpoint:
			{
				// Move Role 2 to its own distinct safe checkpoint (holding Spear) while waiting to reacquire Peer 1.
				const bool bAtSpot = MoveToward(PC, Char, SafeCheckpoint2, 35.f);
				if (!HasToken(PS, TEXT("p1_relogged"))) return;

				// Freshly match/reacquire Peer 1 on re-entry without assuming the pre-logout proxy survived.
				ACalyxCharacter* Peer1 = FindRemotePawnByDisplayName(World, &Char, Player1Name);
				if (!Peer1)
				{
					Peer1 = FindRemotePawnByLook(World, &Char, MakeLook1());
				}
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile) || !Peer1->Profile->HasBegunPlay()) return;

				const ACalyxPlayerState* Peer1PS = Peer1->GetPlayerState<ACalyxPlayerState>();
				const FCalOutfit& O = Peer1->Profile->Worn();
				if (!O.bActive || !(O.Look == MakeLook1()) || O.Head != VisorDesign || O.Gloves != BullDesign || O.Back != MantleDesign
					|| Peer1->Weapon != ECalyxWeapon::Bow
					|| !Peer1PS || Peer1PS->GetGuestDisplayName() != Player1Name)
				{
					return;
				}
				if (!AssertAppearance(*Peer1, O, VisorDesign, true, true, TEXT("Role2->Peer1 after reacquisition"))) return;
				if (!AssertRemotePrivacy(Peer1, TEXT("Role2->Peer1 after reacquisition"))) return;
				if (!bAtSpot || !IsGroundedAndSettled(Char)) return;

				Peer1Pawn = Peer1;
				UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=1 role=2 reacquired_peer1_after_relogin"));
				EnterStage(EStage::P1R2_FinishPhase1, Now);
				return;
			}

			case EStage::P1R2_FinishPhase1:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p2_phase1_done"), Now)) return;
					bSent = true;
				}
				// Wait for server echo so the UDP packet is guaranteed flushed under -PktLag before exit.
				if (HasToken(PS, TEXT("p2_phase1_done")))
				{
					Finish(true, TEXT("slot_lock+dup_name_collision+preview_isolation+visor_seen+distinct_gear+relevance_safe_relogin+checkpoint+privacy"));
				}
				return;

			default:
				break;
			}
		}

		// =====================================================================
		// Phase 2 — Role 1 (Persisted Slot 1 + Live Wardrobe & Hide-Visor Exercise)
		// =====================================================================

		void TickPhase2Role1(UWorld* World, ACalyxCharacter& Char, ACalyxPlayerState& PS, UCalyxProfileComponent& Profile, double Now)
		{
			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;

			switch (Stage)
			{
			case EStage::P2R1_OpenPersistedSlot1:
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
					const FCalProgress& Prog = Profile.Progress();
					const FCalItemRow* VisorRow = FindFirstItemOfKind(Prog, ECalItem::ForgeVisor);
					const FCalItemRow* BullRow = FindFirstItemOfKind(Prog, ECalItem::BullGauntlets);
					const FCalItemRow* MantleRow = FindFirstItemOfKind(Prog, ECalItem::HoundMantle);
					if (Prog.Name != Player1Name
						|| !(Prog.Look == MakeLook1())
						|| Prog.XP <= 0
						|| Prog.Shards <= 0
						|| Prog.Salvage < 7
						|| (Prog.SpearXP <= 0 && Prog.BowXP <= 0)
						|| !VisorRow || VisorRow->Equipped != ECalSlot::Head
						|| !BullRow || BullRow->Equipped != ECalSlot::Gloves
						|| !MantleRow || MantleRow->Equipped != ECalSlot::Back
						|| !HasAnySocketedCoil(Prog))
					{
						Finish(false, FString::Printf(
							TEXT("Persisted Slot 1 data incomplete after restart (Name='%s' XP=%d Shards=%d Salvage=%d Rev=%d Visor=%d Socketed=%d)"),
							*Prog.Name, Prog.XP, Prog.Shards, Prog.Salvage, Prog.Revision,
							(VisorRow && VisorRow->Equipped == ECalSlot::Head) ? 1 : 0,
							HasAnySocketedCoil(Prog) ? 1 : 0));
						return;
					}
					ForgeVisorId = VisorRow->Id;
					BullGauntletsId = BullRow->Id;
					HoundMantleId = MantleRow->Id;
					EnterStage(EStage::P2R1_EnterPersistedSlot1, Now);
				}
				return;

			case EStage::P2R1_EnterPersistedSlot1:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player1Name)
				{
					const FCalOutfit& W = Profile.Worn();
					const float DistToCp = FVector::Dist2D(Char.GetActorLocation(), SafeCheckpoint1);
					// The autonomous pawn can receive its owner state before the first
					// movement correction. Verify the same position after both streams arrive.
					if (DistToCp > 90.f && Now - StageEnteredTime < 2.0) return;
					const int32 Hp = Char.Hunt ? Char.Hunt->Hp : 0;
					const float Stamina = Char.Combat ? Char.Combat->Stamina01() * CalyxCombatConstants::MaxStamina : -1.f;
					if (!Profile.AllowsPlay() || !W.bActive || !(W.Look == MakeLook1())
						|| W.Head != VisorDesign || W.Gloves != BullDesign || W.Back != MantleDesign
						|| Char.Weapon != ECalyxWeapon::Bow
						|| (Char.Hunt && Char.Hunt->Salvage != Profile.Progress().Salvage)
						|| Hp < 1 || Hp > UHuntPlayerComponent::MaxHp
						|| Stamina < 0.f || Stamina > CalyxCombatConstants::MaxStamina + 0.5f
						|| DistToCp > 90.f)
					{
						Finish(false, FString::Printf(
							TEXT("Persisted Slot 1 Playing state mismatch (worn=[%s] weapon=%d hp=%d stam=%.1f distToCp=%.1f)"),
							*DescribeOutfit(W), static_cast<int32>(Char.Weapon), Hp, Stamina, DistToCp));
						return;
					}
					if (!AssertAppearance(Char, W, VisorDesign, true, true, TEXT("Role 1 persisted after restart"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 1 after server restart"))) return;
					EnterStage(EStage::P2R1_WaitPeer2Persisted, Now);
				}
				return;

			case EStage::P2R1_WaitPeer2Persisted:
			{
				ACalyxCharacter* Peer2 = FindRemotePawnByLook(World, &Char, MakeLook2());
				if (!Peer2 || !Peer2->Profile->HasBegunPlay()) return;
				const ACalyxPlayerState* Peer2PS = Peer2->GetPlayerState<ACalyxPlayerState>();
				if (!Peer2PS || Peer2PS->GetGuestDisplayName() != Player2Name) return;
				if (!(Peer2->Profile->Worn() == ExpectedEquipped2) || Peer2->Weapon != ECalyxWeapon::Spear) return;
				if (!AssertAppearance(*Peer2, ExpectedEquipped2, 0, true, false, TEXT("Role1->Peer2 persisted"))) return;
				if (!AssertRemotePrivacy(Peer2, TEXT("Role1->Peer2 persisted"))) return;
				if (!HasToken(PS, TEXT("p2_p2_ready"))) return;
				Peer2Pawn = Peer2;
				if (SendTokenOnce(PS, TEXT("p1_p2_base_ready"), Now))
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=2 ready_for_late_observer"));
					// In grouped mode, spawn Role 3 ONLY now as a true late independent loopback connection.
					if (bGrouped && !RequestHuntClientGroupExtra(2))
					{
						Finish(false, TEXT("RequestHuntClientGroupExtra(2) failed to schedule late observer Role 3"));
						return;
					}
					EnterStage(EStage::P2R1_WaitLateObserverSynced, Now);
				}
				return;
			}

			case EStage::P2R1_WaitLateObserverSynced:
			{
				if (!HasToken(PS, TEXT("p3_late_synced"))) return;
				ACalyxCharacter* Peer3 = FindRemotePawnByLook(World, &Char, MakeLook3());
				if (!Peer3) return;
				if (!AssertRemotePrivacy(Peer3, TEXT("Role1->Peer3 late observer"))) return;
				Peer3Pawn = Peer3;
				EnterStage(EStage::P2R1_UnequipBullGauntlets, Now);
				return;
			}

			case EStage::P2R1_UnequipBullGauntlets:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(BullGauntletsId, false);
					return;
				}
				if (!Profile.Busy() && Profile.Progress().Revision > PriorRevision)
				{
					if (Profile.Worn().Gloves != 0 || Profile.Worn().Head != VisorDesign)
					{
						Finish(false, FString::Printf(TEXT("Unequip BullGauntlets left Gloves=%u Head=%u"),
							Profile.Worn().Gloves, Profile.Worn().Head));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), VisorDesign, false, true, TEXT("Role 1 after unequip gloves"))) return;
					EnterStage(EStage::P2R1_WaitLateObserverSawUnequip, Now);
				}
				return;

			case EStage::P2R1_WaitLateObserverSawUnequip:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p1_unequipped_gloves"), Now)) return;
					bSent = true;
				}
				if (HasToken(PS, TEXT("p3_saw_unequip")))
				{
					EnterStage(EStage::P2R1_ReequipBullGauntlets, Now);
				}
				return;

			case EStage::P2R1_ReequipBullGauntlets:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					bSent = true;
					Profile.ServerEquip(BullGauntletsId, true);
					return;
				}
				if (!Profile.Busy() && Profile.Progress().Revision > PriorRevision)
				{
					if (Profile.Worn().Gloves != BullDesign || Profile.Worn().Head != VisorDesign)
					{
						Finish(false, FString::Printf(TEXT("Re-equip BullGauntlets left Gloves=%u Head=%u"),
							Profile.Worn().Gloves, Profile.Worn().Head));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), VisorDesign, true, true, TEXT("Role 1 after re-equip gloves"))) return;
					EnterStage(EStage::P2R1_ToggleHideHelmetAndSwapWeapon, Now);
				}
				return;

			case EStage::P2R1_ToggleHideHelmetAndSwapWeapon:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					PriorRevision = Profile.Progress().Revision;
					PreHideHelmetSpearStats = Profile.Stats(false);
					PreHideHelmetBowStats = Profile.Stats(true);
					FCalLook UpdatedLook = Profile.Progress().Look;
					UpdatedLook.bHideHelmet = true;
					bSent = true;
					Profile.ServerStyle(UpdatedLook);
					// Persisted Bow from Phase 1 -> swap live to Spear so Late Observer witnesses weapon swap.
					if (Char.Weapon != ECalyxWeapon::Spear)
					{
						Char.SwapWeapon();
					}
					return;
				}
				if (!Profile.Busy()
					&& Profile.Progress().Revision > PriorRevision
					&& Profile.Worn().Look.bHideHelmet
					&& Char.Weapon == ECalyxWeapon::Spear)
				{
					const FCalItemRow* WornHead = CalyxGear::Worn(Profile.Progress(), ECalSlot::Head);
					if (Profile.Worn().Head != 0 || !WornHead || WornHead->Kind != ECalItem::ForgeVisor)
					{
						Finish(false, FString::Printf(
							TEXT("bHideHelmet=true must set Worn().Head=0 while keeping ForgeVisor equipped (worn.Head=%u equippedKind=%u)"),
							Profile.Worn().Head, WornHead ? static_cast<uint32>(WornHead->Kind) : 0u));
						return;
					}
					if (!StatsNearlyEqual(Profile.Stats(false), PreHideHelmetSpearStats)
						|| !StatsNearlyEqual(Profile.Stats(true), PreHideHelmetBowStats))
					{
						Finish(false, TEXT("bHideHelmet=true altered equipped ForgeVisor stats"));
						return;
					}
					if (!AssertAppearance(Char, Profile.Worn(), 0, true, true, TEXT("Role 1 after hiding ForgeVisor"))) return;
					EnterStage(EStage::P2R1_WaitWardrobeFinished, Now);
				}
				return;

			case EStage::P2R1_WaitWardrobeFinished:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p1_wardrobe_updated"), Now)) return;
					bSent = true;
				}
				if (HasToken(PS, TEXT("p3_wardrobe_ok")))
				{
					Finish(true, TEXT("persisted_slot1+visor_worn_vs_hidden+checkpoint_vitals_weapon+late_observer_wardrobe_swap"));
				}
				return;

			default:
				break;
			}
		}

		// =====================================================================
		// Phase 2 — Role 2 (Persisted Slot 2 + Observer)
		// =====================================================================

		void TickPhase2Role2(UWorld* World, ACalyxCharacter& Char, ACalyxPlayerState& PS, UCalyxProfileComponent& Profile, double Now)
		{
			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;

			switch (Stage)
			{
			case EStage::P2R2_OpenPersistedSlot2:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(2);
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Create)
				{
					Finish(false, TEXT("Slot 2 opened in Create instead of Ready after server restart (persistence lost)"));
					return;
				}
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					const FCalProgress& Prog = Profile.Progress();
					const FCalItemRow* HeadRow = CalyxGear::Worn(Prog, ECalSlot::Head);
					const FCalItemRow* GlovesRow = CalyxGear::Worn(Prog, ECalSlot::Gloves);
					const FCalItemRow* BackRow = CalyxGear::Worn(Prog, ECalSlot::Back);
					if (Prog.Name != Player2Name
						|| !(Prog.Look == MakeLook2())
						|| Prog.Shards != 0
						|| Prog.Items.Num() != StarterItemCount
						|| !HeadRow || HeadRow->Kind != ECalItem::ReedCrown
						|| !GlovesRow || GlovesRow->Kind != ECalItem::CopperGuards
						|| !BackRow || BackRow->Kind != ECalItem::ReedCharm)
					{
						Finish(false, FString::Printf(TEXT("Persisted Slot 2 data mismatch (Name='%s' Shards=%d Items=%d/%d)"),
							*Prog.Name, Prog.Shards, Prog.Items.Num(), StarterItemCount));
						return;
					}
					EnterStage(EStage::P2R2_EnterPersistedSlot2, Now);
				}
				return;

			case EStage::P2R2_EnterPersistedSlot2:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player2Name)
				{
					const float DistToCp = FVector::Dist2D(Char.GetActorLocation(), SafeCheckpoint2);
					// The autonomous pawn can receive its owner state before the first
					// movement correction. Verify the same position after both streams arrive.
					if (DistToCp > 90.f && Now - StageEnteredTime < 2.0) return;
					const int32 Hp = Char.Hunt ? Char.Hunt->Hp : 0;
					const float Stamina = Char.Combat ? Char.Combat->Stamina01() * CalyxCombatConstants::MaxStamina : -1.f;
					if (!Profile.AllowsPlay()
						|| !(Profile.Worn() == ExpectedEquipped2)
						|| Char.Weapon != ECalyxWeapon::Spear
						|| Hp < 1 || Hp > UHuntPlayerComponent::MaxHp
						|| Stamina < 0.f || Stamina > CalyxCombatConstants::MaxStamina + 0.5f
						|| DistToCp > 90.f)
					{
						Finish(false, FString::Printf(
							TEXT("Persisted Slot 2 Playing state mismatch (worn=[%s] weapon=%d hp=%d stam=%.1f distToCp=%.1f)"),
							*DescribeOutfit(Profile.Worn()), static_cast<int32>(Char.Weapon), Hp, Stamina, DistToCp));
						return;
					}
					if (!AssertAppearance(Char, ExpectedEquipped2, 0, true, false, TEXT("Role 2 persisted after restart"))) return;
					if (!AssertOwnStats(Profile, TEXT("Role 2 after server restart"))) return;
					EnterStage(EStage::P2R2_WaitPeer1Persisted, Now);
				}
				return;

			case EStage::P2R2_WaitPeer1Persisted:
			{
				ACalyxCharacter* Peer1 = FindRemotePawnByLook(World, &Char, MakeLook1());
				if (!Peer1 || !Peer1->Profile->HasBegunPlay()) return;
				const ACalyxPlayerState* Peer1PS = Peer1->GetPlayerState<ACalyxPlayerState>();
				const FCalOutfit& O = Peer1->Profile->Worn();
				if (!Peer1PS || Peer1PS->GetGuestDisplayName() != Player1Name) return;
				if (!O.bActive || O.Head != VisorDesign || O.Look.bHideHelmet || O.Gloves != BullDesign || O.Back != MantleDesign
					|| Peer1->Weapon != ECalyxWeapon::Bow)
				{
					return;
				}
				if (!AssertAppearance(*Peer1, O, VisorDesign, true, true, TEXT("Role2->Peer1 persisted"))) return;
				if (!AssertRemotePrivacy(Peer1, TEXT("Role2->Peer1 persisted"))) return;
				Peer1Pawn = Peer1;
				if (SendTokenOnce(PS, TEXT("p2_p2_ready"), Now))
				{
					EnterStage(EStage::P2R2_WaitLateObserverJoined, Now);
				}
				return;
			}

			case EStage::P2R2_WaitLateObserverJoined:
			{
				if (!HasToken(PS, TEXT("p3_late_synced"))) return;
				ACalyxCharacter* Peer3 = FindRemotePawnByLook(World, &Char, MakeLook3());
				if (!Peer3 || !Peer3->Profile->HasBegunPlay()) return;
				if (!(Peer3->Profile->Worn() == ExpectedStarter3)) return;
				if (!AssertAppearance(*Peer3, ExpectedStarter3, 0, false, false, TEXT("Role2->Peer3 late observer"))) return;
				if (!AssertRemotePrivacy(Peer3, TEXT("Role2->Peer3 late observer"))) return;
				Peer3Pawn = Peer3;
				EnterStage(EStage::P2R2_WaitWardrobeFinished, Now);
				return;
			}

			case EStage::P2R2_WaitWardrobeFinished:
			{
				if (!HasToken(PS, TEXT("p3_wardrobe_ok"))) return;
				ACalyxCharacter* Peer1 = Peer1Pawn.Get();
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile)) return;
				const FCalOutfit& O1 = Peer1->Profile->Worn();
				if (!O1.Look.bHideHelmet
					|| O1.Head != 0
					|| O1.Gloves != BullDesign
					|| O1.Back != MantleDesign
					|| Peer1->Weapon != ECalyxWeapon::Spear)
				{
					Finish(false, FString::Printf(TEXT("Role 2 did not observe Peer 1 final hidden-visor wardrobe/weapon state [%s]"),
						*DescribeOutfit(O1)));
					return;
				}
				if (!AssertAppearance(*Peer1, O1, 0, true, true, TEXT("Role2->Peer1 final hidden visor"))) return;
				if (!AssertRemotePrivacy(Peer1, TEXT("Role2->Peer1 final"))) return;
				Finish(true, TEXT("persisted_slot2+distinct_gear+checkpoint_vitals_weapon+observed_late_observer_visor_toggle+privacy"));
				return;
			}

			default:
				break;
			}
		}

		// =====================================================================
		// Phase 2 — Role 3 (Late Observer, Slot 3: Lyra Reed)
		// =====================================================================

		void TickPhase2Role3(ACalyxController& PC, UWorld* World, ACalyxCharacter& Char, ACalyxPlayerState& PS, UCalyxProfileComponent& Profile, double Now)
		{
			const uint8 VisorDesign = CalyxGear::Info(ECalItem::ForgeVisor).Design;
			const uint8 BullDesign = CalyxGear::Info(ECalItem::BullGauntlets).Design;
			const uint8 MantleDesign = CalyxGear::Info(ECalItem::HoundMantle).Design;

			switch (Stage)
			{
			case EStage::P2R3_OpenSlot3:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerOpen(3);
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Create && Profile.LocalSlot() == 3)
				{
					EnterStage(EStage::P2R3_CreateProfile, Now);
				}
				return;

			case EStage::P2R3_CreateProfile:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerCreate(Player3Name, MakeLook3());
					return;
				}
				if (Profile.Busy()) return;
				if (Profile.Step() == ECalProfileStep::Ready)
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=2 role=3 create_transition=Ready"));
					EnterStage(EStage::P2R3_EnterIfReady, Now);
					return;
				}
				if (Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player3Name)
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=2 role=3 create_transition=Playing"));
					EnterStage(EStage::P2R3_VerifyPersistedPeers, Now);
				}
				return;

			case EStage::P2R3_EnterIfReady:
				if (!bSent)
				{
					if (Profile.Busy()) return;
					bSent = true;
					Profile.ServerEnter();
					return;
				}
				if (!Profile.Busy() && Profile.Step() == ECalProfileStep::Playing && PS.GetGuestDisplayName() == Player3Name)
				{
					EnterStage(EStage::P2R3_VerifyPersistedPeers, Now);
				}
				return;

			case EStage::P2R3_VerifyPersistedPeers:
			{
				if (!Profile.AllowsPlay() || !(Profile.Worn() == ExpectedStarter3) || !AssertOwnStats(Profile, TEXT("Role 3 starter")))
				{
					return;
				}
				ACalyxCharacter* Peer1 = FindRemotePawnByDisplayName(World, &Char, Player1Name);
				ACalyxCharacter* Peer2 = FindRemotePawnByDisplayName(World, &Char, Player2Name);
				if (!Peer1 || !Peer2 || !Peer1->Profile->HasBegunPlay() || !Peer2->Profile->HasBegunPlay()) return;
				const FCalOutfit& O1 = Peer1->Profile->Worn();
				const FCalOutfit& O2 = Peer2->Profile->Worn();
				if (!O1.bActive || !(O1.Look == MakeLook1())
					|| O1.Head != VisorDesign || O1.Look.bHideHelmet
					|| O1.Gloves != BullDesign || O1.Back != MantleDesign
					|| Peer1->Weapon != ECalyxWeapon::Bow)
				{
					return;
				}
				if (!O2.bActive || !(O2 == ExpectedEquipped2) || Peer2->Weapon != ECalyxWeapon::Spear)
				{
					return;
				}
				if (!AssertRemotePrivacy(Peer1, TEXT("LateObserver->Peer1 initial"))
					|| !AssertRemotePrivacy(Peer2, TEXT("LateObserver->Peer2 initial")))
				{
					return;
				}
				// Verify real USeekerAppearanceComponent on BOTH persisted peers:
				// Peer 1 shows worn ForgeVisor (Head=2), BullGauntlets, HoundMantle;
				// Peer 2 shows distinct CopperGuards + ReedCharm with ReedCrown hidden via bHideHelmet (Head=0).
				if (!AssertAppearance(*Peer1, O1, VisorDesign, true, true, TEXT("LateObserver->Peer1 worn ForgeVisor"))
					|| !AssertAppearance(*Peer2, O2, 0, true, false, TEXT("LateObserver->Peer2 distinct hidden headgear")))
				{
					return;
				}
				if (IsRenderClient() && IsValid(Peer1->Outfit) && Peer1->Outfit->HasBegunPlay()
					&& IsValid(Peer2->Outfit) && Peer2->Outfit->HasBegunPlay())
				{
					if (!HasVisibleWardrobeMesh(*Peer1, TEXT("SKM_ForgeVisor"))
						|| !HasVisibleWardrobeMesh(*Peer1, TEXT("SKM_BullGauntlets")))
					{
						Finish(false, TEXT("Rendered late observer missing SKM_ForgeVisor or SKM_BullGauntlets on Peer 1"));
						return;
					}
					if (HasVisibleWardrobeMesh(*Peer2, TEXT("SKM_ReedCrown"))
						|| HasVisibleWardrobeMesh(*Peer2, TEXT("SKM_ForgeVisor"))
						|| !HasVisibleWardrobeMesh(*Peer2, TEXT("SKM_SpoolGuards"))
						|| !HasVisibleWardrobeMesh(*Peer2, TEXT("SKM_ReedCharm")))
					{
						Finish(false, TEXT("Rendered late observer Peer 2 distinct gear / hidden headgear mesh mismatch"));
						return;
					}
				}
				Peer1Pawn = Peer1;
				Peer2Pawn = Peer2;
				if (SendTokenOnce(PS, TEXT("p3_late_synced"), Now))
				{
					UE_LOG(LogCalyx, Display,
						TEXT("PROFILECHECK MILESTONE phase=2 role=3 late_observer_verified_both_peers peer1Head=%u peer2Head=%u peer1Mantle=%d"),
						Peer1->Outfit->ShownHead(), Peer2->Outfit->ShownHead(), Peer1->Outfit->IsMantleEquipped() ? 1 : 0);
					EnterStage(EStage::P2R3_WaitPeer1Unequip, Now);
				}
				return;
			}

			case EStage::P2R3_WaitPeer1Unequip:
			{
				if (!HasToken(PS, TEXT("p1_unequipped_gloves"))) return;
				ACalyxCharacter* Peer1 = Peer1Pawn.Get();
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile)) return;
				const FCalOutfit& O1 = Peer1->Profile->Worn();
				if (O1.Gloves != 0 || O1.Head != VisorDesign) return;
				if (!AssertAppearance(*Peer1, O1, VisorDesign, false, true, TEXT("LateObserver->Peer1 unequip gloves"))) return;
				if (IsRenderClient() && IsValid(Peer1->Outfit) && Peer1->Outfit->HasBegunPlay())
				{
					if (HasVisibleWardrobeMesh(*Peer1, TEXT("SKM_BullGauntlets"))
						|| !HasVisibleWardrobeMesh(*Peer1, TEXT("SKM_ForgeVisor")))
					{
						Finish(false, TEXT("Rendered late observer Peer 1 gloves unequip / visor intact mesh mismatch"));
						return;
					}
				}
				if (SendTokenOnce(PS, TEXT("p3_saw_unequip"), Now))
				{
					UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK MILESTONE phase=2 role=3 saw_live_unequip"));
					EnterStage(EStage::P2R3_WaitPeer1WardrobeUpdate, Now);
				}
				return;
			}

			case EStage::P2R3_WaitPeer1WardrobeUpdate:
			{
				if (!HasToken(PS, TEXT("p1_wardrobe_updated"))) return;
				ACalyxCharacter* Peer1 = Peer1Pawn.Get();
				if (!IsValid(Peer1) || !IsValid(Peer1->Profile)) return;
				const FCalOutfit& O1 = Peer1->Profile->Worn();
				if (!O1.bActive || O1.Gloves != BullDesign || O1.Back != MantleDesign
					|| !O1.Look.bHideHelmet || O1.Head != 0 || Peer1->Weapon != ECalyxWeapon::Spear)
				{
					return;
				}
				// Verify real USeekerAppearanceComponent transitioned Peer 1 from worn ForgeVisor (2) -> hidden via flag (0).
				if (!AssertAppearance(*Peer1, O1, 0, true, true, TEXT("LateObserver->Peer1 ForgeVisor hidden via flag")))
				{
					return;
				}
				if (IsRenderClient() && IsValid(Peer1->Outfit) && Peer1->Outfit->HasBegunPlay())
				{
					if (HasVisibleWardrobeMesh(*Peer1, TEXT("SKM_ForgeVisor"))
						|| !HasVisibleWardrobeMesh(*Peer1, TEXT("SKM_BullGauntlets")))
					{
						Finish(false, TEXT("Rendered late observer still showed SKM_ForgeVisor after bHideHelmet=true or missed SKM_BullGauntlets"));
						return;
					}
				}
				if (!AssertRemotePrivacy(Peer1, TEXT("LateObserver->Peer1 final"))
					|| !AssertRemotePrivacy(Peer2Pawn.Get(), TEXT("LateObserver->Peer2 final")))
				{
					return;
				}
				UE_LOG(LogCalyx, Display,
					TEXT("PROFILECHECK MILESTONE phase=2 role=3 saw_visor_hidden_via_flag peer1Head=%u hideHelm=%d"),
					Peer1->Outfit->ShownHead(), O1.Look.bHideHelmet ? 1 : 0);
				if (IsRenderClient() && !ShotsDir.IsEmpty())
				{
					EnterStage(EStage::P2R3_CaptureShotIfRendered, Now);
				}
				else
				{
					EnterStage(EStage::P2R3_Finish, Now);
				}
				return;
			}

			case EStage::P2R3_CaptureShotIfRendered:
			{
				if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
				{
					return;
				}
				if (ACalyxCharacter* Peer1 = Peer1Pawn.Get(); IsValid(Peer1))
				{
					const FVector AimTarget = Peer1->GetActorLocation() + FVector(0.f, 0.f, 40.f);
					FRotator LookRot = (AimTarget - (Char.GetActorLocation() + FVector(0.f, 0.f, 65.f))).Rotation();
					LookRot.Roll = 0.f;
					PC.SetControlRotation(LookRot);
				}
				if (!bShotRequested)
				{
					if (ShotReadyAt <= 0.0)
					{
						ShotReadyAt = Now + 0.6;
						return;
					}
					if (Now < ShotReadyAt) return;
					const FString ShotPath = ShotsDir / TEXT("wardrobe_late_observer.png");
					FScreenshotRequest::RequestScreenshot(ShotPath, true, false);
					bShotRequested = true;
					return;
				}
				if (!FScreenshotRequest::IsScreenshotRequested())
				{
					EnterStage(EStage::P2R3_Finish, Now);
				}
				return;
			}

			case EStage::P2R3_Finish:
				if (!bSent)
				{
					if (!SendTokenOnce(PS, TEXT("p3_wardrobe_ok"), Now)) return;
					bSent = true;
				}
				// Wait for server echo so peers receive p3_wardrobe_ok under -PktLag before Role 3 disconnects.
				if (HasToken(PS, TEXT("p3_wardrobe_ok")))
				{
					Finish(true, TEXT("late_observer_persisted_peers+visor_worn_vs_hidden+distinct_gear+outfit_component+weapon_swap+privacy"));
				}
				return;

			default:
				break;
			}
		}
	};

	struct FClientCoordinator
	{
		TMap<int32, FClientRunner> Runners; // Isolated per-role/per-world runners
		TSet<int32> PassedRoles;
		bool bAnyFailed = false;
		bool bExitRequested = false;

		FClientRunner& GetOrCreateRunner(int32 Role, UWorld* World, bool bGrouped)
		{
			FClientRunner& Runner = Runners.FindOrAdd(Role);
			if (Runner.Role == 0)
			{
				Runner.Role = Role;
				Runner.bGrouped = bGrouped;
				Runner.BoundWorld = World;
			}
			return Runner;
		}
	};

	FClientCoordinator& ClientCoordinator()
	{
		static FClientCoordinator Coord;
		return Coord;
	}

	void NotifyRoleFinished(int32 Phase, int32 Role, bool bPassed, bool bGrouped)
	{
		FClientCoordinator& Coord = ClientCoordinator();
		if (!bGrouped)
		{
			Coord.bExitRequested = true;
			FPlatformMisc::RequestExit(false);
			return;
		}

		if (!bPassed)
		{
			Coord.bAnyFailed = true;
			if (!Coord.bExitRequested)
			{
				Coord.bExitRequested = true;
				FPlatformMisc::RequestExit(false);
			}
			return;
		}

		Coord.PassedRoles.Add(Role);
		const int32 ExpectedCount = (Phase == 2) ? 3 : 2;
		bool bAllPassed = !Coord.bAnyFailed;
		for (int32 R = 1; R <= ExpectedCount; ++R)
		{
			if (!Coord.PassedRoles.Contains(R))
			{
				bAllPassed = false;
				break;
			}
		}
		if (bAllPassed && !Coord.bExitRequested)
		{
			Coord.bExitRequested = true;
			UE_LOG(LogCalyx, Display, TEXT("PROFILECHECK GROUP PASS phase=%d roles=%d"), Phase, ExpectedCount);
			FPlatformMisc::RequestExit(false);
		}
	}
}

bool IsServerEnabled()
{
	return ParseServerPhase() > 0;
}

bool IsClientEnabled()
{
	return ParseClientRole() > 0 || IsGroupedClientMode();
}

void TickServer(UWorld* World, float Dt)
{
	(void)Dt;
	const int32 Phase = ParseServerPhase();
	if (Phase <= 0 || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	FServerRunner& Runner = ServerRunner();
	if (!Runner.bInitialized || Runner.World.Get() != World || Runner.Phase != Phase)
	{
		Runner.Reset(World, Phase);
	}
	Runner.Tick(World);
}

void TickClient(ACalyxController& PC, float Dt)
{
	if (!IsClientEnabled())
	{
		return;
	}

	const bool bGrouped = IsGroupedClientMode();
	UWorld* World = PC.GetWorld();
	if (!World)
	{
		return;
	}

	if (bGrouped)
	{
		// Main client world initializes and pumps HuntClientGroup; guest worlds fast-out inside TickHuntClientGroup.
		TickHuntClientGroup(&PC, Dt);
		if (ClientCoordinator().bExitRequested)
		{
			return;
		}
		const int32 GuestIndex = GetHuntGuestClientIndex(World);
		const int32 Role = GuestIndex + 1; // 0 (main) -> Role 1, 1 -> Role 2, 2 -> Role 3 (late join)
		if (Role < 1 || Role > 3)
		{
			return;
		}
		ClientCoordinator().GetOrCreateRunner(Role, World, true).Tick(PC);
		return;
	}

	const int32 Role = ParseClientRole();
	if (Role < 1 || Role > 3)
	{
		return;
	}
	ClientCoordinator().GetOrCreateRunner(Role, World, false).Tick(PC);
}

} // namespace CalyxProfileCheck

#endif // WITH_EDITOR
