#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CalyxWeaponKind.h"
#include "CalyxCharacter.h"
#include "HuntSoundComponent.generated.h"

class AScrapHound;
class ACalyxPost;
class ACalyxTrainingDummy;
class AReachMachine;
class ABellowBull;
class UHuntPlayerComponent;
class UCalyxCombatComponent;
class UCalyxSupportComponent;
class UAudioComponent;
class USoundAttenuation;
class USoundConcurrency;
class USoundWave;

/**
 * Sparse, grounded client-only audio layer for Calyx's Unreal 5.9 desktop hunt.
 *
 * Added to ACalyxCharacter via CreateDefaultSubobject. Skips dedicated servers and
 * plays only on the single locally controlled character (including guests who gain
 * or regain possession after BeginPlay), observing local locomotion/combat/support
 * state and replicated world/machine/boss/training/player events without 20-player
 * layering or per-frame channel spam.
 */
UCLASS(ClassGroup = (Calyx), meta = (BlueprintSpawnableComponent))
class UHuntSoundComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntSoundComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Optional helper if gameplay code wants to trigger a spatial drop cue directly. */
	void PlayDropCueAt(const FVector& WorldLocation);

private:
	enum class EStepSurface : uint8
	{
		Grass,
		Trail,
		WorkshopStone,
		Creek,
	};

	struct FHoundAudioState
	{
		int32 Hp = 0;
		int32 JawHp = 0;
		bool bDead = false;
		bool bWindupPlayed = false;
		bool bSecondPlayed = false;
		float LastTelegraphTime = -10.f;
		float LastHitTime = -10.f;
	};

	struct FReachMachineAudioState
	{
		bool bSeeded = false;
		uint32 LastHitSerial = 0;
		uint32 LastFuelBurstSerial = 0;
		uint32 Epoch = 0;
		uint8 BrokenMask = 0;
		uint8 PrevPhase = 0;
		bool bDead = false;
		bool bFuelFuseLit = false;
		float LastWarningTime = -10.f;
		float LastHitTime = -10.f;
		float LastBurnTickTime = -10.f;
	};

	struct FBullAudioState
	{
		bool bSeeded = false;
		uint32 LastHitSerial = 0;
		uint32 Epoch = 0;
		uint8 LastCastSerial = 0;
		uint8 BrokenMask = 0;
		uint8 PrevPhase = 0;
		bool bDead = false;
		float LastWarningTime = -10.f;
		float LastHitTime = -10.f;
		float LastBurnTickTime = -10.f;
	};

	struct FDummyAudioState
	{
		uint32 LastHitId = 0;
		uint32 LastPulseSerial = 0;
		uint32 Epoch = 0;
		bool bDown = false;
		bool bWindupPlayed = false;
		float LastTelegraphTime = -10.f;
		float LastPulseTime = -10.f;
		float LastHitTime = -10.f;
		float LastBurnTickTime = -10.f;
	};

	struct FPostAudioState
	{
		int32 Hp = 0;
		float LastHitTime = -10.f;
	};

	struct FRemoteAudioState
	{
		uint8 AttackSerial = 0;
		uint8 CircleSerial = 0;
		uint8 PurgeSerial = 0;
		uint8 BeaconSerial = 0;
	};

	struct FShuffleBag
	{
		TArray<int32, TInlineAllocator<8>> Order;
		int32 Cursor = 0;
		int32 Last = -1;

		int32 Next(int32 Count, FRandomStream& Rng);
	};

	void LoadAssetsAndMix();
	void RefreshPreferences(const UWorld* World);
	void EnterSuspend(UWorld* World);
	void ExitSuspend(UWorld* World, ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now);
	void RestoreAudioDeviceVolume(UWorld* World);
	void StartAmbience(UWorld* World, const FVector& ListenerLoc, float Now);
	void StopAmbience(bool bResetRetryTimer = false);
	void UpdateAmbience(float Dt, const FVector& ListenerLoc, float Now);
	void DuckAmbience(float Now, float DurationSec);

	void StartBowDrawAudio(UWorld* World);
	void StopBowDrawAudio(float FadeSec = 0.05f);
	void StartSecondaryChargeAudio(UWorld* World, ECalyxWeapon Weapon);
	void StopSecondaryChargeAudio(float FadeSec = 0.05f);
	void UpdateActiveEffects();
	void ResetSessionState();
	void OnWorldActorSpawned(AActor* SpawnedActor);

	void SeedInitialState(UWorld* World, ACalyxCharacter* OwnerChar, float Now, bool bSetPossessionGrace = true);
	void TickLocalLocomotion(UWorld* World, ACalyxCharacter* OwnerChar, float Dt, float Now);
	void TickLocalWeapons(UWorld* World, ACalyxCharacter* OwnerChar, float Now);
	void TickLegacyPilotWeapons(UWorld* World, ACalyxCharacter* OwnerChar, float Now);
	void TickPlayerComponent(UWorld* World, ACalyxCharacter* OwnerChar, float Now);
	void TickSupportComponent(UWorld* World, ACalyxCharacter* OwnerChar, float Now);
	void TickScrapHounds(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now);
	void TickReachMachines(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now);
	void TickBellowBulls(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now);
	void TickTrainingDummies(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now);
	void TickPracticePosts(UWorld* World, const FVector& ListenerLoc, float Now);
	void TickRemotePlayers(UWorld* World, ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now);

	void PlayLocalCombatAction(UWorld* World, ECalAction Action, float DrawAlpha, bool bEmpowered, float Now);
	EStepSurface DetectStepSurface(const ACalyxCharacter* OwnerChar) const;
	void PlayStepForSurface(UWorld* World, EStepSurface Surface, bool bLanding, float IntensityAlpha);
	bool HasRecentLocalImpactOn(const ACalyxCharacter* OwnerChar, const AActor* Target, float Now) const;
	/** Softer and lower for this Seeker's own glancing blows, 1 for every other hit. */
	float GlancingScale(const ACalyxCharacter* OwnerChar, const AActor* Target, float Now) const;
	float ComputeWorldOverlapScale(float Now) const;

	USoundWave* LoadWave(const TCHAR* AssetName);
	void Play2DCue(UWorld* World, USoundWave* Wave, float Volume, float Pitch, USoundConcurrency* Concurrency);
	void PlaySpatialCue(UWorld* World, USoundWave* Wave, const FVector& Location, float Volume, float Pitch, USoundConcurrency* Concurrency);
	void PlayBossCue(UWorld* World, USoundWave* Wave, const FVector& Location, float Volume, float Pitch);

	// Loaded SoundWave assets from the approved library in /Game/Hunt/Sound/* (unreal/assets/sound)
	UPROPERTY(Transient) TObjectPtr<USoundWave> AmbienceForest;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> StepGrass;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> StepTrail;
	UPROPERTY(Transient) TObjectPtr<USoundWave> WeaponSwap;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> SpearAttacks;
	UPROPERTY(Transient) TObjectPtr<USoundWave> BowDraw;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> BowReleases;
	UPROPERTY(Transient) TObjectPtr<USoundWave> HoundTelegraph;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> HoundHits;
	UPROPERTY(Transient) TObjectPtr<USoundWave> HoundJawHit;
	UPROPERTY(Transient) TObjectPtr<USoundWave> HoundJawBreak;
	UPROPERTY(Transient) TObjectPtr<USoundWave> HoundDown;
	UPROPERTY(Transient) TObjectPtr<USoundWave> PlayerHurt;
	UPROPERTY(Transient) TObjectPtr<USoundWave> MantleDrop;
	UPROPERTY(Transient) TObjectPtr<USoundWave> MantleEquip;

	// Runtime mix objects (no extra project asset setup required)
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> AmbienceComponent;
	UPROPERTY(Transient) TObjectPtr<USoundAttenuation> WorldAttenuation;
	UPROPERTY(Transient) TObjectPtr<USoundAttenuation> BossAttenuation;
	UPROPERTY(Transient) TObjectPtr<USoundConcurrency> FootstepConcurrency;
	UPROPERTY(Transient) TObjectPtr<USoundConcurrency> LocalCombatConcurrency;
	UPROPERTY(Transient) TObjectPtr<USoundConcurrency> CombatConcurrency;

	// Keep weak pointers on complete base types so UHT-generated code never instantiates
	// TWeakObjectPtr<T> on incomplete forward declarations.
	TWeakObjectPtr<UActorComponent> CachedPlayerComp;
	TWeakObjectPtr<UActorComponent> CachedSupportComp;
	TWeakObjectPtr<UActorComponent> ActiveBowDrawAudio;
	TWeakObjectPtr<UActorComponent> ActiveSecondaryChargeAudio;
	TWeakObjectPtr<ACalyxCharacter> PrevRescueTarget;
	TMap<TWeakObjectPtr<AActor>, FHoundAudioState> TrackedHounds;
	TMap<TWeakObjectPtr<AActor>, FReachMachineAudioState> TrackedMachines;
	TMap<TWeakObjectPtr<AActor>, FBullAudioState> TrackedBulls;
	TMap<TWeakObjectPtr<AActor>, FDummyAudioState> TrackedDummies;
	TMap<TWeakObjectPtr<AActor>, FPostAudioState> TrackedPosts;
	TMap<TWeakObjectPtr<ACalyxCharacter>, FRemoteAudioState> TrackedRemotes;
	FDelegateHandle ActorSpawnedHandle;

	FRandomStream Rng;
	FShuffleBag GrassBag;
	FShuffleBag TrailBag;
	FShuffleBag SpearBag;
	FShuffleBag BowBag;
	FShuffleBag HoundHitBag;

	bool bAssetsAttempted = false;
	bool bWasLocallyControlled = false;
	bool bInitialized = false;
	bool bPlayerCompSeeded = false;
	bool bSupportCompSeeded = false;
	int32 AmbienceAttempts = 0;
	float NextAmbienceRetryTime = -10.f;
	float LocalControlGraceUntil = -10.f;

	// Live desktop audio preferences and focus-suspend state (clamped 0..1; never louder than defaults)
	float CachedMasterGain = 1.f;
	float CachedEffectsGain = 1.f;
	float CachedAmbienceGain = 1.f;
	float LastAppliedAmbienceVol = -1.f;
	float LastAppliedBowDrawVol = -1.f;
	float ActiveSecondaryChargeBaseVol = 0.17f;
	float LastAppliedSecondaryChargeVol = -1.f;
	bool bAmbiencePaused = false;
	bool bWasSuspended = false;
	bool bAudioDeviceMutedBySuspend = false;

	// Ambient ducking state (unscaled envelope; multiplied by CachedAmbienceGain on output)
	float AmbienceCurrentVol = 0.f;
	float AmbienceDuckUntil = -10.f;

	// Local locomotion tracking
	bool bPrevLeftPlanted = false;
	bool bPrevRightPlanted = false;
	bool bPrevFalling = false;
	bool bPrevDodging = false;
	float AirTime = 0.f;
	float LastStepTime = -10.f;
	float LastLandTime = -10.f;
	float LastDodgeTime = -10.f;

	// Local weapon, charge, and bounded channel tracking
	ECalyxWeapon PrevWeapon = ECalyxWeapon::Spear;
	uint8 PrevLocalAttackSerial = 0;
	float PrevAttackTime = -1.f;
	bool bPrevBowDraw = false;
	bool bFullDrawCued = false;
	/** A blow or a skill arrow whose sound waits for the moment it lands or leaves. */
	ECalAction WaitingCue = ECalAction::None;
	float WaitingCueAt = 0.f;
	float WaitingCueAlpha = 0.f;
	bool bWaitingCueEmpowered = false;
	float PeakDrawAlpha = 0.f;
	bool bPrevSecondaryCharge = false;
	float PeakSecondaryCharge = 0.f;
	ECalyxWeapon SecondaryChargeWeapon = ECalyxWeapon::Maul;
	ECalAction ActiveChannelAction = ECalAction::None;
	float ActiveChannelStartTime = -10.f;
	bool bChannelMidCuePlayed = false;
	bool bPrevGuarding = false;
	int32 PrevCombatCharge = 0;
	bool bPendingPilotBowRelease = false;
	float LastSwapTime = -10.f;
	float LastBowDrawTime = -10.f;
	float LastBowCancelTime = -10.f;
	float LastSecondaryChargeTime = -10.f;
	float LastSecondaryCancelTime = -10.f;
	float LastGuardCueTime = -10.f;
	float LastBlockCueTime = -10.f;
	float LastLocalAttackCueTime = -10.f;
	float LastLocalPurgeTime = -10.f;
	float LastLocalBeaconTime = -10.f;

	// Local HuntPlayerComponent tracking (HP, salvage, mantle, Foundry rescue & passage)
	int32 PrevPlayerHp = 0;
	int32 PrevPlayerSalvage = 0;
	bool bPrevHasMantle = false;
	bool bPrevEquipped = false;
	bool bPrevDowned = false;
	bool bPrevRescuing = false;
	bool bPrevInRescueChannel = false;
	double PrevPassageTime = -1000.0;
	float LastHurtTime = -10.f;
	float LastAilmentTickCueTime = -10.f;
	float LastSalvageCueTime = -10.f;
	float LastMantleDropTime = -10.f;
	float LastMantleEquipTime = -10.f;
	float LastRescueCueTime = -10.f;
	float LastPassageCueTime = -10.f;

	// Local UCalyxSupportComponent tracking (shield absorb, cleanse, beacon, incoming ally heal)
	int32 PrevSupportShield = 0;
	bool bPrevSupportBeacon = false;
	uint8 PrevCleanseSerial = 0;
	uint8 PrevShieldAbsorbSerial = 0;
	uint32 PrevSupportReceiptSerial = 0;
	float LastSupportAbsorbCueTime = -10.f;
	float LastSupportCueTime = -10.f;
	float LastIncomingHealCueTime = -10.f;

	// Remote, world overlap & pruning timers
	float LastWorldCombatCueTime = -10.f;
	float LastWorldHitCueTime = -10.f;
	float LastWorldBurnCueTime = -10.f;
	float LastFuelBlastCueTime = -10.f;
	float LastBullWarningTime = -10.f;
	float LastRemoteAttackTime = -10.f;
	float LastRemoteSupportTime = -10.f;
	float NextPruneTime = 0.f;
};
