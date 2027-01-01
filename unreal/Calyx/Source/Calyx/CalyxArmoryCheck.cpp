#include "CalyxArmoryCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxWeaponKind.h"
#include "CalyxWorld.h"
#include "WeaverWorkshop.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace CalyxArmoryCheck
{
namespace
{
	constexpr int32 ProfileSlot = 1;
	constexpr double StartupTimeoutSec = 45.0;
	constexpr double StageTimeoutSec = 18.0;
	constexpr double TotalTimeoutSec = 95.0;
	constexpr double StageAtCampDelaySec = 0.55;
	constexpr double NoOpSettleSec = 0.50;
	constexpr int32 MaxTestIdLength = 48;

	constexpr const TCHAR* ExpectedName = TEXT("Kestrel Vale");
	constexpr int32 ExpectedSeedSpearXP = 140;
	constexpr int32 ExpectedSeedBowXP = 90;
	constexpr int32 TargetMaulXP = 120;   // CalyxGear::MasteryXP(2) -> unlocks slot 3
	constexpr int32 TargetMenderXP = 65;  // Mastery 1 with non-zero XP

	// Minimal 9-step Eulerian tour visiting all 10 unordered pairs across the 5 weapons
	// starting from (Spear, Bow):
	//   0: {Spear, Bow}   (initial)
	//   1: {Maul, Bow}    Set(Maul, Primary)   -> issues Maul (+ socket FocusCoil on Maul)
	//   2: {Maul, Pulse}  Set(Pulse, Secondary)-> issues Pulse
	//   3: {Mender, Pulse}Set(Mender, Primary) -> issues Mender
	//   4: {Mender, Spear}Set(Spear, Secondary)-> reuses Spear + FocusCoil
	//   5: {Pulse, Spear} Set(Pulse, Primary)  -> reuses Pulse
	//   6: {Pulse, Bow}   Set(Bow, Secondary)  -> reuses Bow + TearCoil
	//   7: {Mender, Bow}  Set(Mender, Primary) -> reuses Mender
	//   8: {Mender, Maul} Set(Maul, Secondary) -> reuses Maul + FocusCoil
	//   9: {Spear, Maul}  Set(Spear, Primary)  -> reuses Spear + FocusCoil
	struct FPairStep
	{
		ECalyxWeapon RequestWeapon;
		bool bSecondary;
		ECalyxWeapon ExpectPrimary;
		ECalyxWeapon ExpectSecondary;
		ECalyxWeapon ExpectHeld;
		bool bSocketMaulAfter;
	};

	constexpr FPairStep AllPairSteps[] =
	{
		{ ECalyxWeapon::Maul,   false, ECalyxWeapon::Maul,   ECalyxWeapon::Bow,    ECalyxWeapon::Maul,   true  },
		{ ECalyxWeapon::Pulse,  true,  ECalyxWeapon::Maul,   ECalyxWeapon::Pulse,  ECalyxWeapon::Maul,   false },
		{ ECalyxWeapon::Mender, false, ECalyxWeapon::Mender, ECalyxWeapon::Pulse,  ECalyxWeapon::Mender, false },
		{ ECalyxWeapon::Spear,  true,  ECalyxWeapon::Mender, ECalyxWeapon::Spear,  ECalyxWeapon::Mender, false },
		{ ECalyxWeapon::Pulse,  false, ECalyxWeapon::Pulse,  ECalyxWeapon::Spear,  ECalyxWeapon::Pulse,  false },
		{ ECalyxWeapon::Bow,    true,  ECalyxWeapon::Pulse,  ECalyxWeapon::Bow,    ECalyxWeapon::Pulse,  false },
		{ ECalyxWeapon::Mender, false, ECalyxWeapon::Mender, ECalyxWeapon::Bow,    ECalyxWeapon::Mender, false },
		{ ECalyxWeapon::Maul,   true,  ECalyxWeapon::Mender, ECalyxWeapon::Maul,   ECalyxWeapon::Mender, false },
		{ ECalyxWeapon::Spear,  false, ECalyxWeapon::Spear,  ECalyxWeapon::Maul,   ECalyxWeapon::Spear,  false },
	};

	bool IsValidTestId(const FString& Id)
	{
		if (Id.IsEmpty() || Id.Len() > MaxTestIdLength)
		{
			return false;
		}
		auto IsAlphaNum = [](TCHAR Ch)
		{
			return (Ch >= TEXT('a') && Ch <= TEXT('z'))
				|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
				|| (Ch >= TEXT('0') && Ch <= TEXT('9'));
		};
		if (!IsAlphaNum(Id[0]))
		{
			return false;
		}
		for (const TCHAR Ch : Id)
		{
			if (!IsAlphaNum(Ch) && Ch != TEXT('_') && Ch != TEXT('-'))
			{
				return false;
			}
		}
		return true;
	}

	int32 ParsePhase()
	{
		const TCHAR* CmdLine = FCommandLine::Get();
		int32 Phase = 0;
		if (!FParse::Value(CmdLine, TEXT("CalyxArmoryCheck="), Phase) || (Phase != 1 && Phase != 2))
		{
			return 0;
		}
		if (!FParse::Param(CmdLine, TEXT("CalyxProfiles")) || !FParse::Param(CmdLine, TEXT("CalyxLocalGuests")))
		{
			return 0;
		}
		FString TestId;
		if (!FParse::Value(CmdLine, TEXT("CalyxProfileTest="), TestId))
		{
			return 0;
		}
		TestId.TrimStartAndEndInline();
		return IsValidTestId(TestId) ? Phase : 0;
	}

	int32 CountItemKind(const FCalProgress& State, ECalItem Kind)
	{
		int32 Count = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == Kind)
			{
				++Count;
			}
		}
		return Count;
	}

	const FCalItemRow* FindItemByKind(const FCalProgress& State, ECalItem Kind)
	{
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == Kind)
			{
				return &Row;
			}
		}
		return nullptr;
	}

	bool HasSingleCoil(const FCalItemRow* Row, ECalItem ExpectedCoil)
	{
		return Row != nullptr && Row->Coils.Num() == 1 && Row->Coils[0] == ExpectedCoil;
	}

	FString GuidStr(const FGuid& Id)
	{
		return Id.IsValid() ? Id.ToString(EGuidFormats::DigitsWithHyphensLower) : TEXT("");
	}

	void RecordPairBit(uint32& Mask, ECalyxWeapon A, ECalyxWeapon B)
	{
		const int32 Lo = FMath::Min(static_cast<int32>(A), static_cast<int32>(B));
		const int32 Hi = FMath::Max(static_cast<int32>(A), static_cast<int32>(B));
		if (Lo >= 0 && Hi > Lo && Hi < CalyxRoster::WeaponCount)
		{
			int32 Index = 0;
			for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
			{
				for (int32 j = i + 1; j < CalyxRoster::WeaponCount; ++j)
				{
					if (i == Lo && j == Hi)
					{
						Mask |= (1u << Index);
						return;
					}
					++Index;
				}
			}
		}
	}

	FString FormatSnapshot(int32 Phase, const ACalyxCharacter& Char, const UCalyxProfileComponent& Profile)
	{
		const FCalProgress& P = Profile.Progress();
		const FCalOutfit& O = Profile.Worn();
		auto RowUid = [&P](ECalItem Kind) -> FString
		{
			const FCalItemRow* Row = FindItemByKind(P, Kind);
			return Row ? GuidStr(Row->Id) : TEXT("");
		};
		auto RowCoil = [&P](ECalItem Kind) -> int32
		{
			const FCalItemRow* Row = FindItemByKind(P, Kind);
			return (Row && Row->Coils.Num() > 0) ? static_cast<int32>(Row->Coils[0]) : 0;
		};
		return FString::Printf(
			TEXT("phase=%d rev=%d xp=%d spearXp=%d bowXp=%d maulXp=%d pulseXp=%d menderXp=%d primary=%d secondary=%d weapon=%d bag=%d ")
			TEXT("spearUid=%s bowUid=%s maulUid=%s pulseUid=%s menderUid=%s spearCoil=%d bowCoil=%d maulCoil=%d"),
			Phase, P.Revision, P.XP, P.SpearXP, P.BowXP, P.MaulXP, P.PulseXP, P.MenderXP,
			static_cast<int32>(O.Primary), static_cast<int32>(O.Secondary), static_cast<int32>(Char.Weapon),
			CalyxGear::BagCount(P),
			*RowUid(ECalItem::ArcSpear), *RowUid(ECalItem::HunterBow), *RowUid(ECalItem::ShockMaul),
			*RowUid(ECalItem::PulseStaff), *RowUid(ECalItem::MenderStaff),
			RowCoil(ECalItem::ArcSpear), RowCoil(ECalItem::HunterBow), RowCoil(ECalItem::ShockMaul));
	}

	// ---- Server Coordinator (Phase 1 controlled camp staging + editor-only mastery grant) ----

	struct FServerState
	{
		TWeakObjectPtr<UWorld> BoundWorld;
		double AwayDeniedSeenAt = -1.0;
		bool bStagedAtCamp = false;
		bool bMaulMasterySent = false;
		bool bMenderMasterySent = false;

		void Reset(UWorld* World)
		{
			BoundWorld = World;
			AwayDeniedSeenAt = -1.0;
			bStagedAtCamp = false;
			bMaulMasterySent = false;
			bMenderMasterySent = false;
		}
	};

	FServerState GServer;

	void StagePawnAtLoom(ACalyxCharacter& Char)
	{
		float HalfHeight = 92.0f;
		if (const UCapsuleComponent* Capsule = Char.GetCapsuleComponent())
		{
			HalfHeight = FMath::Max(40.0f, Capsule->GetScaledCapsuleHalfHeight());
		}
		const FVector Target = WeaverLoomPosition() + FVector(0.0, 0.0, static_cast<double>(HalfHeight) + 2.0);
		const FRotator Facing(0.0f, -90.0f, 0.0f);
		Char.TeleportTo(Target, Facing, /*bIsATest=*/false, /*bNoCheck=*/true);
		if (UCharacterMovementComponent* Move = Char.GetCharacterMovement())
		{
			Move->StopMovementImmediately();
			Move->SetMovementMode(MOVE_Walking);
		}
		Char.ForceNetUpdate();
		UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 server_staged_at_loom pos=[%.1f,%.1f,%.1f]"),
			Target.X, Target.Y, Target.Z);
	}

	// ---- Single-Client Roundtrip Driver ----

	enum class EStage : uint8
	{
		WaitChoose,
		WaitReady,
		WaitPlaying,
		// Phase 1 stages
		P1_WaitAwayDenied,
		P1_WaitAtCamp,
		P1_RunPairTour,
		P1_WaitPairCommit,
		P1_WaitSocketMaul,
		P1_SwapSlotsHoldingPrimary,
		P1_WaitSwapSlotsHoldingPrimary,
		P1_EquipMenderSecondary,
		P1_WaitEquipMenderSecondary,
		P1_QSwapToSecondary,
		P1_WaitQSwapToSecondary,
		P1_SwapSlotsHoldingSecondary,
		P1_WaitSwapSlotsHoldingSecondary,
		P1_WaitMasteryAndStats,
		P1_WaitNoOpReissue,
		// Phase 2 stages
		P2_VerifyRestoredAndSwapToPrimary,
		P2_WaitSwapToPrimary,
		P2_WaitSwapBackToSecondary,
		// Shared teardown
		WaitSignOut,
		Done,
	};

	struct FClientState
	{
		TWeakObjectPtr<UWorld> BoundWorld;
		int32 Phase = 0;
		EStage Stage = EStage::WaitChoose;
		double StartWall = 0.0;
		double StageWall = 0.0;
		bool bFinished = false;
		bool bSentOpen = false;
		bool bSentEnter = false;
		bool bSentSignOut = false;

		int32 SavedRev = 0;
		int32 SavedBag = 0;
		int32 PairStepIdx = 0;
		uint32 VisitedPairsMask = 0;
		bool bMaulSocketed = false;
		FString PriorNotice;

		FGuid WeaponGuids[CalyxRoster::WeaponCount];
		FGuid LooseCoilId;
		FGuid ChestId;
		FGuid LegsId;
		FString FinalSnapshot;

		void Reset(UWorld* World, int32 InPhase, double Now)
		{
			BoundWorld = World;
			Phase = InPhase;
			Stage = EStage::WaitChoose;
			StartWall = Now;
			StageWall = Now;
			bFinished = false;
			bSentOpen = false;
			bSentEnter = false;
			bSentSignOut = false;
			SavedRev = 0;
			SavedBag = 0;
			PairStepIdx = 0;
			VisitedPairsMask = 0;
			bMaulSocketed = false;
			PriorNotice.Reset();
			for (FGuid& Id : WeaponGuids)
			{
				Id.Invalidate();
			}
			LooseCoilId.Invalidate();
			ChestId.Invalidate();
			LegsId.Invalidate();
			FinalSnapshot.Reset();
		}

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StageWall = Now;
		}

		void Fail(const FString& Reason)
		{
			if (bFinished)
			{
				return;
			}
			const int32 FailedStage = static_cast<int32>(Stage);
			bFinished = true;
			Stage = EStage::Done;
			UE_LOG(LogCalyx, Error, TEXT("ARMORYCHECK FAIL phase=%d stage=%d reason=%s"),
				Phase, FailedStage, *Reason);
			FPlatformMisc::RequestExit(false);
		}

		void Pass(const FString& Summary)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			Stage = EStage::Done;
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK PASS %s"), *Summary);
			FPlatformMisc::RequestExit(false);
		}

		bool CheckWeaponInvariants(const FCalProgress& Prog, const FCalOutfit& Out, FString& OutError)
		{
			if (!Out.bActive || !CalyxRoster::Valid(Out.Primary) || !CalyxRoster::Valid(Out.Secondary) || Out.Primary == Out.Secondary)
			{
				OutError = FString::Printf(TEXT("Invalid public outfit pair active=%d primary=%d secondary=%d"),
					Out.bActive ? 1 : 0, static_cast<int32>(Out.Primary), static_cast<int32>(Out.Secondary));
				return false;
			}
			if (CalyxGear::WeaponAt(Prog, false) != Out.Primary || CalyxGear::WeaponAt(Prog, true) != Out.Secondary)
			{
				OutError = TEXT("Outfit weapon pair diverged from Progress equipped slots");
				return false;
			}

			// Verify armor pieces stayed intact and untouched.
			const FCalItemRow* WornChest = CalyxGear::Worn(Prog, ECalSlot::Chest);
			const FCalItemRow* WornLegs = CalyxGear::Worn(Prog, ECalSlot::Legs);
			if (!WornChest || WornChest->Id != ChestId || !WornLegs || WornLegs->Id != LegsId)
			{
				OutError = TEXT("Armor equipment unexpectedly changed during armory operations");
				return false;
			}

			for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
			{
				const ECalyxWeapon W = static_cast<ECalyxWeapon>(i);
				const ECalItem Kind = CalyxGear::WeaponKind(W);
				const int32 Count = CountItemKind(Prog, Kind);
				if (Count > 1)
				{
					OutError = FString::Printf(TEXT("Duplicate bound weapon detected for %s (count=%d)"),
						CalyxRoster::Label(W), Count);
					return false;
				}
				const FCalItemRow* Row = FindItemByKind(Prog, Kind);
				if (WeaponGuids[i].IsValid())
				{
					if (!Row || Row->Id != WeaponGuids[i])
					{
						OutError = FString::Printf(TEXT("Weapon GUID changed or lost for %s (expected=%s got=%s)"),
							CalyxRoster::Label(W), *GuidStr(WeaponGuids[i]), Row ? *GuidStr(Row->Id) : TEXT("none"));
						return false;
					}
				}
				else if (Row)
				{
					WeaponGuids[i] = Row->Id;
				}
			}

			if (!HasSingleCoil(FindItemByKind(Prog, ECalItem::ArcSpear), ECalItem::FocusCoil))
			{
				OutError = TEXT("Arc-Spear lost its Focus Coil");
				return false;
			}
			if (!HasSingleCoil(FindItemByKind(Prog, ECalItem::HunterBow), ECalItem::TearCoil))
			{
				OutError = TEXT("Hunter Bow lost its Tear Coil");
				return false;
			}
			if (bMaulSocketed && !HasSingleCoil(FindItemByKind(Prog, ECalItem::ShockMaul), ECalItem::FocusCoil))
			{
				OutError = TEXT("Shock-Maul lost its Focus Coil");
				return false;
			}
			return true;
		}
	};

	FClientState GClient;
} // namespace

bool IsServerEnabled()
{
	return IsRunningDedicatedServer() && ParsePhase() != 0;
}

bool IsClientEnabled()
{
	return !IsRunningDedicatedServer() && ParsePhase() != 0;
}

void TickServer(UWorld* World, float /*Dt*/)
{
	if (!IsServerEnabled() || !World || World->GetNetMode() != NM_DedicatedServer)
	{
		return;
	}
	const int32 Phase = ParsePhase();
	if (Phase != 1)
	{
		return;
	}
	if (GServer.BoundWorld.Get() != World)
	{
		GServer.Reset(World);
	}

	const double Now = FPlatformTime::Seconds();
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Char = *It;
		if (!IsValid(Char) || !Char->Profile || !Char->Profile->Playing() || Char->Profile->LocalSlot() != ProfileSlot)
		{
			continue;
		}

		UCalyxProfileComponent& Profile = *Char->Profile;

		// 1. After the client's away-from-camp armory RPC is rejected, stage the Seeker at WeaverLoomPosition().
		if (!GServer.bStagedAtCamp)
		{
			if (!Profile.AtCamp() && !Profile.Notice().IsEmpty()
				&& (Profile.Notice().Contains(TEXT("camp"), ESearchCase::IgnoreCase)
					|| Profile.Notice().Contains(TEXT("armory"), ESearchCase::IgnoreCase)))
			{
				if (GServer.AwayDeniedSeenAt < 0.0)
				{
					GServer.AwayDeniedSeenAt = Now;
				}
				else if (Now - GServer.AwayDeniedSeenAt >= StageAtCampDelaySec)
				{
					GServer.bStagedAtCamp = true;
					StagePawnAtLoom(*Char);
				}
			}
			return;
		}

		// 2. Once the client reaches the final pair (Primary=Mender, Secondary=Maul with coil) holding Secondary (Maul),
		//    apply editor-only mastery progression for Maul (Lv 2) and Mender (65 XP) without any new RPC.
		if (Profile.Busy())
		{
			return;
		}
		const FCalProgress& Prog = Profile.Progress();
		const FCalOutfit& Out = Profile.Worn();
		const bool bAtFinalPair = Out.bActive
			&& Out.Primary == ECalyxWeapon::Mender
			&& Out.Secondary == ECalyxWeapon::Maul
			&& Char->Weapon == ECalyxWeapon::Maul
			&& HasSingleCoil(FindItemByKind(Prog, ECalItem::ShockMaul), ECalItem::FocusCoil);
		if (!bAtFinalPair)
		{
			return;
		}

		if (!GServer.bMaulMasterySent && Prog.MaulXP < TargetMaulXP)
		{
			if (Profile.ServerSetMasteryForTest(ECalyxWeapon::Maul, TargetMaulXP))
			{
				GServer.bMaulMasterySent = true;
				UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 server_set_maul_mastery xp=%d"), TargetMaulXP);
			}
			return;
		}
		if (GServer.bMaulMasterySent && !GServer.bMenderMasterySent && Prog.MaulXP == TargetMaulXP && Prog.MenderXP < TargetMenderXP)
		{
			if (Profile.ServerSetMasteryForTest(ECalyxWeapon::Mender, TargetMenderXP))
			{
				GServer.bMenderMasterySent = true;
				UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 server_set_mender_mastery xp=%d"), TargetMenderXP);
			}
			return;
		}
		return;
	}
}

void TickClient(ACalyxController& PC, float /*Dt*/)
{
	const int32 Phase = ParsePhase();
	if (Phase == 0 || !PC.IsLocalController())
	{
		return;
	}
	UWorld* World = PC.GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (GClient.BoundWorld.Get() != World)
	{
		GClient.Reset(World, Phase, Now);
		UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK START phase=%d"), Phase);
	}
	if (GClient.bFinished)
	{
		return;
	}
	ACalyxCharacter* Char = Cast<ACalyxCharacter>(PC.GetPawn());
	if (!IsValid(Char) || !Char->Profile)
	{
		if (Now - GClient.StageWall > StartupTimeoutSec)
		{
			GClient.Fail(FString::Printf(TEXT("Timed out waiting for pawn/profile after %.1fs"), StartupTimeoutSec));
		}
		return;
	}
	UCalyxProfileComponent& Profile = *Char->Profile;

	if (Now - GClient.StartWall > TotalTimeoutSec)
	{
		GClient.Fail(FString::Printf(TEXT("Timed out after %.1fs (notice='%s')"), TotalTimeoutSec, *Profile.Notice()));
		return;
	}
	const double Limit = (GClient.Stage == EStage::WaitChoose) ? StartupTimeoutSec : StageTimeoutSec;
	if (Now - GClient.StageWall > Limit)
	{
		GClient.Fail(FString::Printf(TEXT("Stage %d timed out after %.1fs (notice='%s')"),
			static_cast<int32>(GClient.Stage), Limit, *Profile.Notice()));
		return;
	}

	switch (GClient.Stage)
	{
	case EStage::WaitChoose:
		if (!Profile.Enabled())
		{
			return;
		}
		if (Profile.Step() == ECalProfileStep::Failed)
		{
			GClient.Fail(FString::Printf(TEXT("Profile failed on boot: '%s'"), *Profile.Notice()));
			return;
		}
		if (Profile.Step() == ECalProfileStep::Choose && !Profile.Busy() && !GClient.bSentOpen)
		{
			GClient.bSentOpen = true;
			Profile.ServerOpen(ProfileSlot);
			GClient.EnterStage(EStage::WaitReady, Now);
		}
		return;

	case EStage::WaitReady:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Step() == ECalProfileStep::Failed || Profile.Step() == ECalProfileStep::Create)
		{
			GClient.Fail(FString::Printf(TEXT("Expected migrated Slot 1 Ready, got step=%d notice='%s'"),
				static_cast<int32>(Profile.Step()), *Profile.Notice()));
			return;
		}
		if (Profile.Step() != ECalProfileStep::Ready)
		{
			return;
		}
		{
			const FCalProgress& P = Profile.Progress();
			const FCalOutfit& O = Profile.Worn();
			if (P.Name != ExpectedName)
			{
				GClient.Fail(FString::Printf(TEXT("Unexpected Seeker name '%s'"), *P.Name));
				return;
			}
			const FCalItemRow* ChestRow = CalyxGear::Worn(P, ECalSlot::Chest);
			const FCalItemRow* LegsRow = CalyxGear::Worn(P, ECalSlot::Legs);
			if (!ChestRow || !LegsRow)
			{
				GClient.Fail(TEXT("Missing seeded armor rows on Ready"));
				return;
			}
			GClient.ChestId = ChestRow->Id;
			GClient.LegsId = LegsRow->Id;

			if (Phase == 1)
			{
				if (P.SpearXP != ExpectedSeedSpearXP || P.BowXP != ExpectedSeedBowXP
					|| P.MaulXP != 0 || P.PulseXP != 0 || P.MenderXP != 0)
				{
					GClient.Fail(FString::Printf(TEXT("Migrated v1 mastery mismatch: spear=%d bow=%d maul=%d pulse=%d mender=%d"),
						P.SpearXP, P.BowXP, P.MaulXP, P.PulseXP, P.MenderXP));
					return;
				}
				if (O.Primary != ECalyxWeapon::Spear || O.Secondary != ECalyxWeapon::Bow)
				{
					GClient.Fail(TEXT("Migrated v1 character did not start with Spear/Bow"));
					return;
				}
				const FCalItemRow* LooseCoil = P.Items.FindByPredicate([](const FCalItemRow& Row)
				{
					return Row.Kind == ECalItem::FocusCoil && Row.Equipped == ECalSlot::None;
				});
				if (!LooseCoil)
				{
					GClient.Fail(TEXT("Seeded bag Focus Coil missing after v1 -> v2 migration"));
					return;
				}
				GClient.LooseCoilId = LooseCoil->Id;
				RecordPairBit(GClient.VisitedPairsMask, O.Primary, O.Secondary);
			}
			else
			{
				if (P.SpearXP != ExpectedSeedSpearXP || P.BowXP != ExpectedSeedBowXP
					|| P.MaulXP != TargetMaulXP || P.PulseXP != 0 || P.MenderXP != TargetMenderXP)
				{
					GClient.Fail(FString::Printf(TEXT("Phase 2 persisted mastery mismatch: spear=%d bow=%d maul=%d pulse=%d mender=%d"),
						P.SpearXP, P.BowXP, P.MaulXP, P.PulseXP, P.MenderXP));
					return;
				}
				if (O.Primary != ECalyxWeapon::Mender || O.Secondary != ECalyxWeapon::Maul)
				{
					GClient.Fail(FString::Printf(TEXT("Phase 2 persisted pair mismatch: primary=%d secondary=%d"),
						static_cast<int32>(O.Primary), static_cast<int32>(O.Secondary)));
					return;
				}
				GClient.bMaulSocketed = true;
				for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
				{
					if (CountItemKind(P, CalyxGear::WeaponKind(static_cast<ECalyxWeapon>(i))) != 1)
					{
						GClient.Fail(FString::Printf(TEXT("Phase 2 expected exactly 1 copy of weapon %d"), i));
						return;
					}
				}
			}

			FString InvErr;
			if (!GClient.CheckWeaponInvariants(P, O, InvErr))
			{
				GClient.Fail(InvErr);
				return;
			}
			if (!GClient.bSentEnter)
			{
				GClient.bSentEnter = true;
				Profile.ServerEnter();
				GClient.EnterStage(EStage::WaitPlaying, Now);
			}
		}
		return;

	case EStage::WaitPlaying:
		if (Profile.Busy() || !Profile.Playing())
		{
			return;
		}
		if (Phase == 1)
		{
			if (Char->Weapon != ECalyxWeapon::Spear)
			{
				GClient.Fail(FString::Printf(TEXT("Phase 1 expected active Spear on enter, got %d"), static_cast<int32>(Char->Weapon)));
				return;
			}
			if (Profile.AtCamp())
			{
				GClient.Fail(TEXT("Phase 1 spawned unexpectedly inside camp range; cannot test away-from-camp denial"));
				return;
			}
			if (!Profile.AllowsSkill(ECalyxWeapon::Spear, 3) || Profile.AllowsSkill(ECalyxWeapon::Bow, 3)
				|| Profile.AllowsSkill(ECalyxWeapon::Maul, 3) || Profile.AllowsSkill(ECalyxWeapon::Pulse, 3)
				|| Profile.AllowsSkill(ECalyxWeapon::Mender, 3))
			{
				GClient.Fail(TEXT("Phase 1 migrated skill unlock state mismatch"));
				return;
			}
			GClient.SavedRev = Profile.Progress().Revision;
			// Request armory swap while away from camp to prove standard server denial.
			Profile.ServerSetWeaponSlot(ECalyxWeapon::Maul, false);
			GClient.EnterStage(EStage::P1_WaitAwayDenied, Now);
		}
		else
		{
			if (Char->Weapon != ECalyxWeapon::Maul)
			{
				GClient.Fail(FString::Printf(TEXT("Phase 2 did not restore active Secondary slot (expected Maul=2, got %d)"),
					static_cast<int32>(Char->Weapon)));
				return;
			}
			if (!Profile.AllowsSkill(ECalyxWeapon::Maul, 3) || Profile.AllowsSkill(ECalyxWeapon::Mender, 3)
				|| !Profile.AllowsSkill(ECalyxWeapon::Spear, 3) || Profile.AllowsSkill(ECalyxWeapon::Bow, 3)
				|| Profile.AllowsSkill(ECalyxWeapon::Pulse, 3))
			{
				GClient.Fail(TEXT("Phase 2 persisted AllowsSkill state mismatch"));
				return;
			}
			const FCalGearStats MaulStats = Profile.Stats(ECalyxWeapon::Maul);
			if (MaulStats.WeakScale < 1.14f)
			{
				GClient.Fail(FString::Printf(TEXT("Phase 2 Maul Focus Coil bonus missing (WeakScale=%.3f)"), MaulStats.WeakScale));
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=2 restored_secondary_maul weakScale=%.3f"), MaulStats.WeakScale);
			GClient.EnterStage(EStage::P2_VerifyRestoredAndSwapToPrimary, Now);
		}
		return;

	// ---- Phase 1 Stages ----

	case EStage::P1_WaitAwayDenied:
		if (Profile.Busy() || Profile.Notice().IsEmpty())
		{
			return;
		}
		if (!Profile.Notice().Contains(TEXT("camp"), ESearchCase::IgnoreCase)
			&& !Profile.Notice().Contains(TEXT("armory"), ESearchCase::IgnoreCase))
		{
			GClient.Fail(FString::Printf(TEXT("Unexpected away-from-camp notice: '%s'"), *Profile.Notice()));
			return;
		}
		if (Profile.Progress().Revision != GClient.SavedRev
			|| Profile.Worn().Primary != ECalyxWeapon::Spear
			|| Profile.Worn().Secondary != ECalyxWeapon::Bow
			|| Char->Weapon != ECalyxWeapon::Spear
			|| CountItemKind(Profile.Progress(), ECalItem::ShockMaul) != 0)
		{
			GClient.Fail(TEXT("Away-from-camp armory denial mutated state or issued a weapon"));
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 denied_away_from_camp notice='%s'"), *Profile.Notice());
		GClient.EnterStage(EStage::P1_WaitAtCamp, Now);
		return;

	case EStage::P1_WaitAtCamp:
		if (!Profile.AtCamp())
		{
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 at_camp_loom"));
		GClient.PairStepIdx = 0;
		GClient.EnterStage(EStage::P1_RunPairTour, Now);
		return;

	case EStage::P1_RunPairTour:
		if (Profile.Busy())
		{
			return;
		}
		if (GClient.PairStepIdx >= UE_ARRAY_COUNT(AllPairSteps))
		{
			if (GClient.VisitedPairsMask != ((1u << 10) - 1u))
			{
				GClient.Fail(FString::Printf(TEXT("Expected all 10 unordered pairs visited, mask=0x%X"), GClient.VisitedPairsMask));
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 all_10_pairs_verified"));
			GClient.EnterStage(EStage::P1_SwapSlotsHoldingPrimary, Now);
			return;
		}
		{
			const FPairStep& Step = AllPairSteps[GClient.PairStepIdx];
			GClient.SavedRev = Profile.Progress().Revision;
			GClient.PriorNotice = Profile.Notice();
			Profile.ServerSetWeaponSlot(Step.RequestWeapon, Step.bSecondary);
			GClient.EnterStage(EStage::P1_WaitPairCommit, Now);
		}
		return;

	case EStage::P1_WaitPairCommit:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Progress().Revision == GClient.SavedRev)
		{
			if (!Profile.Notice().IsEmpty() && Profile.Notice() != GClient.PriorNotice)
			{
				GClient.Fail(FString::Printf(TEXT("Pair step %d rejected: '%s'"), GClient.PairStepIdx, *Profile.Notice()));
			}
			return;
		}
		{
			const FPairStep& Step = AllPairSteps[GClient.PairStepIdx];
			if (Profile.Worn().Primary != Step.ExpectPrimary || Profile.Worn().Secondary != Step.ExpectSecondary
				|| Char->Weapon != Step.ExpectHeld)
			{
				return;
			}
			FString InvErr;
			if (!GClient.CheckWeaponInvariants(Profile.Progress(), Profile.Worn(), InvErr))
			{
				GClient.Fail(FString::Printf(TEXT("Pair step %d invariant failed: %s"), GClient.PairStepIdx, *InvErr));
				return;
			}
			RecordPairBit(GClient.VisitedPairsMask, Step.ExpectPrimary, Step.ExpectSecondary);

			if (Step.bSocketMaulAfter)
			{
				const FGuid MaulId = GClient.WeaponGuids[static_cast<int32>(ECalyxWeapon::Maul)];
				if (!MaulId.IsValid() || !GClient.LooseCoilId.IsValid())
				{
					GClient.Fail(TEXT("Missing Maul or Focus Coil GUID for socketing"));
					return;
				}
				GClient.SavedRev = Profile.Progress().Revision;
				Profile.ServerSocket(MaulId, GClient.LooseCoilId);
				GClient.EnterStage(EStage::P1_WaitSocketMaul, Now);
				return;
			}

			++GClient.PairStepIdx;
			GClient.EnterStage(EStage::P1_RunPairTour, Now);
		}
		return;

	case EStage::P1_WaitSocketMaul:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Progress().Revision == GClient.SavedRev)
		{
			if (!Profile.Notice().IsEmpty())
			{
				GClient.Fail(FString::Printf(TEXT("ServerSocket on Shock-Maul failed: '%s'"), *Profile.Notice()));
			}
			return;
		}
		if (!HasSingleCoil(FindItemByKind(Profile.Progress(), ECalItem::ShockMaul), ECalItem::FocusCoil))
		{
			GClient.Fail(TEXT("Focus Coil not present on Shock-Maul after ServerSocket"));
			return;
		}
		GClient.bMaulSocketed = true;
		UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 socketed_maul_coil weakScale=%.3f"),
			Profile.Stats(ECalyxWeapon::Maul).WeakScale);
		++GClient.PairStepIdx;
		GClient.EnterStage(EStage::P1_RunPairTour, Now);
		return;

	case EStage::P1_SwapSlotsHoldingPrimary:
		// Currently (Primary=Spear, Secondary=Maul), holding Primary (Spear).
		// Request Secondary's Maul for Primary -> slots swap to (Maul, Spear), active Primary slot moves to Maul.
		GClient.SavedRev = Profile.Progress().Revision;
		GClient.SavedBag = CalyxGear::BagCount(Profile.Progress());
		Profile.ServerSetWeaponSlot(ECalyxWeapon::Maul, false);
		GClient.EnterStage(EStage::P1_WaitSwapSlotsHoldingPrimary, Now);
		return;

	case EStage::P1_WaitSwapSlotsHoldingPrimary:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Progress().Revision == GClient.SavedRev)
		{
			if (!Profile.Notice().IsEmpty())
			{
				GClient.Fail(FString::Printf(TEXT("Primary<->Secondary swap (holding Primary) failed: '%s'"), *Profile.Notice()));
			}
			return;
		}
		if (Profile.Worn().Primary != ECalyxWeapon::Maul || Profile.Worn().Secondary != ECalyxWeapon::Spear
			|| Char->Weapon != ECalyxWeapon::Maul)
		{
			return;
		}
		{
			if (CalyxGear::BagCount(Profile.Progress()) != GClient.SavedBag)
			{
				GClient.Fail(TEXT("Primary<->Secondary slot swap changed bag count"));
				return;
			}
			FString InvErr;
			if (!GClient.CheckWeaponInvariants(Profile.Progress(), Profile.Worn(), InvErr))
			{
				GClient.Fail(InvErr);
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 swapped_slots_holding_primary"));
			GClient.EnterStage(EStage::P1_EquipMenderSecondary, Now);
		}
		return;

	case EStage::P1_EquipMenderSecondary:
		GClient.SavedRev = Profile.Progress().Revision;
		Profile.ServerSetWeaponSlot(ECalyxWeapon::Mender, true);
		GClient.EnterStage(EStage::P1_WaitEquipMenderSecondary, Now);
		return;

	case EStage::P1_WaitEquipMenderSecondary:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Progress().Revision == GClient.SavedRev)
		{
			if (!Profile.Notice().IsEmpty())
			{
				GClient.Fail(FString::Printf(TEXT("Equipping Mender in Secondary failed: '%s'"), *Profile.Notice()));
			}
			return;
		}
		if (Profile.Worn().Primary != ECalyxWeapon::Maul || Profile.Worn().Secondary != ECalyxWeapon::Mender
			|| Char->Weapon != ECalyxWeapon::Maul)
		{
			return;
		}
		GClient.EnterStage(EStage::P1_QSwapToSecondary, Now);
		return;

	case EStage::P1_QSwapToSecondary:
		if (Char->Combat && Char->Combat->IsSwapping())
		{
			return;
		}
		Char->SwapWeapon();
		GClient.EnterStage(EStage::P1_WaitQSwapToSecondary, Now);
		return;

	case EStage::P1_WaitQSwapToSecondary:
		if (Char->Weapon != ECalyxWeapon::Mender || (Char->Combat && Char->Combat->IsSwapping()))
		{
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 q_swapped_to_secondary_mender"));
		GClient.EnterStage(EStage::P1_SwapSlotsHoldingSecondary, Now);
		return;

	case EStage::P1_SwapSlotsHoldingSecondary:
		// Currently (Primary=Maul, Secondary=Mender), holding Secondary (Mender).
		// Request Primary's Maul for Secondary -> slots swap to (Mender, Maul), active Secondary slot moves to Maul!
		GClient.SavedRev = Profile.Progress().Revision;
		GClient.SavedBag = CalyxGear::BagCount(Profile.Progress());
		Profile.ServerSetWeaponSlot(ECalyxWeapon::Maul, true);
		GClient.EnterStage(EStage::P1_WaitSwapSlotsHoldingSecondary, Now);
		return;

	case EStage::P1_WaitSwapSlotsHoldingSecondary:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Progress().Revision == GClient.SavedRev)
		{
			if (!Profile.Notice().IsEmpty())
			{
				GClient.Fail(FString::Printf(TEXT("Primary<->Secondary swap (holding Secondary) failed: '%s'"), *Profile.Notice()));
			}
			return;
		}
		if (Profile.Worn().Primary != ECalyxWeapon::Mender || Profile.Worn().Secondary != ECalyxWeapon::Maul
			|| Char->Weapon != ECalyxWeapon::Maul)
		{
			return;
		}
		{
			if (CalyxGear::BagCount(Profile.Progress()) != GClient.SavedBag)
			{
				GClient.Fail(TEXT("Secondary slot swap changed bag count"));
				return;
			}
			FString InvErr;
			if (!GClient.CheckWeaponInvariants(Profile.Progress(), Profile.Worn(), InvErr))
			{
				GClient.Fail(InvErr);
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK MILESTONE phase=1 swapped_slots_holding_secondary"));
			GClient.EnterStage(EStage::P1_WaitMasteryAndStats, Now);
		}
		return;

	case EStage::P1_WaitMasteryAndStats:
		if (Profile.Busy())
		{
			return;
		}
		{
			const FCalProgress& P = Profile.Progress();
			if (P.MaulXP != TargetMaulXP || P.MenderXP != TargetMenderXP)
			{
				return;
			}
			if (!Profile.AllowsSkill(ECalyxWeapon::Maul, 3) || Profile.AllowsSkill(ECalyxWeapon::Mender, 3)
				|| !Profile.AllowsSkill(ECalyxWeapon::Spear, 3) || Profile.AllowsSkill(ECalyxWeapon::Bow, 3)
				|| Profile.AllowsSkill(ECalyxWeapon::Pulse, 3))
			{
				GClient.Fail(TEXT("Phase 1 post-mastery AllowsSkill mismatch"));
				return;
			}
			const FCalGearStats MaulStats = Profile.Stats(ECalyxWeapon::Maul);
			if (MaulStats.WeakScale < 1.14f)
			{
				GClient.Fail(FString::Printf(TEXT("Phase 1 Maul Focus Coil stats missing (WeakScale=%.3f)"), MaulStats.WeakScale));
				return;
			}
			// Verify no-op reissue of Maul into Secondary produces zero duplication and zero revision bump.
			GClient.SavedRev = P.Revision;
			Profile.ServerSetWeaponSlot(ECalyxWeapon::Maul, true);
			GClient.EnterStage(EStage::P1_WaitNoOpReissue, Now);
		}
		return;

	case EStage::P1_WaitNoOpReissue:
		if (Profile.Busy() || (Now - GClient.StageWall) < NoOpSettleSec)
		{
			return;
		}
		{
			const FCalProgress& P = Profile.Progress();
			if (P.Revision != GClient.SavedRev || !Profile.Notice().IsEmpty())
			{
				GClient.Fail(FString::Printf(TEXT("No-op reissue altered revision (%d->%d) or set error '%s'"),
					GClient.SavedRev, P.Revision, *Profile.Notice()));
				return;
			}
			for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
			{
				if (CountItemKind(P, CalyxGear::WeaponKind(static_cast<ECalyxWeapon>(i))) != 1)
				{
					GClient.Fail(FString::Printf(TEXT("Expected exactly 1 bound copy for weapon %d at end of Phase 1"), i));
					return;
				}
			}
			FString InvErr;
			if (!GClient.CheckWeaponInvariants(P, Profile.Worn(), InvErr))
			{
				GClient.Fail(InvErr);
				return;
			}
			GClient.FinalSnapshot = FormatSnapshot(1, *Char, Profile);
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK SNAPSHOT %s"), *GClient.FinalSnapshot);
			GClient.bSentSignOut = true;
			Profile.ServerSignOut();
			GClient.EnterStage(EStage::WaitSignOut, Now);
		}
		return;

	// ---- Phase 2 Stages ----

	case EStage::P2_VerifyRestoredAndSwapToPrimary:
		if (Char->Combat && Char->Combat->IsSwapping())
		{
			return;
		}
		Char->SwapWeapon();
		GClient.EnterStage(EStage::P2_WaitSwapToPrimary, Now);
		return;

	case EStage::P2_WaitSwapToPrimary:
		if (Char->Weapon != ECalyxWeapon::Mender || (Char->Combat && Char->Combat->IsSwapping()))
		{
			return;
		}
		Char->SwapWeapon();
		GClient.EnterStage(EStage::P2_WaitSwapBackToSecondary, Now);
		return;

	case EStage::P2_WaitSwapBackToSecondary:
		if (Char->Weapon != ECalyxWeapon::Maul || (Char->Combat && Char->Combat->IsSwapping()))
		{
			return;
		}
		{
			FString InvErr;
			if (!GClient.CheckWeaponInvariants(Profile.Progress(), Profile.Worn(), InvErr))
			{
				GClient.Fail(InvErr);
				return;
			}
			GClient.FinalSnapshot = FormatSnapshot(2, *Char, Profile);
			UE_LOG(LogCalyx, Display, TEXT("ARMORYCHECK SNAPSHOT %s"), *GClient.FinalSnapshot);
			GClient.bSentSignOut = true;
			Profile.ServerSignOut();
			GClient.EnterStage(EStage::WaitSignOut, Now);
		}
		return;

	// ---- Shared Clean Sign-Out ----

	case EStage::WaitSignOut:
		if (Profile.Busy())
		{
			return;
		}
		if (Profile.Step() == ECalProfileStep::Choose)
		{
			GClient.Pass(GClient.FinalSnapshot);
		}
		else if (!Profile.Notice().IsEmpty())
		{
			GClient.Fail(FString::Printf(TEXT("Sign-out failed: '%s'"), *Profile.Notice()));
		}
		return;

	case EStage::Done:
		return;
	}
}
} // namespace CalyxArmoryCheck

#endif // WITH_EDITOR
