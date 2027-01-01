#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponData.h"
#include "CalyxWeaponKind.h"
#include "CalyxThreat.generated.h"

class ABellowBull;
class ACalyxCharacter;
class AReachMachine;
class AScrapHound;

/**
 * Compact replicated threat cue for HUD aggro and threat-ratio displays.
 * - Zero player actor references, zero strings, zero private profile/slot IDs.
 * - Empty when idle/dead (0 bytes); at most 20 uint16 entries in a 20-player fight.
 * - Mutated only on aggro changes, membership changes, or meaningful quantized deltas.
 */
USTRUCT()
struct FCalyxThreatCueRep
{
	GENERATED_BODY()

	static constexpr uint8 NoSeat = 255u;

	/** Seat (0..19) of the player currently targeted by this enemy, or NoSeat (255). */
	UPROPERTY()
	uint8 AggroSeat = NoSeat;

	/** Packed ((uint16)Seat << 8) | QuantizedRatio0_255 for active threat holders (sorted by Seat). */
	UPROPERTY()
	TArray<uint16> SeatRatios;

	void Reset()
	{
		AggroSeat = NoSeat;
		SeatRatios.Reset();
	}

	bool HasAggroSeat(uint8 Seat) const
	{
		return AggroSeat != NoSeat && AggroSeat == Seat;
	}

	float GetSeatRatio(uint8 Seat) const
	{
		for (const uint16 Packed : SeatRatios)
		{
			if (static_cast<uint8>(Packed >> 8) == Seat)
			{
				return static_cast<float>(Packed & 0xFFu) / 255.f;
			}
		}
		return HasAggroSeat(Seat) ? 1.f : 0.f;
	}

	bool operator==(const FCalyxThreatCueRep& Other) const
	{
		return AggroSeat == Other.AggroSeat && SeatRatios == Other.SeatRatios;
	}

	bool operator!=(const FCalyxThreatCueRep& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Compact replicated Hunter's Mark record scoped to one encounter epoch.
 * Uses only a transient seat bitmask + synced server expiry timestamp (no private party/slot IDs).
 */
USTRUCT()
struct FCalyxMarkRep
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 Epoch = 0;

	/** Bitmask (1u << Seat) for caster and allied seats eligible to read this mark. */
	UPROPERTY()
	uint32 SeatMask = 0;

	/** Synced server world time at which this mark expires. */
	UPROPERTY()
	double EndTime = 0.0;

	bool IsActive(uint32 CurrentEpoch, double Now) const
	{
		return Epoch != 0 && Epoch == CurrentEpoch && FMath::IsFinite(Now) && EndTime > 0.0 && Now < EndTime;
	}

	bool MatchesSeat(uint8 Seat) const
	{
		return Seat < 32 && (SeatMask & (1u << Seat)) != 0u;
	}

	bool operator==(const FCalyxMarkRep& Other) const
	{
		return Epoch == Other.Epoch && SeatMask == Other.SeatMask && EndTime == Other.EndTime;
	}

	bool operator!=(const FCalyxMarkRep& Other) const
	{
		return !(*this == Other);
	}
};

namespace CalyxThreat
{
	// ---- Threat & aggro tuning ----
	inline constexpr float ThreatHoldGraceSec = 13.0f;           // covers full 12s guest reconnect hold
	inline constexpr double RecentContributionWindowSec = 15.0;  // patient must have dealt damage recently
	inline constexpr int32 MinHealingCreditHp = 20;              // real effective HP required for support loot credit
	inline constexpr float MinSplitHealThreat = 0.50f;

	inline constexpr float TauntFixateSec = 3.2f;                // reliable forced fixation window
	inline constexpr float TauntLeadMultiplier = 1.10f;          // snap-to-top lead over highest threat
	inline constexpr float TauntLeadFlat = 45.f;
	inline constexpr float TargetHysteresisRatio = 0.10f;        // sustained focus stickiness (10%)

	inline constexpr float GuardBlockThreatPerDmg = 2.2f;        // rewards Vanguard Kinetic Guard blocks
	inline constexpr float GuardBlockThreatMin = 35.f;

	// ---- Role combat reaction tuning ----
	inline constexpr int32 MaxActiveMarks = 4;

	inline constexpr float DefaultCleaveExposeSec = 5.0f;        // armor shred fallback if move table omits ExposedSec
	inline constexpr float TetherBossRootSec = 1.8f;             // boss resists part of charge disruption
	inline constexpr float TetherBossPursuitRootSec = 1.5f;      // boss resists part of pursuit root
	inline constexpr float TetherBossResistCooldownSec = 8.0f;   // boss Tether DR window

	inline constexpr uint8 CueRatioDeltaThreshold = 4u;          // ~1.5% step avoids redundant cue replication

	inline float SanitizeThreatScale(float Scale)
	{
		return (FMath::IsFinite(Scale) && Scale > 0.f) ? FMath::Clamp(Scale, 0.25f, 4.0f) : 1.0f;
	}

	/** Vanguard Arc-Spear moves carry elevated threat multipliers so tanks hold sustained focus. */
	inline float ActionThreatMultiplier(ECalAction Action, bool bEmpowered = false)
	{
		switch (Action)
		{
		case ECalAction::Thrust1:
		case ECalAction::Thrust2:
		case ECalAction::Thrust3:
			return 1.35f;
		case ECalAction::Lunge:
			return 1.65f;
		case ECalAction::Slam:
			return bEmpowered ? 1.75f : 1.45f;
		case ECalAction::Taunt:
			return 1.50f;
		default:
			return 1.0f;
		}
	}

	/** Computes scaled damage threat for an accepted hit (before Taunt snap-to-top). */
	inline float ComputeHitThreat(int32 AppliedDamage, ECalAction Action, bool bEmpowered, float ThreatScale)
	{
		if (AppliedDamage <= 0)
		{
			return 0.f;
		}
		const float Raw = static_cast<float>(AppliedDamage) * ActionThreatMultiplier(Action, bEmpowered);
		return Raw * SanitizeThreatScale(ThreatScale);
	}

	/** Computes sustained threat rewarded when a Vanguard blocks an enemy attack with Kinetic Guard. */
	inline float ComputeGuardBlockThreat(int32 RawIncomingDamage, float ThreatScale)
	{
		if (RawIncomingDamage <= 0)
		{
			return 0.f;
		}
		const float Base = FMath::Max(GuardBlockThreatMin, static_cast<float>(RawIncomingDamage) * GuardBlockThreatPerDmg);
		return Base * SanitizeThreatScale(ThreatScale);
	}

	/** Computes modest healing threat from real effective HP restored (no overheal or self). */
	inline float ComputeHealingThreat(int32 EffectiveRestoredHp, float ThreatScale, ECalAction Action = ECalAction::HealBeam)
	{
		if (EffectiveRestoredHp <= 0)
		{
			return 0.f;
		}
		const FCalMender& Kit = CalyxWeapons::Mender();
		const float Rate = Action == ECalAction::Circle ? Kit.Circle.ThreatPerHeal
			: Action == ECalAction::Purge ? Kit.Purge.ThreatPerHeal : Kit.HealBeam.ThreatPerHeal;
		return static_cast<float>(EffectiveRestoredHp) * Rate * SanitizeThreatScale(ThreatScale);
	}

	/** Applies Hunter's Mark +20% final damage bonus strictly on weakpoint hits (before HP cap). */
	inline int32 ApplyMarkedWeakDamage(int32 PostVulnDamage, bool bWeakHit, bool bMarkedForAttacker)
	{
		if (PostVulnDamage <= 0 || !bWeakHit || !bMarkedForAttacker)
		{
			return PostVulnDamage;
		}
		return FMath::Max(1, FMath::RoundToInt(static_cast<float>(PostVulnDamage) * CalyxWeapons::Mender().Mark.PartyDamageMultiplier));
	}

	inline uint8 QuantizeRatio(float Ratio)
	{
		if (!FMath::IsFinite(Ratio) || Ratio <= 0.f)
		{
			return 0u;
		}
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Clamp(Ratio, 0.f, 1.f) * 255.f), 0, 255));
	}

	inline uint16 PackSeatRatio(uint8 Seat, uint8 RatioByte)
	{
		return static_cast<uint16>((static_cast<uint16>(Seat) << 8) | static_cast<uint16>(RatioByte));
	}

	/**
	 * Updates a replicated FCalyxThreatCueRep only when AggroSeat changes, the active seat set changes,
	 * or any seat's quantized ratio shifts by >= CueRatioDeltaThreshold (or hits 0 / 255).
	 * Returns true iff InOutCue was mutated and needs replication.
	 */
	bool UpdateThreatCue(FCalyxThreatCueRep& InOutCue, uint8 NewAggroSeat, TConstArrayView<uint16> SortedDesiredRatios);

	/** Stable authority threat key matching ABellowBull conventions (HuntGuestId, fallback seat:%u). */
	FString ResolveGuestId(const ACalyxCharacter* Player);

	/**
	 * Server-authoritative healing threat and support credit entry point.
	 * Called on real effective health restored (no overheal, no self-heal).
	 * Distributes modest threat and tracks support loot eligibility across active engaged fights
	 * where Patient already contributed real damage recently.
	 */
	void RecordHealing(ACalyxCharacter& Healer, ACalyxCharacter& Patient, int32 Restored, ECalAction Action);

	// ---- Authority registries (avoids per-heal global TActorIterator scans) ----
	void RegisterBull(ABellowBull& Bull);
	void UnregisterBull(ABellowBull& Bull);
	void RegisterReachMachine(AReachMachine& Machine);
	void UnregisterReachMachine(AReachMachine& Machine);
	void RegisterHound(AScrapHound& Hound);
	void UnregisterHound(AScrapHound& Hound);

	// ---- Shared Hunter's Mark helpers for the three machine types ----
	bool ApplyMark(
		TArray<FCalyxMarkRep>& InOutMarks,
		TArray<TWeakObjectPtr<ACalyxCharacter>>& InOutCasters,
		ACalyxCharacter* Caster,
		uint32 Epoch,
		double Now,
		TConstArrayView<TWeakObjectPtr<ACalyxCharacter>> CachedPlayers);

	bool IsMarkedFor(
		const TArray<FCalyxMarkRep>& Marks,
		const TArray<TWeakObjectPtr<ACalyxCharacter>>& Casters,
		bool bAuthority,
		const ACalyxCharacter* Seeker,
		uint32 Epoch,
		double Now);

	float GetMarkRemainingSec(
		const TArray<FCalyxMarkRep>& Marks,
		const TArray<TWeakObjectPtr<ACalyxCharacter>>& Casters,
		bool bAuthority,
		const ACalyxCharacter* Seeker,
		uint32 Epoch,
		double Now);

	void ClearMarks(TArray<FCalyxMarkRep>& InOutMarks, TArray<TWeakObjectPtr<ACalyxCharacter>>& InOutCasters);
}

/**
 * Pure server-side GuestId-keyed threat, recent-damage contribution, and healing-support ledger
 * shared by regular valley machines (AReachMachine, AScrapHound) and headless automation tests.
 */
struct FCalyxThreatTable
{
	struct FEntry
	{
		float Threat = 0.f;
		double LastActiveTime = -1000.0;
	};

	struct FCandidate
	{
		FString GuestId;
		FVector Location = FVector::ZeroVector;
	};

	TMap<FString, FEntry> ThreatByGuest;
	TMap<FString, int32> ContributionByGuest;
	TMap<FString, double> LastDamageTimeByGuest;
	TMap<FString, int32> HealingDoneByGuest;

	void Reset()
	{
		ThreatByGuest.Reset();
		ContributionByGuest.Reset();
		LastDamageTimeByGuest.Reset();
		HealingDoneByGuest.Reset();
	}

	void RecordHit(const FString& GuestId, int32 AppliedDamage, float ThreatGain, double Now)
	{
		if (GuestId.IsEmpty())
		{
			return;
		}
		if (AppliedDamage > 0)
		{
			ContributionByGuest.FindOrAdd(GuestId) += AppliedDamage;
			LastDamageTimeByGuest.FindOrAdd(GuestId) = Now;
		}
		FEntry& Entry = ThreatByGuest.FindOrAdd(GuestId);
		Entry.Threat += FMath::Max(0.f, ThreatGain);
		Entry.LastActiveTime = Now;
	}

	/** Reliable Vanguard Taunt: snaps taunter above highest active threat plus lead margin. */
	void RecordTaunt(
		const FString& GuestId,
		int32 AppliedDamage,
		float BaseThreatGain,
		double Now,
		float LeadScale = CalyxThreat::TauntLeadMultiplier,
		float LeadFlat = CalyxThreat::TauntLeadFlat)
	{
		if (GuestId.IsEmpty())
		{
			return;
		}
		const float MaxExisting = GetMaxThreat();
		const float Current = GetThreat(GuestId);
		const float Desired = FMath::Max(Current + FMath::Max(0.f, BaseThreatGain), MaxExisting * LeadScale + LeadFlat);
		RecordHit(GuestId, AppliedDamage, FMath::Max(0.f, Desired - Current), Now);
	}

	/** Rewards Kinetic Guard blocks with sustained threat without manufacturing fake damage. */
	void RecordGuardBlock(const FString& GuestId, float ThreatGain, double Now)
	{
		if (GuestId.IsEmpty() || ThreatGain <= 0.f)
		{
			return;
		}
		FEntry& Entry = ThreatByGuest.FindOrAdd(GuestId);
		Entry.Threat += ThreatGain;
		Entry.LastActiveTime = Now;
	}

	bool HasRecentDamageContribution(
		const FString& GuestId,
		double Now,
		double WindowSec = CalyxThreat::RecentContributionWindowSec) const
	{
		if (GuestId.IsEmpty() || GetContribution(GuestId) <= 0)
		{
			return false;
		}
		const double* LastHit = LastDamageTimeByGuest.Find(GuestId);
		return LastHit != nullptr && (Now - *LastHit) <= WindowSec;
	}

	/**
	 * Records effective healing threat and checks support loot eligibility without fake damage.
	 * Returns true iff healing threat was applied (patient had recent damage contribution).
	 */
	bool RecordHealing(
		const FString& HealerId,
		const FString& PatientId,
		int32 EffectiveRestoredHp,
		float ThreatGain,
		double Now,
		bool& bOutNewlyEarnedCredit,
		double RecentWindowSec = CalyxThreat::RecentContributionWindowSec,
		int32 MinCreditHp = CalyxThreat::MinHealingCreditHp)
	{
		bOutNewlyEarnedCredit = false;
		if (HealerId.IsEmpty() || PatientId.IsEmpty() || HealerId == PatientId || EffectiveRestoredHp <= 0)
		{
			return false;
		}
		if (!HasRecentDamageContribution(PatientId, Now, RecentWindowSec))
		{
			return false;
		}

		FEntry& Entry = ThreatByGuest.FindOrAdd(HealerId);
		Entry.Threat += FMath::Max(0.f, ThreatGain);
		Entry.LastActiveTime = Now;

		int32& TotalHealed = HealingDoneByGuest.FindOrAdd(HealerId);
		TotalHealed += EffectiveRestoredHp;
		if (TotalHealed >= MinCreditHp && !ContributionByGuest.Contains(HealerId))
		{
			ContributionByGuest.Add(HealerId, 0); // zero fake damage
			bOutNewlyEarnedCredit = true;
		}
		return true;
	}

	void MarkActive(const FString& GuestId, double Now)
	{
		if (GuestId.IsEmpty())
		{
			return;
		}
		if (FEntry* Entry = ThreatByGuest.Find(GuestId))
		{
			Entry->LastActiveTime = Now;
		}
	}

	bool HasThreat(const FString& GuestId) const
	{
		const FEntry* Entry = ThreatByGuest.Find(GuestId);
		return Entry != nullptr && Entry->Threat > 0.f;
	}

	float GetThreat(const FString& GuestId) const
	{
		const FEntry* Entry = ThreatByGuest.Find(GuestId);
		return Entry ? Entry->Threat : 0.f;
	}

	int32 GetContribution(const FString& GuestId) const
	{
		const int32* Val = ContributionByGuest.Find(GuestId);
		return Val ? *Val : 0;
	}

	int32 GetHealingDone(const FString& GuestId) const
	{
		const int32* Val = HealingDoneByGuest.Find(GuestId);
		return Val ? *Val : 0;
	}

	float GetMaxThreat() const
	{
		float MaxVal = 0.f;
		for (const TPair<FString, FEntry>& Pair : ThreatByGuest)
		{
			MaxVal = FMath::Max(MaxVal, Pair.Value.Threat);
		}
		return MaxVal;
	}

	float GetThreatRatio(const FString& GuestId) const
	{
		if (GuestId.IsEmpty())
		{
			return 0.f;
		}
		const float MaxVal = GetMaxThreat();
		if (MaxVal <= KINDA_SMALL_NUMBER)
		{
			return 0.f;
		}
		return FMath::Clamp(GetThreat(GuestId) / MaxVal, 0.f, 1.f);
	}

	int32 ActiveThreatCount() const { return ThreatByGuest.Num(); }
	int32 ParticipantCount() const { return ContributionByGuest.Num(); }

	void PruneExpiredThreat(double Now, double HoldGraceSec = static_cast<double>(CalyxThreat::ThreatHoldGraceSec))
	{
		for (auto It = ThreatByGuest.CreateIterator(); It; ++It)
		{
			if (Now - It.Value().LastActiveTime > HoldGraceSec)
			{
				It.RemoveCurrent();
			}
		}
	}

	int32 SelectTargetIndex(
		TConstArrayView<FCandidate> Candidates,
		const FVector& EnemyLoc,
		const FString& TauntedGuestId,
		double TauntedUntil,
		const FString& StickyGuestId,
		double Now,
		float FlatStickyBonus = 18.f,
		float DistPenaltyPerCm = 0.03f) const
	{
		if (Candidates.IsEmpty())
		{
			return INDEX_NONE;
		}
		if (Now < TauntedUntil && !TauntedGuestId.IsEmpty())
		{
			for (int32 Idx = 0; Idx < Candidates.Num(); ++Idx)
			{
				if (Candidates[Idx].GuestId == TauntedGuestId)
				{
					return Idx;
				}
			}
		}

		int32 BestIdx = INDEX_NONE;
		float BestScore = -FLT_MAX;
		for (int32 Idx = 0; Idx < Candidates.Num(); ++Idx)
		{
			const FCandidate& C = Candidates[Idx];
			const float Threat = GetThreat(C.GuestId);
			const float Sticky = (!StickyGuestId.IsEmpty() && C.GuestId == StickyGuestId)
				? (FlatStickyBonus + Threat * CalyxThreat::TargetHysteresisRatio)
				: 0.f;
			const float Dist = static_cast<float>(FVector::Dist2D(EnemyLoc, C.Location));
			const float Score = Threat + Sticky - Dist * DistPenaltyPerCm;
			if (Score > BestScore)
			{
				BestScore = Score;
				BestIdx = Idx;
			}
		}
		return BestIdx;
	}
};
