#include "CalyxThreat.h"
#include "BellowBull.h"
#include "BellowBullRules.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatStats.h"
#include "CalyxMachineData.h"
#include "CalyxRescue.h"
#include "CalyxRoleRules.h"
#include "CalyxSocial.h"
#include "HuntPlayerComponent.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"

namespace
{
	// Authority-only registries keep RecordHealing O(engaged enemies) with zero global TActorIterator scans.
	TArray<TWeakObjectPtr<ABellowBull>> GAuthorityBulls;
	TArray<TWeakObjectPtr<AReachMachine>> GAuthorityReachMachines;
	TArray<TWeakObjectPtr<AScrapHound>> GAuthorityHounds;

	template <typename TActor>
	void PruneRegistry(TArray<TWeakObjectPtr<TActor>>& Registry)
	{
		for (int32 Idx = Registry.Num() - 1; Idx >= 0; --Idx)
		{
			if (!Registry[Idx].IsValid())
			{
				Registry.RemoveAtSwap(Idx, 1, EAllowShrinking::No);
			}
		}
	}

	double GetWorldSyncedTime(const UWorld* World)
	{
		if (!World)
		{
			return 0.0;
		}
		if (const AGameStateBase* GS = World->GetGameState())
		{
			return GS->GetServerWorldTimeSeconds();
		}
		return static_cast<double>(World->GetTimeSeconds());
	}

	bool IsActiveHealingParticipant(const ACalyxCharacter* Char)
	{
		if (!IsValid(Char) || Char->IsActorBeingDestroyed() || Char->IsHidden())
		{
			return false;
		}
		if (!Char->GetController() || !CalyxCombatStats::AllowsPlay(Char))
		{
			return false;
		}
		if (const ACalyxPlayerState* PS = Char->GetPlayerState<ACalyxPlayerState>())
		{
			if (PS->IsAway() || PS->IsInactive())
			{
				return false;
			}
		}
		if (const UHuntPlayerComponent* Hunt = Char->Hunt.Get(); !Hunt || Hunt->IsDefeated())
		{
			return false;
		}
		return true;
	}

	bool IsCasterAlliedToSeeker(const ACalyxCharacter* Caster, const ACalyxCharacter* Seeker)
	{
		if (!IsValid(Caster) || !IsValid(Seeker))
		{
			return false;
		}
		return Caster == Seeker || CalyxAid::Allied(Caster, Seeker);
	}

	uint32 BuildAlliedSeatMask(
		const ACalyxCharacter* Caster,
		TConstArrayView<TWeakObjectPtr<ACalyxCharacter>> CachedPlayers)
	{
		uint32 Mask = 0u;
		if (!IsValid(Caster))
		{
			return Mask;
		}
		if (Caster->Seat < 32)
		{
			Mask |= (1u << Caster->Seat);
		}

		auto Consider = [&](const ACalyxCharacter* Candidate)
		{
			if (!IsValid(Candidate) || Candidate->IsActorBeingDestroyed() || Candidate->IsHidden())
			{
				return;
			}
			if (Candidate->Seat >= 32 || !CalyxCombatStats::AllowsPlay(Candidate))
			{
				return;
			}
			if (const ACalyxPlayerState* PS = Candidate->GetPlayerState<ACalyxPlayerState>())
			{
				if (PS->IsAway() || PS->IsInactive())
				{
					return;
				}
			}
			if (IsCasterAlliedToSeeker(Caster, Candidate))
			{
				Mask |= (1u << Candidate->Seat);
			}
		};

		if (!CachedPlayers.IsEmpty())
		{
			for (const TWeakObjectPtr<ACalyxCharacter>& WeakChar : CachedPlayers)
			{
				Consider(WeakChar.Get());
			}
			return Mask;
		}

		if (const UWorld* World = Caster->GetWorld())
		{
			if (const AGameStateBase* GS = World->GetGameState(); GS && !GS->PlayerArray.IsEmpty())
			{
				for (const TObjectPtr<APlayerState>& PS : GS->PlayerArray)
				{
					if (const APlayerState* RawPS = PS.Get())
					{
						Consider(Cast<ACalyxCharacter>(RawPS->GetPawn()));
					}
				}
				return Mask;
			}
		}
		return Mask;
	}
}

namespace CalyxThreat
{
	void RegisterBull(ABellowBull& Bull)
	{
		PruneRegistry(GAuthorityBulls);
		GAuthorityBulls.AddUnique(TWeakObjectPtr<ABellowBull>(&Bull));
	}

	void UnregisterBull(ABellowBull& Bull)
	{
		GAuthorityBulls.RemoveSingleSwap(TWeakObjectPtr<ABellowBull>(&Bull), EAllowShrinking::No);
	}

	void RegisterReachMachine(AReachMachine& Machine)
	{
		PruneRegistry(GAuthorityReachMachines);
		GAuthorityReachMachines.AddUnique(TWeakObjectPtr<AReachMachine>(&Machine));
	}

	void UnregisterReachMachine(AReachMachine& Machine)
	{
		GAuthorityReachMachines.RemoveSingleSwap(TWeakObjectPtr<AReachMachine>(&Machine), EAllowShrinking::No);
	}

	void RegisterHound(AScrapHound& Hound)
	{
		PruneRegistry(GAuthorityHounds);
		GAuthorityHounds.AddUnique(TWeakObjectPtr<AScrapHound>(&Hound));
	}

	void UnregisterHound(AScrapHound& Hound)
	{
		GAuthorityHounds.RemoveSingleSwap(TWeakObjectPtr<AScrapHound>(&Hound), EAllowShrinking::No);
	}

	FString ResolveGuestId(const ACalyxCharacter* Player)
	{
		if (!IsValid(Player))
		{
			return FString();
		}
		const FString StableId = Player->HuntGuestId();
		if (!StableId.IsEmpty())
		{
			return StableId;
		}
		return FString::Printf(TEXT("seat:%u"), static_cast<uint32>(Player->Seat));
	}

	bool UpdateThreatCue(FCalyxThreatCueRep& InOutCue, uint8 NewAggroSeat, TConstArrayView<uint16> SortedDesiredRatios)
	{
		bool bChanged = (InOutCue.AggroSeat != NewAggroSeat)
			|| (InOutCue.SeatRatios.Num() != SortedDesiredRatios.Num());

		if (!bChanged)
		{
			for (int32 Idx = 0; Idx < SortedDesiredRatios.Num(); ++Idx)
			{
				const uint16 OldPacked = InOutCue.SeatRatios[Idx];
				const uint16 NewPacked = SortedDesiredRatios[Idx];
				const uint8 OldSeat = static_cast<uint8>(OldPacked >> 8);
				const uint8 NewSeat = static_cast<uint8>(NewPacked >> 8);
				const uint8 OldVal = static_cast<uint8>(OldPacked & 0xFFu);
				const uint8 NewVal = static_cast<uint8>(NewPacked & 0xFFu);
				if (OldSeat != NewSeat)
				{
					bChanged = true;
					break;
				}
				const bool bBoundaryHit = (OldVal != NewVal) && (NewVal == 0u || NewVal == 255u || OldVal == 0u || OldVal == 255u);
				const int32 Delta = FMath::Abs(static_cast<int32>(NewVal) - static_cast<int32>(OldVal));
				if (bBoundaryHit || Delta >= static_cast<int32>(CueRatioDeltaThreshold))
				{
					bChanged = true;
					break;
				}
			}
		}

		if (!bChanged)
		{
			return false;
		}

		InOutCue.AggroSeat = NewAggroSeat;
		InOutCue.SeatRatios.Reset(SortedDesiredRatios.Num());
		InOutCue.SeatRatios.Append(SortedDesiredRatios.GetData(), SortedDesiredRatios.Num());
		return true;
	}

	void RecordHealing(ACalyxCharacter& Healer, ACalyxCharacter& Patient, int32 Restored, ECalAction Action)
	{
		// Real effective HP restored to another allied active fighter on authority only (no overheal or self).
		if (!Healer.HasAuthority() || !Patient.HasAuthority() || &Healer == &Patient || Restored <= 0)
		{
			return;
		}
		UWorld* World = Healer.GetWorld();
		if (!World || World != Patient.GetWorld())
		{
			return;
		}
		if (!IsActiveHealingParticipant(&Healer) || !IsActiveHealingParticipant(&Patient))
		{
			return;
		}
		if (!CalyxAid::Allied(&Healer, &Patient))
		{
			return;
		}

		const FVector HealerLoc = Healer.GetActorLocation();
		const FVector PatientLoc = Patient.GetActorLocation();
		const bool bHealerFoundry = CalyxRescue::IsInFoundry(HealerLoc);
		const bool bPatientFoundry = CalyxRescue::IsInFoundry(PatientLoc);
		if (bHealerFoundry != bPatientFoundry)
		{
			return;
		}

		const FString HealerId = ResolveGuestId(&Healer);
		const FString PatientId = ResolveGuestId(&Patient);
		if (HealerId.IsEmpty() || PatientId.IsEmpty() || HealerId == PatientId)
		{
			return;
		}

		const int32 ClampedRestored = FMath::Clamp(Restored, 1, UHuntPlayerComponent::MaxHp);
		const double Now = GetWorldSyncedTime(World);

		PruneRegistry(GAuthorityBulls);
		PruneRegistry(GAuthorityReachMachines);
		PruneRegistry(GAuthorityHounds);

		TArray<ABellowBull*, TInlineAllocator<4>> EligibleBulls;
		TArray<AReachMachine*, TInlineAllocator<12>> EligibleMachines;
		TArray<AScrapHound*, TInlineAllocator<8>> EligibleHounds;

		if (bHealerFoundry)
		{
			for (const TWeakObjectPtr<ABellowBull>& WeakBull : GAuthorityBulls)
			{
				ABellowBull* Bull = WeakBull.Get();
				if (!IsValid(Bull) || Bull->GetWorld() != World || Bull->IsDead() || !Bull->IsEngaged())
				{
					continue;
				}
				const FVector ArenaCenter = Bull->ArenaCenterLocation();
				if (!BellowBullRules::IsInFoundryYard(HealerLoc, ArenaCenter)
					|| BellowBullRules::IsInArrivalAlcove(HealerLoc, ArenaCenter)
					|| !BellowBullRules::IsInFoundryYard(PatientLoc, ArenaCenter))
				{
					continue;
				}
				if (Bull->HasRecentCombatContribution(PatientId, Now))
				{
					EligibleBulls.Add(Bull);
				}
			}
		}
		else
		{
			for (const TWeakObjectPtr<AReachMachine>& WeakMachine : GAuthorityReachMachines)
			{
				AReachMachine* Machine = WeakMachine.Get();
				if (!IsValid(Machine) || Machine->GetWorld() != World || Machine->IsDead() || !Machine->IsEngaged())
				{
					continue;
				}
				const float MaxDist = CalyxMachines::Get(Machine->Kind()).LeashRadiusCm + 900.f;
				if (FVector::DistSquared2D(HealerLoc, Machine->GetActorLocation()) > FMath::Square(MaxDist))
				{
					continue;
				}
				if (Machine->HasRecentCombatContribution(PatientId, Now))
				{
					EligibleMachines.Add(Machine);
				}
			}

			for (const TWeakObjectPtr<AScrapHound>& WeakHound : GAuthorityHounds)
			{
				AScrapHound* Hound = WeakHound.Get();
				if (!IsValid(Hound) || Hound->GetWorld() != World || Hound->IsDead() || !Hound->IsEngaged())
				{
					continue;
				}
				const float MaxDist = CalyxMachines::Get(ECalMachine::Hound).LeashRadiusCm + 900.f;
				if (FVector::DistSquared2D(HealerLoc, Hound->GetActorLocation()) > FMath::Square(MaxDist))
				{
					continue;
				}
				if (Hound->HasRecentCombatContribution(PatientId, Now))
				{
					EligibleHounds.Add(Hound);
				}
			}
		}

		const int32 TotalEligible = EligibleBulls.Num() + EligibleMachines.Num() + EligibleHounds.Num();
		if (TotalEligible <= 0)
		{
			return;
		}

		const FCalGearStats HealerStats = CalyxCombatStats::StatsFor(&Healer, ECalyxWeapon::Mender);
		const float TotalThreat = ComputeHealingThreat(ClampedRestored, HealerStats.ThreatScale, Action);
		const float SplitThreat = FMath::Max(MinSplitHealThreat, TotalThreat / static_cast<float>(TotalEligible));

		for (ABellowBull* Bull : EligibleBulls)
		{
			Bull->ServerRecordHealingThreat(Healer, Patient, ClampedRestored, SplitThreat, Now);
		}
		for (AReachMachine* Machine : EligibleMachines)
		{
			Machine->ServerRecordHealingThreat(Healer, Patient, ClampedRestored, SplitThreat, Now);
		}
		for (AScrapHound* Hound : EligibleHounds)
		{
			Hound->ServerRecordHealingThreat(Healer, Patient, ClampedRestored, SplitThreat, Now);
		}
	}

	bool ApplyMark(
		TArray<FCalyxMarkRep>& InOutMarks,
		TArray<TWeakObjectPtr<ACalyxCharacter>>& InOutCasters,
		ACalyxCharacter* Caster,
		uint32 Epoch,
		double Now,
		TConstArrayView<TWeakObjectPtr<ACalyxCharacter>> CachedPlayers)
	{
		if (!IsValid(Caster) || Epoch == 0 || !FMath::IsFinite(Now))
		{
			return false;
		}

		// Keep parallel arrays synchronized and prune expired / stale-epoch entries.
		if (InOutCasters.Num() != InOutMarks.Num())
		{
			InOutCasters.SetNum(InOutMarks.Num());
		}
		for (int32 Idx = InOutMarks.Num() - 1; Idx >= 0; --Idx)
		{
			if (!InOutMarks[Idx].IsActive(Epoch, Now))
			{
				InOutMarks.RemoveAtSwap(Idx, 1, EAllowShrinking::No);
				InOutCasters.RemoveAtSwap(Idx, 1, EAllowShrinking::No);
			}
		}

		const uint32 SeatMask = BuildAlliedSeatMask(Caster, CachedPlayers);
		const double NewEndTime = Now + static_cast<double>(CalyxWeapons::Mender().Mark.DurationSec);

		// Refresh in-place if the same caster or an allied party member already holds a mark.
		for (int32 Idx = 0; Idx < InOutMarks.Num(); ++Idx)
		{
			const ACalyxCharacter* ExistingCaster = InOutCasters[Idx].Get();
			const bool bSameGroup = IsValid(ExistingCaster)
				? IsCasterAlliedToSeeker(ExistingCaster, Caster)
				: InOutMarks[Idx].MatchesSeat(Caster->Seat);
			if (bSameGroup)
			{
				InOutMarks[Idx].Epoch = Epoch;
				InOutMarks[Idx].SeatMask = SeatMask;
				InOutMarks[Idx].EndTime = NewEndTime;
				InOutCasters[Idx] = Caster;
				return true;
			}
		}

		if (InOutMarks.Num() >= MaxActiveMarks)
		{
			int32 OldestIdx = 0;
			double EarliestEnd = InOutMarks[0].EndTime;
			for (int32 Idx = 1; Idx < InOutMarks.Num(); ++Idx)
			{
				if (InOutMarks[Idx].EndTime < EarliestEnd)
				{
					EarliestEnd = InOutMarks[Idx].EndTime;
					OldestIdx = Idx;
				}
			}
			InOutMarks[OldestIdx] = FCalyxMarkRep{ Epoch, SeatMask, NewEndTime };
			InOutCasters[OldestIdx] = Caster;
			return true;
		}

		InOutMarks.Add(FCalyxMarkRep{ Epoch, SeatMask, NewEndTime });
		InOutCasters.Add(Caster);
		return true;
	}

	bool IsMarkedFor(
		const TArray<FCalyxMarkRep>& Marks,
		const TArray<TWeakObjectPtr<ACalyxCharacter>>& Casters,
		bool bAuthority,
		const ACalyxCharacter* Seeker,
		uint32 Epoch,
		double Now)
	{
		return GetMarkRemainingSec(Marks, Casters, bAuthority, Seeker, Epoch, Now) > 0.f;
	}

	float GetMarkRemainingSec(
		const TArray<FCalyxMarkRep>& Marks,
		const TArray<TWeakObjectPtr<ACalyxCharacter>>& Casters,
		bool bAuthority,
		const ACalyxCharacter* Seeker,
		uint32 Epoch,
		double Now)
	{
		if (Marks.IsEmpty() || !IsValid(Seeker) || Seeker->IsActorBeingDestroyed() || Seeker->IsHidden() || !CalyxCombatStats::AllowsPlay(Seeker))
		{
			return 0.f;
		}
		if (const ACalyxPlayerState* PS = Seeker->GetPlayerState<ACalyxPlayerState>())
		{
			if (PS->IsAway() || PS->IsInactive())
			{
				return 0.f;
			}
		}

		float BestRemaining = 0.f;
		for (int32 Idx = 0; Idx < Marks.Num(); ++Idx)
		{
			const FCalyxMarkRep& Mark = Marks[Idx];
			if (!Mark.IsActive(Epoch, Now))
			{
				continue;
			}

			bool bEligible = false;
			if (bAuthority && Casters.IsValidIndex(Idx))
			{
				if (const ACalyxCharacter* Caster = Casters[Idx].Get(); IsValid(Caster) && !Caster->IsActorBeingDestroyed())
				{
					bEligible = IsCasterAlliedToSeeker(Caster, Seeker);
				}
				else
				{
					bEligible = Mark.MatchesSeat(Seeker->Seat);
				}
			}
			else
			{
				bEligible = Mark.MatchesSeat(Seeker->Seat);
			}

			if (bEligible)
			{
				BestRemaining = FMath::Max(BestRemaining, static_cast<float>(Mark.EndTime - Now));
			}
		}
		return BestRemaining;
	}

	void ClearMarks(TArray<FCalyxMarkRep>& InOutMarks, TArray<TWeakObjectPtr<ACalyxCharacter>>& InOutCasters)
	{
		InOutMarks.Reset();
		InOutCasters.Reset();
	}
}
