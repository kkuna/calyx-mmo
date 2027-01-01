#include "HuntSoundComponent.h"

#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCombatComponent.h"
#include "CalyxFooting.h"
#include "CalyxMachineLevels.h"
#include "CalyxPacing.h"
#include "CalyxPreferences.h"
#include "CalyxSupportComponent.h"
#include "CalyxTrainingDummy.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ReachMachine.h"
#include "ScrapHound.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"

namespace
{
	// Matches EmeraldReach.cpp water plane (Z = -95 cm) and walkable clearing edge.
	constexpr float CreekWaterLevelZ = -95.f;
	constexpr float CreekWadeSurfaceZ = CreekWaterLevelZ + 3.f;
	constexpr float CreekBankGravelZ = -45.f;
	constexpr float ClearingFlatRadiusSq = 2100.f * 2100.f;

	// Redrock court sits far from Emerald Reach; silence forest ambience and use dry stone footfalls there.
	const FVector2D RedrockCourtCenter(180000.0, 0.0);
	constexpr double RedrockCourtRadiusSq = 3200.0 * 3200.0;

	bool IsInRedrockCourt(const FVector& WorldLoc)
	{
		return FVector2D::DistSquared(FVector2D(WorldLoc.X, WorldLoc.Y), RedrockCourtCenter) <= RedrockCourtRadiusSq;
	}

	float SegmentDistance2D(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D D = B - A;
		const double LenSq = D.X * D.X + D.Y * D.Y;
		if (LenSq <= 1e-6) return (float)(P - A).Size();
		const FVector2D Q = P - A;
		const double T = FMath::Clamp((Q.X * D.X + Q.Y * D.Y) / LenSq, 0.0, 1.0);
		return (float)(Q - D * T).Size();
	}

	// Matches EmeraldReach.cpp Worn(P) and Paths() so trail grit follows the real approach path,
	// trampled hound ring, and trodden ways to the ford, workshop gate, and aqueduct steps.
	float ReachTrailWeight(const FVector2D& P)
	{
		// 1. Approach trail entering from -X into the clearing
		float Trail = 0.f;
		if (P.X < 200.f && P.X > -3400.f)
		{
			const float Side = FMath::Abs((float)P.Y - 90.f * FMath::Sin((float)P.X * 0.0031f));
			Trail = 1.f - FMath::SmoothStep(55.f, 150.f, Side);
		}

		// 2. Worn scuff center around the Scrap-Hound grazing spot (260, 0)
		const float Scuff = 1.f - FMath::SmoothStep(240.f, 560.f, (float)(P - FVector2D(260.0, 0.0)).Size());

		// 3. Trodden paths out of the clearing (ford, broken gate -> workshop, relay -> aqueduct steps)
		float PathDist = SegmentDistance2D(P, FVector2D(1740.0, 60.0), FVector2D(2780.0, 180.0));
		PathDist = FMath::Min(PathDist, SegmentDistance2D(P, FVector2D(330.0, -1540.0), FVector2D(330.0, -1880.0)));
		PathDist = FMath::Min(PathDist, SegmentDistance2D(P, FVector2D(330.0, -1880.0), FVector2D(215.0, -2240.0)));
		PathDist = FMath::Min(PathDist, SegmentDistance2D(P, FVector2D(4450.0, 275.0), FVector2D(4560.0, 500.0)));
		const float PathWeight = 1.f - FMath::SmoothStep(70.f, 150.f, PathDist);

		return FMath::Max3(Trail * 0.95f, Scuff * 0.75f, PathWeight * 0.95f);
	}

	constexpr float AmbienceCalmVol = 0.14f;
	constexpr float AmbienceCombatVol = 0.068f;
	constexpr float BowDrawBaseVol = 0.21f;
	constexpr float MaulChargeBaseVol = 0.18f;
	constexpr float PulseChargeBaseVol = 0.17f;
	constexpr float MinAudibleGain = 0.001f;
	constexpr float MinActiveAmbienceVol = 0.0002f;
	constexpr int32 MaxAmbienceAttempts = 3;
	constexpr float AmbienceRetryIntervalSec = 1.0f;
	constexpr float PossessionSyncGraceSec = 0.35f;

	float ClampUnitGain(float Value)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.f, 1.f) : 1.f;
	}

	bool IsChannelHitAction(ECalAction Action)
	{
		return Action == ECalAction::Whirlwind || Action == ECalAction::Beam;
	}

	bool IsTrackedLocalChannel(ECalAction Action)
	{
		return Action == ECalAction::Whirlwind || Action == ECalAction::Beam || Action == ECalAction::HealBeam;
	}

	bool IsBlazePoolTickHit(ECalAction Action, bool bWeak, int32 Damage)
	{
		// Blaze impact is 24 base damage; persistent ground pool ticks are 14 base damage and non-weak.
		return Action == ECalAction::Blaze && !bWeak && Damage <= 22;
	}

	bool IsRemoteSupportDeployAction(ECalAction Action)
	{
		return Action == ECalAction::Circle || Action == ECalAction::Purge || Action == ECalAction::Beacon;
	}

	constexpr float MaxHoundAudibleDistSq = 3000.f * 3000.f;
	constexpr float MaxHoundDownDistSq = 3600.f * 3600.f;
	constexpr float MaxMachineFocusWarnDistSq = 2600.f * 2600.f;
	constexpr float MaxMachineLungeWarnDistSq = 1800.f * 1800.f;
	constexpr float MaxMachineHitDistSq = 2600.f * 2600.f;
	constexpr float MaxMachineLocalShotDistSq = 3400.f * 3400.f;
	constexpr float MaxMachineMajorEventDistSq = 3400.f * 3400.f;
	constexpr float MaxBullAudibleDistSq = 5600.f * 5600.f;
	constexpr float MaxBullHeaveWarnDistSq = 3200.f * 3200.f;
	constexpr float MaxDummyTelegraphDistSq = 1550.f * 1550.f;
	constexpr float MaxDummyPulseDistSq = 1850.f * 1850.f;
	constexpr float MaxDummyHitDistSq = 2000.f * 2000.f;
	constexpr float MaxDummyLocalShotDistSq = 3400.f * 3400.f;
	constexpr float MaxPostAudibleDistSq = 2400.f * 2400.f;
	constexpr float MaxRemoteAttackDistSq = 1200.f * 1200.f;
	constexpr float MaxYardRemoteAttackDistSq = 800.f * 800.f;
	constexpr float MaxRemoteSupportDistSq = 1400.f * 1400.f;
	constexpr float MaxYardRemoteSupportDistSq = 1100.f * 1100.f;
	constexpr float MaxFreshEventAgeSec = 0.55f;
}

int32 UHuntSoundComponent::FShuffleBag::Next(int32 Count, FRandomStream& InRng)
{
	if (Count <= 1) return 0;
	if (Order.Num() != Count || Cursor >= Count)
	{
		Order.SetNum(Count);
		for (int32 I = 0; I < Count; ++I) Order[I] = I;
		for (int32 I = Count - 1; I > 0; --I)
		{
			const int32 J = InRng.RandRange(0, I);
			Order.Swap(I, J);
		}
		if (Order[0] == Last)
		{
			Order.Swap(0, 1);
		}
		Cursor = 0;
	}
	Last = Order[Cursor++];
	return Last;
}

UHuntSoundComponent::UHuntSoundComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// Run after pose evaluation so PoseReport foot contacts and combat pose state are fresh.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	Rng.Initialize(73419);
}

void UHuntSoundComponent::BeginPlay()
{
	Super::BeginPlay();
	if (IsNetMode(NM_DedicatedServer) || IsRunningDedicatedServer())
	{
		SetComponentTickEnabled(false);
		return;
	}
	// Never disable tick on non-dedicated clients: a returned guest pawn may gain
	// local possession after BeginPlay once reconnect handshake completes.
}

void UHuntSoundComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ResetSessionState();
	Super::EndPlay(EndPlayReason);
}

USoundWave* UHuntSoundComponent::LoadWave(const TCHAR* AssetName)
{
	const FString Path = FString::Printf(TEXT("/Game/Hunt/Sound/%s.%s"), AssetName, AssetName);
	return LoadObject<USoundWave>(nullptr, *Path);
}

void UHuntSoundComponent::LoadAssetsAndMix()
{
	if (bAssetsAttempted) return;
	bAssetsAttempted = true;

	// Use strictly the 24 approved SoundWave assets prepared in unreal/assets/sound/.
	AmbienceForest = LoadWave(TEXT("SW_AmbienceForest"));
	for (int32 I = 0; I < 5; ++I)
	{
		if (USoundWave* W = LoadWave(*FString::Printf(TEXT("SW_StepGrass_%d"), I))) StepGrass.Add(W);
	}
	for (int32 I = 0; I < 3; ++I)
	{
		if (USoundWave* W = LoadWave(*FString::Printf(TEXT("SW_StepTrail_%d"), I))) StepTrail.Add(W);
	}

	WeaponSwap = LoadWave(TEXT("SW_WeaponSwap"));
	for (int32 I = 0; I < 2; ++I)
	{
		if (USoundWave* W = LoadWave(*FString::Printf(TEXT("SW_SpearAttack_%d"), I))) SpearAttacks.Add(W);
		if (USoundWave* W = LoadWave(*FString::Printf(TEXT("SW_BowRelease_%d"), I))) BowReleases.Add(W);
		if (USoundWave* W = LoadWave(*FString::Printf(TEXT("SW_HoundHit_%d"), I))) HoundHits.Add(W);
	}
	BowDraw = LoadWave(TEXT("SW_BowDraw"));
	HoundTelegraph = LoadWave(TEXT("SW_HoundTelegraph"));
	HoundJawHit = LoadWave(TEXT("SW_HoundJawHit"));
	HoundJawBreak = LoadWave(TEXT("SW_HoundJawBreak"));
	HoundDown = LoadWave(TEXT("SW_HoundDown"));
	PlayerHurt = LoadWave(TEXT("SW_PlayerHurt"));
	MantleDrop = LoadWave(TEXT("SW_MantleDrop"));
	MantleEquip = LoadWave(TEXT("SW_MantleEquip"));

	const int32 LoadedCount =
		(AmbienceForest ? 1 : 0) + StepGrass.Num() + StepTrail.Num() +
		(WeaponSwap ? 1 : 0) + SpearAttacks.Num() + (BowDraw ? 1 : 0) + BowReleases.Num() +
		(HoundTelegraph ? 1 : 0) + HoundHits.Num() + (HoundJawHit ? 1 : 0) +
		(HoundJawBreak ? 1 : 0) + (HoundDown ? 1 : 0) + (PlayerHurt ? 1 : 0) +
		(MantleDrop ? 1 : 0) + (MantleEquip ? 1 : 0);
	if (LoadedCount == 0)
	{
		UE_LOG(LogCalyx, Warning, TEXT("HuntSoundComponent: no SoundWave assets found under /Game/Hunt/Sound/. Run scripts/sound_import.py."));
	}

	// Natural 3D falloff with gentle high-frequency air absorption and wall occlusion for world/remote cues.
	WorldAttenuation = NewObject<USoundAttenuation>(this);
	WorldAttenuation->Attenuation.bAttenuate = true;
	WorldAttenuation->Attenuation.bSpatialize = true;
	WorldAttenuation->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	WorldAttenuation->Attenuation.AttenuationShapeExtents = FVector(320.f, 0.f, 0.f);
	WorldAttenuation->Attenuation.FalloffDistance = 2600.f;
	WorldAttenuation->Attenuation.bAttenuateWithLPF = true;
	WorldAttenuation->Attenuation.LPFRadiusMin = 500.f;
	WorldAttenuation->Attenuation.LPFRadiusMax = 2600.f;
	WorldAttenuation->Attenuation.LPFFrequencyAtMin = 18000.f;
	WorldAttenuation->Attenuation.LPFFrequencyAtMax = 1400.f;
	WorldAttenuation->Attenuation.bEnableOcclusion = true;
	WorldAttenuation->Attenuation.bUseComplexCollisionForOcclusion = false;
	WorldAttenuation->Attenuation.OcclusionTraceChannel = ECC_Visibility;
	WorldAttenuation->Attenuation.OcclusionLowPassFilterFrequency = 2200.f;
	WorldAttenuation->Attenuation.OcclusionVolumeAttenuation = 0.65f;
	WorldAttenuation->Attenuation.OcclusionInterpolationTime = 0.12f;

	// Wider yard-scale 3D falloff for the Foundry mini-boss so warnings stay readable
	// across the 29 m-radius court (with light pillar softening) while remaining silent outside the yard.
	BossAttenuation = NewObject<USoundAttenuation>(this);
	BossAttenuation->Attenuation.bAttenuate = true;
	BossAttenuation->Attenuation.bSpatialize = true;
	BossAttenuation->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	BossAttenuation->Attenuation.AttenuationShapeExtents = FVector(600.f, 0.f, 0.f);
	BossAttenuation->Attenuation.FalloffDistance = 4600.f;
	BossAttenuation->Attenuation.bAttenuateWithLPF = true;
	BossAttenuation->Attenuation.LPFRadiusMin = 900.f;
	BossAttenuation->Attenuation.LPFRadiusMax = 4600.f;
	BossAttenuation->Attenuation.LPFFrequencyAtMin = 18000.f;
	BossAttenuation->Attenuation.LPFFrequencyAtMax = 2200.f;
	BossAttenuation->Attenuation.bEnableOcclusion = true;
	BossAttenuation->Attenuation.bUseComplexCollisionForOcclusion = false;
	BossAttenuation->Attenuation.OcclusionTraceChannel = ECC_Visibility;
	BossAttenuation->Attenuation.OcclusionLowPassFilterFrequency = 4800.f;
	BossAttenuation->Attenuation.OcclusionVolumeAttenuation = 0.85f;
	BossAttenuation->Attenuation.OcclusionInterpolationTime = 0.12f;

	// Hard voice caps prevent rapid footstep drumming or crowded combat audio.
	FootstepConcurrency = NewObject<USoundConcurrency>(this);
	FootstepConcurrency->Concurrency.MaxCount = 2;
	FootstepConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopOldest;

	// Keep local foreground cues isolated from busy world/co-op combat voices.
	LocalCombatConcurrency = NewObject<USoundConcurrency>(this);
	LocalCombatConcurrency->Concurrency.MaxCount = 3;
	LocalCombatConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopOldest;

	CombatConcurrency = NewObject<USoundConcurrency>(this);
	CombatConcurrency->Concurrency.MaxCount = 4;
	CombatConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopFarthestThenOldest;
}

void UHuntSoundComponent::RefreshPreferences(const UWorld* World)
{
	const FCalPreferences& Prefs = CalyxPrefs::Get(World);
	CachedMasterGain = ClampUnitGain(Prefs.Master);
	CachedEffectsGain = CachedMasterGain * ClampUnitGain(Prefs.Effects);
	CachedAmbienceGain = CachedMasterGain * ClampUnitGain(Prefs.Ambience);
}

void UHuntSoundComponent::RestoreAudioDeviceVolume(UWorld* World)
{
	if (!bAudioDeviceMutedBySuspend) return;
	bAudioDeviceMutedBySuspend = false;
	if (!World) return;
	if (FAudioDeviceHandle AudioDevice = World->GetAudioDevice())
	{
		AudioDevice->SetTransientPrimaryVolume(1.f);
	}
}

void UHuntSoundComponent::EnterSuspend(UWorld* World)
{
	bWasSuspended = true;
	StopBowDrawAudio(0.f);
	StopSecondaryChargeAudio(0.f);
	StopAmbience(/*bResetRetryTimer=*/false);
	ActiveChannelAction = ECalAction::None;
	bChannelMidCuePlayed = false;

	if (!World) return;
	if (FAudioDeviceHandle AudioDevice = World->GetAudioDevice())
	{
		if (!bAudioDeviceMutedBySuspend)
		{
			AudioDevice->SetTransientPrimaryVolume(0.f);
			bAudioDeviceMutedBySuspend = true;
		}
		// Silence and stop all active voices (loops and in-flight one-shots) on this game audio device
		// without touching OS system volume, so nothing leaks while unfocused or pops back in on resume.
		AudioDevice->StopAllSounds(/*bShouldStopUISounds=*/true);
	}
}

void UHuntSoundComponent::ExitSuspend(UWorld* World, ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now)
{
	bWasSuspended = false;
	RestoreAudioDeviceVolume(World);
	AmbienceDuckUntil = -10.f;

	// Re-snapshot all local and replicated trackers silently so events from while focus was lost
	// never replay as a backlog burst when the player clicks to resume.
	SeedInitialState(World, OwnerChar, Now, /*bSetPossessionGrace=*/false);

	if (CachedAmbienceGain > MinAudibleGain && !IsInRedrockCourt(ListenerLoc))
	{
		StartAmbience(World, ListenerLoc, Now);
	}
}

void UHuntSoundComponent::StartAmbience(UWorld* World, const FVector& ListenerLoc, float Now)
{
	if (!World || !AmbienceForest || bWasSuspended || CachedAmbienceGain <= MinAudibleGain || IsInRedrockCourt(ListenerLoc)) return;
	if (AmbienceAttempts >= MaxAmbienceAttempts || Now < NextAmbienceRetryTime) return;
	if (AmbienceComponent)
	{
		if (AmbienceComponent->IsPlaying()) return;
		AmbienceComponent->DestroyComponent();
		AmbienceComponent = nullptr;
		bAmbiencePaused = false;
		LastAppliedAmbienceVol = -1.f;
	}
	++AmbienceAttempts;
	NextAmbienceRetryTime = Now + AmbienceRetryIntervalSec;
	AmbienceForest->bLooping = true;
	AmbienceCurrentVol = 0.001f;
	const float InitialVol = FMath::Max(MinActiveAmbienceVol, AmbienceCurrentVol * CachedAmbienceGain);
	AmbienceComponent = UGameplayStatics::SpawnSound2D(World, AmbienceForest, InitialVol, 1.f, 0.f, nullptr, false, false);
	if (AmbienceComponent)
	{
		AmbienceComponent->bIsUISound = false;
		bAmbiencePaused = false;
		LastAppliedAmbienceVol = InitialVol;
	}
}

void UHuntSoundComponent::StopAmbience(bool bResetRetryTimer)
{
	const bool bHadComponent = (AmbienceComponent != nullptr);
	if (bHadComponent)
	{
		AmbienceComponent->Stop();
		AmbienceComponent->DestroyComponent();
		AmbienceComponent = nullptr;
	}
	if (bHadComponent || bResetRetryTimer)
	{
		AmbienceAttempts = 0;
	}
	if (bResetRetryTimer)
	{
		NextAmbienceRetryTime = -10.f;
	}
	AmbienceCurrentVol = 0.f;
	LastAppliedAmbienceVol = -1.f;
	bAmbiencePaused = false;
}

void UHuntSoundComponent::UpdateAmbience(float Dt, const FVector& ListenerLoc, float Now)
{
	if (!AmbienceComponent) return;
	if (!AmbienceComponent->IsPlaying())
	{
		AmbienceComponent->DestroyComponent();
		AmbienceComponent = nullptr;
		AmbienceCurrentVol = 0.f;
		LastAppliedAmbienceVol = -1.f;
		bAmbiencePaused = false;
		return;
	}

	if (IsInRedrockCourt(ListenerLoc))
	{
		if (bAmbiencePaused || CachedAmbienceGain <= MinAudibleGain)
		{
			StopAmbience(/*bResetRetryTimer=*/false);
			return;
		}
		AmbienceCurrentVol = FMath::FInterpTo(AmbienceCurrentVol, 0.f, Dt, 8.f);
		if (AmbienceCurrentVol <= 0.002f)
		{
			StopAmbience(/*bResetRetryTimer=*/false);
		}
		else
		{
			const float AppliedVol = FMath::Max(MinActiveAmbienceVol, AmbienceCurrentVol * CachedAmbienceGain);
			if (!FMath::IsNearlyEqual(LastAppliedAmbienceVol, AppliedVol, 0.0001f))
			{
				AmbienceComponent->SetVolumeMultiplier(AppliedVol);
				LastAppliedAmbienceVol = AppliedVol;
			}
		}
		return;
	}

	const float TargetVol = (Now < AmbienceDuckUntil) ? AmbienceCombatVol : AmbienceCalmVol;
	const float Speed = (TargetVol < AmbienceCurrentVol) ? 6.f : 1.2f;
	AmbienceCurrentVol = FMath::FInterpTo(AmbienceCurrentVol, TargetVol, Dt, Speed);

	if (CachedAmbienceGain <= MinAudibleGain)
	{
		if (!bAmbiencePaused)
		{
			AmbienceComponent->SetPaused(true);
			bAmbiencePaused = true;
		}
		return;
	}

	const float AppliedVol = FMath::Max(MinActiveAmbienceVol, AmbienceCurrentVol * CachedAmbienceGain);
	if (bAmbiencePaused)
	{
		AmbienceComponent->SetVolumeMultiplier(AppliedVol);
		LastAppliedAmbienceVol = AppliedVol;
		AmbienceComponent->SetPaused(false);
		bAmbiencePaused = false;
	}
	else if (!FMath::IsNearlyEqual(LastAppliedAmbienceVol, AppliedVol, 0.0001f))
	{
		AmbienceComponent->SetVolumeMultiplier(AppliedVol);
		LastAppliedAmbienceVol = AppliedVol;
	}
}

void UHuntSoundComponent::DuckAmbience(float Now, float DurationSec)
{
	AmbienceDuckUntil = FMath::Max(AmbienceDuckUntil, Now + DurationSec);
}

void UHuntSoundComponent::StartBowDrawAudio(UWorld* World)
{
	StopBowDrawAudio(0.03f);
	if (!World || !BowDraw || bWasSuspended) return;
	const float ScaledVol = BowDrawBaseVol * CachedEffectsGain;
	if (ScaledVol <= MinAudibleGain) return;
	const float Pitch = Rng.FRandRange(0.96f, 1.02f);
	UAudioComponent* Comp = UGameplayStatics::SpawnSound2D(World, BowDraw, ScaledVol, Pitch, 0.f, LocalCombatConcurrency, false, true);
	if (Comp)
	{
		Comp->bIsUISound = false;
	}
	ActiveBowDrawAudio = Comp;
	LastAppliedBowDrawVol = ScaledVol;
}

void UHuntSoundComponent::StopBowDrawAudio(float FadeSec)
{
	if (UAudioComponent* Comp = Cast<UAudioComponent>(ActiveBowDrawAudio.Get()))
	{
		if (Comp->IsPlaying())
		{
			if (FadeSec > 0.f)
			{
				Comp->FadeOut(FadeSec, 0.f);
			}
			else
			{
				Comp->Stop();
			}
		}
	}
	ActiveBowDrawAudio.Reset();
	LastAppliedBowDrawVol = -1.f;
}

void UHuntSoundComponent::StartSecondaryChargeAudio(UWorld* World, ECalyxWeapon Weapon)
{
	StopSecondaryChargeAudio(0.03f);
	if (!World || !BowDraw || bWasSuspended) return;
	const bool bIsMaul = (Weapon == ECalyxWeapon::Maul);
	const float BaseVol = bIsMaul ? MaulChargeBaseVol : PulseChargeBaseVol;
	const float ScaledVol = BaseVol * CachedEffectsGain;
	if (ScaledVol <= MinAudibleGain) return;
	// Maul: deep weighty leather/haft gather; Pulse: crisp airy high focus draw.
	const float Pitch = bIsMaul ? Rng.FRandRange(0.72f, 0.78f) : Rng.FRandRange(1.26f, 1.34f);
	UAudioComponent* Comp = UGameplayStatics::SpawnSound2D(World, BowDraw, ScaledVol, Pitch, 0.f, LocalCombatConcurrency, false, true);
	if (Comp)
	{
		Comp->bIsUISound = false;
	}
	ActiveSecondaryChargeAudio = Comp;
	ActiveSecondaryChargeBaseVol = BaseVol;
	LastAppliedSecondaryChargeVol = ScaledVol;
}

void UHuntSoundComponent::StopSecondaryChargeAudio(float FadeSec)
{
	if (UAudioComponent* Comp = Cast<UAudioComponent>(ActiveSecondaryChargeAudio.Get()))
	{
		if (Comp->IsPlaying())
		{
			if (FadeSec > 0.f)
			{
				Comp->FadeOut(FadeSec, 0.f);
			}
			else
			{
				Comp->Stop();
			}
		}
	}
	ActiveSecondaryChargeAudio.Reset();
	LastAppliedSecondaryChargeVol = -1.f;
}

void UHuntSoundComponent::UpdateActiveEffects()
{
	if (UAudioComponent* Comp = Cast<UAudioComponent>(ActiveBowDrawAudio.Get()))
	{
		if (!Comp->IsPlaying())
		{
			ActiveBowDrawAudio.Reset();
			LastAppliedBowDrawVol = -1.f;
		}
		else
		{
			const float ScaledVol = BowDrawBaseVol * CachedEffectsGain;
			if (ScaledVol <= MinAudibleGain)
			{
				StopBowDrawAudio(0.f);
			}
			else if (!FMath::IsNearlyEqual(LastAppliedBowDrawVol, ScaledVol, 0.0005f))
			{
				Comp->SetVolumeMultiplier(ScaledVol);
				LastAppliedBowDrawVol = ScaledVol;
			}
		}
	}
	else
	{
		LastAppliedBowDrawVol = -1.f;
	}

	if (UAudioComponent* ChargeComp = Cast<UAudioComponent>(ActiveSecondaryChargeAudio.Get()))
	{
		if (!ChargeComp->IsPlaying())
		{
			ActiveSecondaryChargeAudio.Reset();
			LastAppliedSecondaryChargeVol = -1.f;
		}
		else
		{
			const float ScaledVol = ActiveSecondaryChargeBaseVol * CachedEffectsGain;
			if (ScaledVol <= MinAudibleGain)
			{
				StopSecondaryChargeAudio(0.f);
			}
			else if (!FMath::IsNearlyEqual(LastAppliedSecondaryChargeVol, ScaledVol, 0.0005f))
			{
				ChargeComp->SetVolumeMultiplier(ScaledVol);
				LastAppliedSecondaryChargeVol = ScaledVol;
			}
		}
	}
	else
	{
		LastAppliedSecondaryChargeVol = -1.f;
	}
}

void UHuntSoundComponent::ResetSessionState()
{
	UWorld* World = GetWorld();
	if (ActorSpawnedHandle.IsValid())
	{
		if (World)
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		}
		ActorSpawnedHandle.Reset();
	}
	StopAmbience(/*bResetRetryTimer=*/true);
	StopBowDrawAudio(0.f);
	StopSecondaryChargeAudio(0.f);
	RestoreAudioDeviceVolume(World);
	bWasSuspended = false;
	bWasLocallyControlled = false;
	bInitialized = false;
	bPlayerCompSeeded = false;
	bSupportCompSeeded = false;
	AmbienceDuckUntil = -10.f;
	bPrevBowDraw = false;
	bFullDrawCued = false;
	PeakDrawAlpha = 0.f;
	bPrevSecondaryCharge = false;
	PeakSecondaryCharge = 0.f;
	SecondaryChargeWeapon = ECalyxWeapon::Maul;
	ActiveChannelAction = ECalAction::None;
	ActiveChannelStartTime = -10.f;
	bChannelMidCuePlayed = false;
	bPrevGuarding = false;
	PrevCombatCharge = 0;
	bPendingPilotBowRelease = false;
	bPrevDodging = false;
	AirTime = 0.f;
	PrevPlayerSalvage = 0;
	bPrevDowned = false;
	bPrevRescuing = false;
	bPrevInRescueChannel = false;
	PrevPassageTime = -1000.0;
	PrevSupportShield = 0;
	bPrevSupportBeacon = false;
	PrevCleanseSerial = 0;
	PrevShieldAbsorbSerial = 0;
	PrevSupportReceiptSerial = 0;
	PrevRescueTarget.Reset();
	CachedPlayerComp.Reset();
	CachedSupportComp.Reset();
	TrackedHounds.Reset();
	TrackedMachines.Reset();
	TrackedBulls.Reset();
	TrackedDummies.Reset();
	TrackedPosts.Reset();
	TrackedRemotes.Reset();
}

void UHuntSoundComponent::OnWorldActorSpawned(AActor* SpawnedActor)
{
	if (!bWasLocallyControlled || bWasSuspended || !SpawnedActor) return;
	if (Cast<AReachMachine>(SpawnedActor))
	{
		// Leave bSeeded = false so the first tick after initial property replication seeds
		// current state silently and skips any late-join combat history.
		TrackedMachines.FindOrAdd(SpawnedActor);
	}
	else if (Cast<ABellowBull>(SpawnedActor))
	{
		TrackedBulls.FindOrAdd(SpawnedActor);
	}
}

void UHuntSoundComponent::Play2DCue(UWorld* World, USoundWave* Wave, float Volume, float Pitch, USoundConcurrency* Concurrency)
{
	if (!World || !Wave || bWasSuspended) return;
	const float ScaledVol = Volume * CachedEffectsGain;
	if (ScaledVol <= MinAudibleGain) return;
	UGameplayStatics::PlaySound2D(World, Wave, ScaledVol, Pitch, 0.f, Concurrency, GetOwner(), false);
}

void UHuntSoundComponent::PlaySpatialCue(UWorld* World, USoundWave* Wave, const FVector& Location, float Volume, float Pitch, USoundConcurrency* Concurrency)
{
	if (!World || !Wave || bWasSuspended) return;
	const float ScaledVol = Volume * CachedEffectsGain;
	if (ScaledVol <= MinAudibleGain) return;
	UGameplayStatics::PlaySoundAtLocation(World, Wave, Location, ScaledVol, Pitch, 0.f, WorldAttenuation, Concurrency);
}

void UHuntSoundComponent::PlayBossCue(UWorld* World, USoundWave* Wave, const FVector& Location, float Volume, float Pitch)
{
	if (!World || !Wave || bWasSuspended) return;
	const float ScaledVol = Volume * CachedEffectsGain;
	if (ScaledVol <= MinAudibleGain) return;
	UGameplayStatics::PlaySoundAtLocation(World, Wave, Location, ScaledVol, Pitch, 0.f, BossAttenuation, CombatConcurrency);
}

float UHuntSoundComponent::ComputeWorldOverlapScale(float Now) const
{
	// Gently trim gain (~-1.4 dB) when world combat cues arrive back-to-back so crowded fights stay calm.
	return (Now - LastWorldCombatCueTime) < 0.25f ? 0.85f : 1.0f;
}

bool UHuntSoundComponent::HasRecentLocalImpactOn(const ACalyxCharacter* OwnerChar, const AActor* Target, float Now) const
{
	if (!OwnerChar || !Target) return false;
	const TArray<FCalyxImpact>& Impacts = OwnerChar->RecentImpacts();
	for (int32 I = Impacts.Num() - 1; I >= 0; --I)
	{
		const FCalyxImpact& Imp = Impacts[I];
		if ((Now - Imp.When) > 0.22f) break;
		if (Imp.Target.Get() == Target) return true;
	}
	return false;
}

float UHuntSoundComponent::GlancingScale(const ACalyxCharacter* OwnerChar, const AActor* Target, float Now) const
{
	return CalyxMachines::GapBetween(Target, OwnerChar).PlayerDamage < 1.f && HasRecentLocalImpactOn(OwnerChar, Target, Now) ? 0.72f : 1.0f;
}

void UHuntSoundComponent::PlayDropCueAt(const FVector& WorldLocation)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || IsRunningDedicatedServer()) return;
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (!OwnerChar || !OwnerChar->IsLocallyControlled()) return;
	if (CalyxPrefs::Suspended(World) || bWasSuspended) return;
	RefreshPreferences(World);
	if (CachedEffectsGain <= MinAudibleGain) return;
	LoadAssetsAndMix();
	const float Now = World->GetTimeSeconds();
	if (Now - LastMantleDropTime < 0.25f) return;
	LastMantleDropTime = Now;
	PlaySpatialCue(World, MantleDrop, WorldLocation, 0.40f, Rng.FRandRange(0.97f, 1.03f), CombatConcurrency);
}

UHuntSoundComponent::EStepSurface UHuntSoundComponent::DetectStepSurface(const ACalyxCharacter* OwnerChar) const
{
	if (!OwnerChar) return EStepSurface::Grass;

	const FVector Loc = OwnerChar->GetActorLocation();

	// 0. Redrock court far east of the Reach: dry dressed stone everywhere inside the 32 m court.
	if (IsInRedrockCourt(Loc))
	{
		return EStepSurface::WorkshopStone;
	}

	const FVector2D XY(Loc.X, Loc.Y);
	const UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement();

	float FeetZ = static_cast<float>(Loc.Z) - OwnerChar->GetSimpleCollisionHalfHeight();
	const UPrimitiveComponent* FloorComp = nullptr;
	if (Move && Move->CurrentFloor.bBlockingHit)
	{
		FeetZ = static_cast<float>(Move->CurrentFloor.HitResult.ImpactPoint.Z);
		FloorComp = Move->CurrentFloor.HitResult.GetComponent();
	}

	const bool bOutsideClearing = XY.SizeSquared() > ClearingFlatRadiusSq;

	// 1. Creek shallow water (bed dips below WaterLevel = -95 cm; ford stone tops sit at -68 cm so stay dry).
	if (bOutsideClearing && FeetZ <= CreekWadeSurfaceZ)
	{
		return EStepSurface::Creek;
	}

	// 2. Workshop stone terrace, stairs, ford blocks, relay plinth, and aqueduct masonry.
	if (FloorComp)
	{
		if (FloorComp->ComponentHasTag(CalyxFooting::TreadTag()))
		{
			return EStepSurface::WorkshopStone;
		}
		const FString CompName = FloorComp->GetName();
		if (CompName.StartsWith(TEXT("WeaverSolid")) || CompName.StartsWith(TEXT("ReachSolid")))
		{
			return EStepSurface::WorkshopStone;
		}
	}

	// 3. Creek shingle banks just above water level use packed gravel trail grit.
	if (bOutsideClearing && FeetZ < CreekBankGravelZ)
	{
		return EStepSurface::Trail;
	}

	// 4. Approach trail, worn clearing ring, and trodden paths to ford / workshop / aqueduct.
	if (ReachTrailWeight(XY) > 0.48f)
	{
		return EStepSurface::Trail;
	}

	// 5. Meadow turf everywhere else on ReachGround.
	return EStepSurface::Grass;
}

void UHuntSoundComponent::PlayStepForSurface(UWorld* World, EStepSurface Surface, bool bLanding, float IntensityAlpha)
{
	USoundWave* Wave = nullptr;
	float BaseVol = 0.22f;
	float BasePitch = 1.0f;

	switch (Surface)
	{
	case EStepSurface::Creek:
		if (StepGrass.Num() > 0)
		{
			// Soft damped swish for creek wading using approved short-grass waves (no drum thumps).
			Wave = StepGrass[GrassBag.Next(StepGrass.Num(), Rng)];
			BaseVol = bLanding ? FMath::Lerp(0.23f, 0.31f, IntensityAlpha) : FMath::Lerp(0.18f, 0.24f, IntensityAlpha);
			BasePitch = bLanding ? FMath::Lerp(0.80f, 0.74f, IntensityAlpha) : FMath::Lerp(0.79f, 0.85f, IntensityAlpha);
		}
		break;

	case EStepSurface::WorkshopStone:
		if (StepTrail.Num() > 0)
		{
			// Crisp, light grit on dressed stone (workshop, masonry, Redrock court) without low-end drumminess.
			Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
			BaseVol = bLanding ? FMath::Lerp(0.22f, 0.28f, IntensityAlpha) : FMath::Lerp(0.17f, 0.24f, IntensityAlpha);
			BasePitch = bLanding ? FMath::Lerp(1.10f, 1.03f, IntensityAlpha) : FMath::Lerp(1.12f, 1.19f, IntensityAlpha);
		}
		break;

	case EStepSurface::Trail:
		if (StepTrail.Num() > 0)
		{
			Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
			BaseVol = bLanding ? FMath::Lerp(0.23f, 0.31f, IntensityAlpha) : FMath::Lerp(0.19f, 0.26f, IntensityAlpha);
			BasePitch = bLanding ? FMath::Lerp(0.95f, 0.88f, IntensityAlpha) : FMath::Lerp(0.95f, 1.03f, IntensityAlpha);
		}
		break;

	case EStepSurface::Grass:
	default:
		if (StepGrass.Num() > 0)
		{
			Wave = StepGrass[GrassBag.Next(StepGrass.Num(), Rng)];
			BaseVol = bLanding ? FMath::Lerp(0.24f, 0.32f, IntensityAlpha) : FMath::Lerp(0.19f, 0.27f, IntensityAlpha);
			BasePitch = bLanding ? FMath::Lerp(0.96f, 0.89f, IntensityAlpha) : FMath::Lerp(0.96f, 1.03f, IntensityAlpha);
		}
		break;
	}

	if (!Wave)
	{
		if (StepGrass.Num() > 0) Wave = StepGrass[GrassBag.Next(StepGrass.Num(), Rng)];
		else if (StepTrail.Num() > 0) Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
	}
	if (!Wave) return;

	const float Vol = BaseVol * Rng.FRandRange(0.94f, 1.06f);
	const float Pitch = BasePitch * Rng.FRandRange(0.97f, 1.03f);
	Play2DCue(World, Wave, Vol, Pitch, FootstepConcurrency);
}

void UHuntSoundComponent::SeedInitialState(UWorld* World, ACalyxCharacter* OwnerChar, float Now, bool bSetPossessionGrace)
{
	bInitialized = true;
	if (bSetPossessionGrace)
	{
		LocalControlGraceUntil = Now + PossessionSyncGraceSec;
	}

	bPrevLeftPlanted = OwnerChar->PoseReport.bLeftPlanted;
	bPrevRightPlanted = OwnerChar->PoseReport.bRightPlanted;
	bPrevFalling = OwnerChar->GetCharacterMovement() ? OwnerChar->GetCharacterMovement()->IsFalling() : false;
	bPrevDodging = OwnerChar->IsDodging();
	AirTime = 0.f;

	PrevWeapon = OwnerChar->Weapon;
	PrevLocalAttackSerial = OwnerChar->LastAttack.Serial;
	PrevAttackTime = OwnerChar->PoseInput.AttackTime;
	bPendingPilotBowRelease = false;
	WaitingCue = ECalAction::None;
	ActiveChannelAction = ECalAction::None;
	ActiveChannelStartTime = -10.f;
	bChannelMidCuePlayed = false;

	if (!OwnerChar->IsPracticePilot() && OwnerChar->Combat)
	{
		bPrevBowDraw = OwnerChar->Combat->IsDrawing();
		PeakDrawAlpha = bPrevBowDraw ? OwnerChar->Combat->Draw01() : 0.f;
		bFullDrawCued = PeakDrawAlpha >= CalyxPacing::Get().FullDrawAt;
		bPrevSecondaryCharge = OwnerChar->Combat->IsSecondaryCharging();
		PeakSecondaryCharge = bPrevSecondaryCharge ? OwnerChar->Combat->SecondaryCharge01() : 0.f;
		SecondaryChargeWeapon = OwnerChar->Weapon;
		bPrevGuarding = OwnerChar->Combat->IsGuarding();
		PrevCombatCharge = OwnerChar->Combat->Charge();
	}
	else
	{
		bPrevBowDraw = (OwnerChar->Weapon == ECalyxWeapon::Bow) && (OwnerChar->bAiming || OwnerChar->PoseInput.Draw > 0.25f);
		PeakDrawAlpha = 0.f;
		bFullDrawCued = false;
		bPrevSecondaryCharge = false;
		PeakSecondaryCharge = 0.f;
		SecondaryChargeWeapon = ECalyxWeapon::Maul;
		bPrevGuarding = false;
		PrevCombatCharge = 0;
	}

	bPlayerCompSeeded = false;
	CachedPlayerComp.Reset();
	PrevRescueTarget.Reset();
	if (UHuntPlayerComponent* PlayerComp = OwnerChar->FindComponentByClass<UHuntPlayerComponent>())
	{
		CachedPlayerComp = PlayerComp;
		PrevPlayerHp = PlayerComp->Hp;
		PrevPlayerSalvage = PlayerComp->Salvage;
		bPrevHasMantle = PlayerComp->bHasMantle;
		bPrevEquipped = PlayerComp->bEquipped;
		bPrevDowned = PlayerComp->IsDowned();
		bPrevRescuing = PlayerComp->IsRescuing();
		bPrevInRescueChannel = bPrevRescuing || PlayerComp->IsBeingRevived();
		PrevRescueTarget = bPrevRescuing ? PlayerComp->GetRescueTarget() : nullptr;
		PrevPassageTime = PlayerComp->Passage.LastPassageTime;
		bPlayerCompSeeded = true;
	}

	bSupportCompSeeded = false;
	CachedSupportComp.Reset();
	if (UCalyxSupportComponent* SupportComp = OwnerChar->Support
		? OwnerChar->Support.Get()
		: OwnerChar->FindComponentByClass<UCalyxSupportComponent>())
	{
		CachedSupportComp = SupportComp;
		PrevSupportShield = SupportComp->Shield();
		bPrevSupportBeacon = SupportComp->HasBeacon();
		PrevCleanseSerial = SupportComp->CleanseCueSerial();
		PrevShieldAbsorbSerial = SupportComp->ShieldAbsorbCueSerial();
		const TArray<FCalyxSupportReceipt>& Receipts = SupportComp->RecentReceipts();
		PrevSupportReceiptSerial = Receipts.Num() > 0 ? Receipts.Last().Serial : 0u;
		bSupportCompSeeded = true;
	}

	TrackedHounds.Reset();
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		AScrapHound* Hound = *It;
		if (!Hound) continue;
		FHoundAudioState& S = TrackedHounds.FindOrAdd(Hound);
		S.Hp = Hound->Hp;
		S.JawHp = Hound->JawHp;
		S.bDead = Hound->IsDead();
		S.bWindupPlayed = Hound->Windup01() >= 0.08f;
	}

	// Seed existing Fanear / Sower machines and Alpha Bellow-Bull once, then receive late-replicated
	// actors via OnWorldActorSpawned so TickReachMachines / TickBellowBulls never run per-frame iterators.
	TrackedMachines.Reset();
	for (TActorIterator<AReachMachine> It(World); It; ++It)
	{
		AReachMachine* Machine = *It;
		if (!Machine) continue;
		FReachMachineAudioState& S = TrackedMachines.FindOrAdd(Machine);
		S.bSeeded = true;
		S.LastHitSerial = Machine->LastHitSerial();
		S.LastFuelBurstSerial = Machine->FuelBurstSerial();
		S.Epoch = Machine->Epoch();
		S.BrokenMask = Machine->BrokenMask();
		S.PrevPhase = static_cast<uint8>(Machine->Phase());
		S.bDead = Machine->IsDead();
		S.bFuelFuseLit = Machine->IsFuelFuseLit();
	}

	TrackedBulls.Reset();
	for (TActorIterator<ABellowBull> It(World); It; ++It)
	{
		ABellowBull* Bull = *It;
		if (!Bull) continue;
		FBullAudioState& S = TrackedBulls.FindOrAdd(Bull);
		S.bSeeded = true;
		S.LastHitSerial = Bull->LastHitSerial();
		S.Epoch = Bull->Epoch();
		S.LastCastSerial = Bull->CastGeometry().Serial;
		S.BrokenMask = Bull->BrokenMask();
		S.PrevPhase = static_cast<uint8>(Bull->Phase());
		S.bDead = Bull->IsDead();
	}

	if (!ActorSpawnedHandle.IsValid())
	{
		ActorSpawnedHandle = World->AddOnActorSpawnedHandler(
			FOnActorSpawned::FDelegate::CreateUObject(this, &UHuntSoundComponent::OnWorldActorSpawned));
	}

	TrackedDummies.Reset();
	for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
	{
		ACalyxTrainingDummy* Dummy = *It;
		if (!Dummy) continue;
		FDummyAudioState& S = TrackedDummies.FindOrAdd(Dummy);
		S.LastHitId = Dummy->GetLastHitId();
		S.LastPulseSerial = Dummy->GetLastPulseSerial();
		S.Epoch = Dummy->Epoch();
		S.bDown = Dummy->IsDown();
		S.bWindupPlayed = Dummy->IsWindingUp();
	}

	TrackedPosts.Reset();
	for (TActorIterator<ACalyxPost> It(World); It; ++It)
	{
		if (ACalyxPost* Post = *It)
		{
			TrackedPosts.FindOrAdd(Post).Hp = Post->Hp;
		}
	}

	TrackedRemotes.Reset();
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Other = *It;
		if (!Other || Other == OwnerChar) continue;
		FRemoteAudioState& S = TrackedRemotes.FindOrAdd(Other);
		S.AttackSerial = Other->LastAttack.Serial;
		if (const UCalyxSupportComponent* RemoteSupport = Other->Support)
		{
			S.CircleSerial = RemoteSupport->CircleSerial();
			S.PurgeSerial = RemoteSupport->PurgeCueSerial();
			S.BeaconSerial = RemoteSupport->BeaconCueSerial();
		}
	}
}

void UHuntSoundComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || IsRunningDedicatedServer())
	{
		SetComponentTickEnabled(false);
		return;
	}

	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	const bool bNowLocal = OwnerChar && OwnerChar->IsLocallyControlled();
	if (!bNowLocal)
	{
		// Only the single locally controlled character plays audio (prevents 20-layer crowd audio).
		// Reset cleanly if we lose control so a returning guest re-seeds cleanly on re-possession.
		if (bWasLocallyControlled || AmbienceComponent || bInitialized || bWasSuspended || bAudioDeviceMutedBySuspend)
		{
			ResetSessionState();
		}
		return;
	}

	LoadAssetsAndMix();
	RefreshPreferences(World);
	const float Now = World->GetTimeSeconds();
	const FVector ListenerLoc = OwnerChar->GetActorLocation();
	const bool bSuspended = CalyxPrefs::Suspended(World);

	if (!bWasLocallyControlled || !bInitialized)
	{
		bWasLocallyControlled = true;
		SeedInitialState(World, OwnerChar, Now, /*bSetPossessionGrace=*/true);
		if (bSuspended)
		{
			EnterSuspend(World);
		}
		else
		{
			RestoreAudioDeviceVolume(World);
			StartAmbience(World, ListenerLoc, Now);
		}
		return;
	}

	if (bSuspended)
	{
		if (!bWasSuspended)
		{
			EnterSuspend(World);
		}
		return;
	}

	if (bWasSuspended)
	{
		ExitSuspend(World, OwnerChar, ListenerLoc, Now);
		return;
	}

	if (AmbienceComponent && !AmbienceComponent->IsPlaying())
	{
		AmbienceComponent->DestroyComponent();
		AmbienceComponent = nullptr;
		AmbienceCurrentVol = 0.f;
		LastAppliedAmbienceVol = -1.f;
		bAmbiencePaused = false;
	}

	if (!AmbienceComponent && AmbienceForest && CachedAmbienceGain > MinAudibleGain && !IsInRedrockCourt(ListenerLoc)
		&& AmbienceAttempts < MaxAmbienceAttempts && Now >= NextAmbienceRetryTime)
	{
		StartAmbience(World, ListenerLoc, Now);
	}

	UpdateActiveEffects();

	// Local locomotion and foreground cues always evaluate before world/remote audio.
	TickLocalLocomotion(World, OwnerChar, Dt, Now);
	TickLocalWeapons(World, OwnerChar, Now);
	TickPlayerComponent(World, OwnerChar, Now);
	TickSupportComponent(World, OwnerChar, Now);
	TickScrapHounds(World, OwnerChar, ListenerLoc, Now);
	TickReachMachines(World, OwnerChar, ListenerLoc, Now);
	TickBellowBulls(World, OwnerChar, ListenerLoc, Now);
	TickTrainingDummies(World, OwnerChar, ListenerLoc, Now);
	TickPracticePosts(World, ListenerLoc, Now);
	TickRemotePlayers(World, OwnerChar, ListenerLoc, Now);
	UpdateAmbience(Dt, ListenerLoc, Now);

	if (Now >= NextPruneTime)
	{
		NextPruneTime = Now + 5.f;
		for (auto It = TrackedHounds.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		for (auto It = TrackedMachines.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		for (auto It = TrackedBulls.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		for (auto It = TrackedDummies.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		for (auto It = TrackedPosts.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		for (auto It = TrackedRemotes.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}
}

void UHuntSoundComponent::TickLocalLocomotion(UWorld* World, ACalyxCharacter* OwnerChar, float Dt, float Now)
{
	const UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement();
	const bool bFalling = Move ? Move->IsFalling() : false;
	const bool bDodging = OwnerChar->IsDodging();
	const float Speed2D = OwnerChar->GetVelocity().Size2D();
	const FCalyxPoseReport& Pose = OwnerChar->PoseReport;

	// Single understated cloth burst on dodge start; suppress footsteps during the dodge roll.
	if (bDodging && !bPrevDodging && (Now - LastDodgeTime) >= 0.55f)
	{
		LastDodgeTime = Now;
		LastStepTime = Now;
		Play2DCue(World, BowDraw, 0.20f, Rng.FRandRange(1.22f, 1.30f), FootstepConcurrency);
	}

	if (bFalling)
	{
		AirTime += Dt;
	}
	else if (bPrevFalling)
	{
		// Single soft landing when touching down from a real jump/drop.
		if (AirTime >= 0.16f && (Now - LastLandTime) >= 0.34f)
		{
			LastLandTime = Now;
			LastStepTime = Now;
			const float AirScale = FMath::Clamp((AirTime - 0.16f) / 0.55f, 0.f, 1.f);
			PlayStepForSurface(World, DetectStepSurface(OwnerChar), true, AirScale);
		}
		AirTime = 0.f;
	}
	else
	{
		AirTime = 0.f;
	}

	const bool bLeftPlant = Pose.bLeftPlanted && !bPrevLeftPlanted;
	const bool bRightPlant = Pose.bRightPlanted && !bPrevRightPlanted;

	// Trigger steps only on clear moving foot contacts, with generous cooldown to prevent drumming.
	if (!bFalling && !bDodging && (bLeftPlant || bRightPlant) && Speed2D >= 90.f && Pose.MoveWeight >= 0.32f)
	{
		const EStepSurface Surface = DetectStepSurface(OwnerChar);
		const float SpeedAlpha = FMath::Clamp((Speed2D - 180.f) / 480.f, 0.f, 1.f);
		const float MinGap = (Surface == EStepSurface::Creek)
			? FMath::Lerp(0.38f, 0.30f, SpeedAlpha)
			: FMath::Lerp(0.34f, 0.25f, SpeedAlpha);
		if ((Now - LastStepTime) >= MinGap)
		{
			LastStepTime = Now;
			PlayStepForSurface(World, Surface, false, SpeedAlpha);
		}
	}

	bPrevFalling = bFalling;
	bPrevDodging = bDodging;
	bPrevLeftPlanted = Pose.bLeftPlanted;
	bPrevRightPlanted = Pose.bRightPlanted;
}

void UHuntSoundComponent::PlayLocalCombatAction(UWorld* World, ECalAction Action, float DrawAlpha, bool bEmpowered, float Now)
{
	switch (Action)
	{
	// ---- Arc-Spear & Kinetic Shield (Vanguard) ----
	case ECalAction::Thrust1:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			Play2DCue(World, Wave, 0.29f, Rng.FRandRange(1.00f, 1.06f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.85f);
		}
		break;

	case ECalAction::Thrust2:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			Play2DCue(World, Wave, 0.31f, Rng.FRandRange(1.06f, 1.12f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.85f);
		}
		break;

	case ECalAction::Thrust3:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			Play2DCue(World, Wave, 0.36f, Rng.FRandRange(0.87f, 0.93f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.05f);
		}
		break;

	case ECalAction::Lunge:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			Play2DCue(World, Wave, 0.36f, Rng.FRandRange(0.90f, 0.96f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.0f);
		}
		break;

	case ECalAction::Taunt:
		if (HoundHits.Num() > 0)
		{
			// Grounded low brace/pulse; intentionally avoids HoundTelegraph so it never mimics an enemy warning.
			Play2DCue(World, HoundHits[0], 0.28f, Rng.FRandRange(0.72f, 0.78f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.0f);
		}
		break;

	case ECalAction::Slam:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			const float Vol = bEmpowered ? 0.42f : 0.37f;
			Play2DCue(World, Wave, Vol, Rng.FRandRange(0.76f, 0.82f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.15f);
		}
		break;

	case ECalAction::Dome:
		if (MantleDrop)
		{
			Play2DCue(World, MantleDrop, 0.30f, Rng.FRandRange(0.78f, 0.84f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.05f);
		}
		break;

	// ---- Hunter Bow (Precision) ----
	case ECalAction::Arrow:
		if (BowReleases.Num() > 0)
		{
			const float T = FMath::Clamp(DrawAlpha, 0.f, 1.f);
			const float Vol = FMath::Lerp(0.27f, 0.36f, T);
			const float Pitch = FMath::Lerp(1.07f, 0.95f, T) * Rng.FRandRange(0.97f, 1.03f);
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, Vol, Pitch, LocalCombatConcurrency);
			DuckAmbience(Now, 0.95f);
		}
		break;

	case ECalAction::Fire:
		if (BowReleases.Num() > 0)
		{
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.36f, Rng.FRandRange(0.88f, 0.94f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.0f);
		}
		break;

	case ECalAction::Frost:
		if (BowReleases.Num() > 0)
		{
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.34f, Rng.FRandRange(1.08f, 1.14f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.0f);
		}
		break;

	case ECalAction::Tear:
		if (BowReleases.Num() > 0)
		{
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.38f, Rng.FRandRange(0.96f, 1.02f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.1f);
		}
		break;

	case ECalAction::Volley:
		if (BowReleases.Num() > 0)
		{
			// Single crisp loose for the 3-arrow fan instead of 3 stacked snaps.
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.36f, Rng.FRandRange(1.02f, 1.08f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.05f);
		}
		break;

	// ---- Shock-Maul (Bruiser): deep weighty arcs, restrained Overdrive spark ----
	case ECalAction::MaulSwing:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			const float Vol = bEmpowered ? 0.36f : 0.33f;
			const float Pitch = bEmpowered ? Rng.FRandRange(0.72f, 0.78f) : Rng.FRandRange(0.68f, 0.74f);
			Play2DCue(World, Wave, Vol, Pitch, LocalCombatConcurrency);
			DuckAmbience(Now, 0.95f);
		}
		break;

	case ECalAction::MaulSmash:
		if (SpearAttacks.Num() > 0)
		{
			const float T = FMath::Clamp(DrawAlpha, 0.f, 1.f);
			const float Vol = FMath::Min(0.43f, FMath::Lerp(0.34f, 0.42f, T) + (bEmpowered ? 0.02f : 0.f));
			const float Pitch = FMath::Lerp(0.66f, 0.58f, T) * Rng.FRandRange(0.97f, 1.03f);
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			Play2DCue(World, Wave, Vol, Pitch, LocalCombatConcurrency);
			DuckAmbience(Now, 1.15f);
		}
		break;

	case ECalAction::Cleave:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			const float Vol = bEmpowered ? 0.40f : 0.38f;
			const float Pitch = bEmpowered ? Rng.FRandRange(0.65f, 0.71f) : Rng.FRandRange(0.60f, 0.66f);
			Play2DCue(World, Wave, Vol, Pitch, LocalCombatConcurrency);
			DuckAmbience(Now, 1.15f);
		}
		break;

	case ECalAction::Whirlwind:
		if (SpearAttacks.Num() > 0)
		{
			// Single opening spin whoosh; TickLocalWeapons adds at most one softer mid-spin breath.
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			const float Vol = bEmpowered ? 0.36f : 0.34f;
			const float Pitch = bEmpowered ? Rng.FRandRange(0.76f, 0.82f) : Rng.FRandRange(0.72f, 0.78f);
			Play2DCue(World, Wave, Vol, Pitch, LocalCombatConcurrency);
			DuckAmbience(Now, 1.35f);
		}
		break;

	case ECalAction::Leap:
		if (SpearAttacks.Num() > 0)
		{
			USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			const float Vol = bEmpowered ? 0.39f : 0.36f;
			Play2DCue(World, Wave, Vol, Rng.FRandRange(0.78f, 0.84f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.20f);
		}
		break;

	case ECalAction::Overdrive:
		if (HoundJawHit)
		{
			// Crisp high-voltage activation spark only (zero 6 s background drone, never HoundTelegraph).
			Play2DCue(World, HoundJawHit, 0.28f, Rng.FRandRange(1.22f, 1.28f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.00f);
		}
		break;

	// ---- Pulse Staff (Control): crisp mid-high energy snaps, calm elemental separation ----
	case ECalAction::PulseBolt:
		if (BowReleases.Num() > 0)
		{
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.26f, Rng.FRandRange(1.26f, 1.34f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.75f);
		}
		break;

	case ECalAction::PulseLob:
		if (BowReleases.Num() > 0)
		{
			const float T = FMath::Clamp(DrawAlpha, 0.f, 1.f);
			const float Vol = FMath::Lerp(0.28f, 0.36f, T);
			const float Pitch = FMath::Lerp(1.22f, 1.08f, T) * Rng.FRandRange(0.97f, 1.03f);
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, Vol, Pitch, LocalCombatConcurrency);
			DuckAmbience(Now, 0.95f);
		}
		break;

	case ECalAction::Blaze:
		if (BowReleases.Num() > 0)
		{
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.34f, Rng.FRandRange(0.82f, 0.88f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.00f);
		}
		break;

	case ECalAction::Tether:
		if (HoundJawHit)
		{
			// Taut electric bind snap without mimicking enemy servo warnings.
			Play2DCue(World, HoundJawHit, 0.30f, Rng.FRandRange(1.16f, 1.22f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.00f);
		}
		break;

	case ECalAction::Nova:
		if (MantleDrop)
		{
			// Bright crystalline frost burst distinct from Dome (0.81) and Circle (0.93).
			Play2DCue(World, MantleDrop, 0.34f, Rng.FRandRange(1.28f, 1.34f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.10f);
		}
		break;

	case ECalAction::Beam:
		if (BowReleases.Num() > 0)
		{
			// Single crisp focus release at beam start; never ticks per frame or per 0.2 s damage pulse.
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.32f, Rng.FRandRange(1.32f, 1.38f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.40f);
		}
		break;

	// ---- Mender's Staff (Support): warm organic clasps and soft unobtrusive chimes ----
	case ECalAction::MenderBolt:
		if (BowReleases.Num() > 0)
		{
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.24f, Rng.FRandRange(1.12f, 1.18f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.65f);
		}
		break;

	case ECalAction::HealBeam:
		if (MantleEquip)
		{
			// Single warm channel onset; never ticks per 0.25 s heal pulse.
			Play2DCue(World, MantleEquip, 0.24f, Rng.FRandRange(1.12f, 1.18f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.85f);
		}
		break;

	case ECalAction::Circle:
		if (MantleDrop)
		{
			// Grounded restorative zone chime on deploy only (zero per-pulse ticks).
			Play2DCue(World, MantleDrop, 0.30f, Rng.FRandRange(0.90f, 0.96f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.90f);
		}
		break;

	case ECalAction::Purge:
		if (MantleDrop)
		{
			Play2DCue(World, MantleDrop, 0.34f, Rng.FRandRange(1.12f, 1.18f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.00f);
		}
		break;

	case ECalAction::Mark:
		if (WeaponSwap)
		{
			// Delicate crisp targeting clasp (zero damage, zero spam).
			Play2DCue(World, WeaponSwap, 0.26f, Rng.FRandRange(1.32f, 1.38f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.70f);
		}
		break;

	case ECalAction::Beacon:
		if (MantleDrop)
		{
			// Warm resonant ward/beacon chime.
			Play2DCue(World, MantleDrop, 0.34f, Rng.FRandRange(1.04f, 1.10f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.05f);
		}
		break;

	default:
		break;
	}
}

void UHuntSoundComponent::TickLocalWeapons(UWorld* World, ACalyxCharacter* OwnerChar, float Now)
{
	if (OwnerChar->IsPracticePilot() || !OwnerChar->Combat)
	{
		TickLegacyPilotWeapons(World, OwnerChar, Now);
		return;
	}

	const UCalyxCombatComponent* Combat = OwnerChar->Combat;
	const bool bInGrace = (Now < LocalControlGraceUntil);

	// 1. Weapon swap (subtle role weight pitch while keeping Spear/Bow exact).
	bool bSwappedThisTick = false;
	if (OwnerChar->Weapon != PrevWeapon)
	{
		PrevWeapon = OwnerChar->Weapon;
		bSwappedThisTick = true;
		StopBowDrawAudio(0.04f);
		StopSecondaryChargeAudio(0.04f);
		PeakDrawAlpha = 0.f;
		bFullDrawCued = false;
		PeakSecondaryCharge = 0.f;
		ActiveChannelAction = ECalAction::None;
		bChannelMidCuePlayed = false;
		if (!bInGrace && (Now - LastSwapTime) >= 0.25f)
		{
			LastSwapTime = Now;
			float SwapPitch = Rng.FRandRange(0.97f, 1.04f);
			if (OwnerChar->Weapon == ECalyxWeapon::Maul)
			{
				SwapPitch = Rng.FRandRange(0.84f, 0.90f);
			}
			else if (OwnerChar->Weapon == ECalyxWeapon::Pulse)
			{
				SwapPitch = Rng.FRandRange(1.05f, 1.11f);
			}
			else if (OwnerChar->Weapon == ECalyxWeapon::Mender)
			{
				SwapPitch = Rng.FRandRange(1.09f, 1.15f);
			}
			Play2DCue(World, WeaponSwap, 0.24f, SwapPitch, LocalCombatConcurrency);
		}
	}

	// 2a. Real bow draw start and one full-draw catch (never repeats while held).
	const bool bDrawing = Combat->IsDrawing();
	const float CurDraw = bDrawing ? Combat->Draw01() : 0.f;
	if (bDrawing && !bPrevBowDraw)
	{
		PeakDrawAlpha = CurDraw;
		bFullDrawCued = (CurDraw >= CalyxPacing::Get().FullDrawAt);
		if ((Now - LastBowDrawTime) >= 0.30f)
		{
			LastBowDrawTime = Now;
			StartBowDrawAudio(World);
		}
	}
	else if (bDrawing && bPrevBowDraw)
	{
		PeakDrawAlpha = FMath::Max(PeakDrawAlpha, CurDraw);
		if (!bFullDrawCued && CurDraw >= CalyxPacing::Get().FullDrawAt)
		{
			// From here the arrow strikes weak points and tears parts. A short bright catch over the creak, always the same pitch, so the ear learns it.
			bFullDrawCued = true;
			StopBowDrawAudio(0.06f);
			Play2DCue(World, WeaponSwap, 0.30f, 1.62f, LocalCombatConcurrency);
			Play2DCue(World, BowDraw, 0.14f, 1.22f, LocalCombatConcurrency);
		}
	}

	// 2b. Secondary press-hold-release charge for Shock-Maul Smash and Pulse Staff Lob.
	const bool bCharging = Combat->IsSecondaryCharging();
	const float CurCharge = bCharging ? Combat->SecondaryCharge01() : 0.f;
	if (bCharging && !bPrevSecondaryCharge)
	{
		PeakSecondaryCharge = CurCharge;
		SecondaryChargeWeapon = OwnerChar->Weapon;
		if ((Now - LastSecondaryChargeTime) >= 0.30f)
		{
			LastSecondaryChargeTime = Now;
			StartSecondaryChargeAudio(World, OwnerChar->Weapon);
		}
	}
	else if (bCharging && bPrevSecondaryCharge)
	{
		PeakSecondaryCharge = FMath::Max(PeakSecondaryCharge, CurCharge);
	}

	// 3. Authoritative local combat moves:
	//    UCalyxCombatComponent invokes ACalyxCharacter::CombatPose once per move (and once at channel start)
	//    on authority and via OnRep_ActionState on clients, incrementing LastAttack.Serial exactly once.
	//    Observing LastAttack.Serial directly avoids any delayed timer or per-tick channel double-firing.
	bool bActionFiredThisTick = false;
	const uint8 CurSerial = OwnerChar->LastAttack.Serial;
	const bool bSerialChanged = (CurSerial != PrevLocalAttackSerial);
	PrevLocalAttackSerial = CurSerial;

	if (bSerialChanged)
	{
		bActionFiredThisTick = true;
		ECalAction Action = Combat->Action();
		if (Action == ECalAction::None)
		{
			const ECalyxWeapon FallbackWep = CalyxRoster::Valid(OwnerChar->Weapon)
				? OwnerChar->Weapon
				: OwnerChar->LastAttack.Weapon;
			Action = CalyxWeapons::Primary(FallbackWep);
			if (Action == ECalAction::None)
			{
				Action = (OwnerChar->LastAttack.Weapon == ECalyxWeapon::Bow) ? ECalAction::Arrow : ECalAction::Thrust1;
			}
		}

		float ReleaseAlpha = 0.f;
		if (Action == ECalAction::Arrow)
		{
			ReleaseAlpha = FMath::Max(PeakDrawAlpha, CalyxWeapons::Draw().MinTapDraw);
		}
		else if (Action == ECalAction::MaulSmash || Action == ECalAction::PulseLob)
		{
			const ECalyxWeapon ChargeWep = (Action == ECalAction::MaulSmash) ? ECalyxWeapon::Maul : ECalyxWeapon::Pulse;
			ReleaseAlpha = FMath::Max(PeakSecondaryCharge, CalyxCombatQuery::SecondaryChargeMinTap(ChargeWep));
		}

		const bool bEmpowered = Combat->IsActionEmpowered();

		if (CalyxWeapons::IsBow(Action))
		{
			if (Combat->IsSkillDrawing()) StartBowDrawAudio(World);
			else StopBowDrawAudio(0.03f);
			PeakDrawAlpha = 0.f;
			bFullDrawCued = false;
		}
		if (Action == ECalAction::MaulSmash || Action == ECalAction::PulseLob)
		{
			StopSecondaryChargeAudio(0.03f);
			PeakSecondaryCharge = 0.f;
		}

		// Record self-cast support timestamps so TickSupportComponent suppresses duplicate self-cleanse/shield echoes.
		if (Action == ECalAction::Purge)
		{
			LastLocalPurgeTime = Now;
		}
		else if (Action == ECalAction::Beacon)
		{
			LastLocalBeaconTime = Now;
		}

		if (IsTrackedLocalChannel(Action))
		{
			ActiveChannelAction = Action;
			ActiveChannelStartTime = Now;
			bChannelMidCuePlayed = false;
		}
		else
		{
			ActiveChannelAction = ECalAction::None;
			bChannelMidCuePlayed = false;
		}

		// A weapon's own attacks and the skill arrows have a wind-up worth hearing nothing in: their sound belongs to the blow.
		WaitingCue = ECalAction::None;
		const float Lead = Action == ECalAction::PulseBolt || Action == ECalAction::MenderBolt || Action == ECalAction::PulseLob || CalyxWeapons::IsBow(Action) ? 0.01f : 0.09f;
		const float Wait = CalyxCombatQuery::IsBasicAction(Action) || CalyxWeapons::IsBow(Action)
			? CalyxWeapons::Get(Action).WindupSec * Combat->ActionDuration() / FMath::Max(CalyxWeapons::Get(Action).DurationSec, 0.01f) - Combat->ActionAge() - Lead : 0.f;
		if (Wait > 0.02f)
		{
			WaitingCue = Action;
			WaitingCueAt = Now + Wait;
			WaitingCueAlpha = ReleaseAlpha;
			bWaitingCueEmpowered = bEmpowered;
		}
		else if ((Now - LastLocalAttackCueTime) >= 0.16f)
		{
			LastLocalAttackCueTime = Now;
			PlayLocalCombatAction(World, Action, ReleaseAlpha, bEmpowered, Now);
		}
	}
	if (WaitingCue != ECalAction::None)
	{
		if (Combat->Action() != WaitingCue || OwnerChar->IsDodging() || bSwappedThisTick)
		{
			if (CalyxWeapons::IsBow(WaitingCue)) StopBowDrawAudio(0.05f);
			WaitingCue = ECalAction::None;
		}
		else if (Now >= WaitingCueAt)
		{
			const ECalAction Cue = WaitingCue;
			WaitingCue = ECalAction::None;
			if (CalyxWeapons::IsBow(Cue)) StopBowDrawAudio(0.03f);
			LastLocalAttackCueTime = Now;
			PlayLocalCombatAction(World, Cue, WaitingCueAlpha, bWaitingCueEmpowered, Now);
		}
	}

	// 3b. Bounded single mid-channel breath for Whirlwind / Overload Beam / connected HealBeam (strictly <= 1 per cast).
	if (ActiveChannelAction != ECalAction::None)
	{
		if (Combat->Action() != ActiveChannelAction || OwnerChar->IsDodging() || bSwappedThisTick)
		{
			ActiveChannelAction = ECalAction::None;
			bChannelMidCuePlayed = false;
		}
		else if (!bChannelMidCuePlayed)
		{
			const float ChannelAge = Now - ActiveChannelStartTime;
			if (ActiveChannelAction == ECalAction::Whirlwind && ChannelAge >= 0.56f && SpearAttacks.Num() > 0)
			{
				bChannelMidCuePlayed = true;
				USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
				Play2DCue(World, Wave, 0.22f, Rng.FRandRange(0.76f, 0.82f), LocalCombatConcurrency);
			}
			else if (ActiveChannelAction == ECalAction::Beam && ChannelAge >= 0.85f && BowDraw)
			{
				bChannelMidCuePlayed = true;
				Play2DCue(World, BowDraw, 0.14f, Rng.FRandRange(1.34f, 1.40f), LocalCombatConcurrency);
			}
			else if (ActiveChannelAction == ECalAction::HealBeam && ChannelAge >= 1.25f && MantleEquip)
			{
				const UCalyxSupportComponent* SupportComp = Cast<UCalyxSupportComponent>(CachedSupportComp.Get());
				if (!SupportComp) SupportComp = OwnerChar->Support.Get();
				if (SupportComp && SupportComp->IsBeamConnected())
				{
					bChannelMidCuePlayed = true;
					Play2DCue(World, MantleEquip, 0.13f, Rng.FRandRange(1.16f, 1.20f), LocalCombatConcurrency);
				}
			}
		}
	}

	// 4a. Bow draw cancel: quiet string let-down when leaving draw without shooting, swapping, or dodging.
	if (!bDrawing && bPrevBowDraw)
	{
		StopBowDrawAudio(0.05f);
		const bool bEndedByOtherMove = bActionFiredThisTick || bSwappedThisTick || Combat->IsSwapping() || OwnerChar->IsDodging();
		if (!bEndedByOtherMove && PeakDrawAlpha >= 0.15f && (Now - LastBowCancelTime) >= 0.30f)
		{
			LastBowCancelTime = Now;
			Play2DCue(World, BowDraw, 0.14f, Rng.FRandRange(0.78f, 0.84f), LocalCombatConcurrency);
		}
		PeakDrawAlpha = 0.f;
		bFullDrawCued = false;
	}
	bPrevBowDraw = bDrawing;

	// 4b. Secondary charge cancel: quiet settle when leaving MaulSmash / PulseLob charge without releasing.
	if (!bCharging && bPrevSecondaryCharge)
	{
		StopSecondaryChargeAudio(0.05f);
		const bool bEndedByOtherMove = bActionFiredThisTick || bSwappedThisTick || Combat->IsSwapping() || OwnerChar->IsDodging();
		if (!bEndedByOtherMove && PeakSecondaryCharge >= 0.15f && (Now - LastSecondaryCancelTime) >= 0.30f)
		{
			LastSecondaryCancelTime = Now;
			const float Pitch = (SecondaryChargeWeapon == ECalyxWeapon::Maul)
				? Rng.FRandRange(0.66f, 0.72f)
				: Rng.FRandRange(1.04f, 1.10f);
			Play2DCue(World, BowDraw, 0.12f, Pitch, LocalCombatConcurrency);
		}
		PeakSecondaryCharge = 0.f;
	}
	bPrevSecondaryCharge = bCharging;

	// 5. Spear Kinetic Guard raise and blocked-hit catch.
	const bool bGuarding = Combat->IsGuarding();
	const int32 CurCombatCharge = Combat->Charge();
	if (bGuarding && !bPrevGuarding && (Now - LastGuardCueTime) >= 0.30f)
	{
		LastGuardCueTime = Now;
		Play2DCue(World, WeaponSwap, 0.20f, Rng.FRandRange(0.84f, 0.90f), LocalCombatConcurrency);
	}
	if (bGuarding && (CurCombatCharge - PrevCombatCharge) >= 20 && (Now - LastBlockCueTime) >= 0.20f)
	{
		LastBlockCueTime = Now;
		Play2DCue(World, HoundJawHit, 0.32f, Rng.FRandRange(0.74f, 0.80f), LocalCombatConcurrency);
		DuckAmbience(Now, 0.9f);
	}
	bPrevGuarding = bGuarding;
	PrevCombatCharge = CurCombatCharge;
	PrevAttackTime = OwnerChar->PoseInput.AttackTime;
}

void UHuntSoundComponent::TickLegacyPilotWeapons(UWorld* World, ACalyxCharacter* OwnerChar, float Now)
{
	if (OwnerChar->Weapon != PrevWeapon)
	{
		PrevWeapon = OwnerChar->Weapon;
		bPendingPilotBowRelease = false;
		if ((Now - LastSwapTime) >= 0.25f)
		{
			LastSwapTime = Now;
			Play2DCue(World, WeaponSwap, 0.24f, Rng.FRandRange(0.97f, 1.04f), LocalCombatConcurrency);
		}
	}

	const bool bDrawingBow = (OwnerChar->Weapon == ECalyxWeapon::Bow) &&
		(OwnerChar->bAiming || OwnerChar->PoseInput.Draw > 0.25f);
	if (bDrawingBow && !bPrevBowDraw && (Now - LastBowDrawTime) >= 0.45f)
	{
		LastBowDrawTime = Now;
		Play2DCue(World, BowDraw, 0.21f, Rng.FRandRange(0.96f, 1.04f), LocalCombatConcurrency);
	}
	bPrevBowDraw = bDrawingBow;

	const float AttackTime = OwnerChar->PoseInput.AttackTime;
	const bool bPoseAttackStarted = AttackTime >= 0.f && (PrevAttackTime < 0.f || AttackTime + 0.05f < PrevAttackTime);
	const bool bSerialChanged = OwnerChar->LastAttack.Serial != PrevLocalAttackSerial;
	const ECalyxWeapon AttackWep = bSerialChanged ? OwnerChar->LastAttack.Weapon : OwnerChar->PoseInput.Held;
	PrevLocalAttackSerial = OwnerChar->LastAttack.Serial;

	if ((bPoseAttackStarted || bSerialChanged) && (Now - LastLocalAttackCueTime) >= 0.24f)
	{
		if (AttackWep == ECalyxWeapon::Spear)
		{
			LastLocalAttackCueTime = Now;
			bPendingPilotBowRelease = false;
			if (SpearAttacks.Num() > 0)
			{
				USoundWave* Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
				Play2DCue(World, Wave, 0.33f, Rng.FRandRange(0.95f, 1.05f), LocalCombatConcurrency);
				DuckAmbience(Now, 1.0f);
			}
		}
		else if (AttackTime >= 0.f && AttackTime < 0.22f)
		{
			bPendingPilotBowRelease = true;
		}
		else if (BowReleases.Num() > 0)
		{
			LastLocalAttackCueTime = Now;
			bPendingPilotBowRelease = false;
			USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Play2DCue(World, Wave, 0.35f, Rng.FRandRange(0.96f, 1.04f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.0f);
		}
	}

	if (bPendingPilotBowRelease)
	{
		if (AttackTime < 0.f)
		{
			bPendingPilotBowRelease = false;
		}
		else if (AttackTime >= 0.24f)
		{
			bPendingPilotBowRelease = false;
			LastLocalAttackCueTime = Now;
			if (BowReleases.Num() > 0)
			{
				USoundWave* Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
				Play2DCue(World, Wave, 0.35f, Rng.FRandRange(0.96f, 1.04f), LocalCombatConcurrency);
				DuckAmbience(Now, 1.0f);
			}
		}
	}

	PrevAttackTime = AttackTime;
}

void UHuntSoundComponent::TickPlayerComponent(UWorld* World, ACalyxCharacter* OwnerChar, float Now)
{
	UHuntPlayerComponent* PlayerComp = Cast<UHuntPlayerComponent>(CachedPlayerComp.Get());
	if (!PlayerComp)
	{
		PlayerComp = OwnerChar->FindComponentByClass<UHuntPlayerComponent>();
		if (!PlayerComp) return;
		CachedPlayerComp = PlayerComp;
	}

	if (!bPlayerCompSeeded)
	{
		PrevPlayerHp = PlayerComp->Hp;
		PrevPlayerSalvage = PlayerComp->Salvage;
		bPrevHasMantle = PlayerComp->bHasMantle;
		bPrevEquipped = PlayerComp->bEquipped;
		bPrevDowned = PlayerComp->IsDowned();
		bPrevRescuing = PlayerComp->IsRescuing();
		bPrevInRescueChannel = bPrevRescuing || PlayerComp->IsBeingRevived();
		PrevRescueTarget = bPrevRescuing ? PlayerComp->GetRescueTarget() : nullptr;
		PrevPassageTime = PlayerComp->Passage.LastPassageTime;
		bPlayerCompSeeded = true;
		return;
	}

	const bool bInGrace = (Now < LocalControlGraceUntil);

	// 1. Player took damage: separate real hits from bounded 2-7 HP Burn/Shock/Corrupt ailment DoT ticks
	//    so ailment ticks never spam full-volume PlayerHurt every second.
	const bool bFreshHitEvent = (Now - PlayerComp->LastHitTime) < 0.25f;
	if (PlayerComp->Hp < PrevPlayerHp && (!bInGrace || bFreshHitEvent))
	{
		const int32 HpDrop = PrevPlayerHp - PlayerComp->Hp;
		const UCalyxSupportComponent* SupportComp = Cast<UCalyxSupportComponent>(CachedSupportComp.Get());
		if (!SupportComp) SupportComp = OwnerChar->Support.Get();
		const bool bAilmentDotTick = !bFreshHitEvent && SupportComp && SupportComp->HasAnyAilment() && HpDrop <= 7;

		if (bAilmentDotTick)
		{
			if (!bInGrace && (Now - LastHurtTime) >= 0.80f && (Now - LastAilmentTickCueTime) >= 1.80f && StepTrail.Num() > 0)
			{
				LastAilmentTickCueTime = Now;
				USoundWave* Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
				const float Pitch = (SupportComp->Burning() || SupportComp->Shocked())
					? Rng.FRandRange(1.22f, 1.30f)
					: Rng.FRandRange(0.84f, 0.90f);
				Play2DCue(World, Wave, 0.10f, Pitch, LocalCombatConcurrency);
			}
		}
		else if ((Now - LastHurtTime) >= 0.25f)
		{
			LastHurtTime = Now;
			Play2DCue(World, PlayerHurt, 0.38f, Rng.FRandRange(0.94f, 1.04f), LocalCombatConcurrency);
			DuckAmbience(Now, 1.3f);
		}
	}

	// 2. Mantle drop acquired (first Scrap-Hound kill). Suppresses separate salvage cue on the same tick.
	bool bMantleAcquiredThisTick = false;
	if (!bInGrace && PlayerComp->bHasMantle && !bPrevHasMantle && (Now - LastMantleDropTime) >= 0.30f)
	{
		bMantleAcquiredThisTick = true;
		LastMantleDropTime = Now;
		LastSalvageCueTime = Now;
		Play2DCue(World, MantleDrop, 0.38f, Rng.FRandRange(0.98f, 1.03f), LocalCombatConcurrency);
	}

	// 3. Salvage claimed from Fanear, Sower, or repeat Scrap-Hound wrecks.
	if (!bInGrace && !bMantleAcquiredThisTick && PlayerComp->Salvage > PrevPlayerSalvage && (Now - LastSalvageCueTime) >= 0.30f)
	{
		LastSalvageCueTime = Now;
		const int32 Gain = PlayerComp->Salvage - PrevPlayerSalvage;
		const float Pitch = (Gain >= 2) ? Rng.FRandRange(1.09f, 1.13f) : Rng.FRandRange(1.03f, 1.07f);
		Play2DCue(World, MantleDrop, 0.32f, Pitch, LocalCombatConcurrency);
	}

	// 4. Mantle equipped / unequipped
	if (!bInGrace && PlayerComp->bEquipped != bPrevEquipped && (Now - LastMantleEquipTime) >= 0.25f)
	{
		LastMantleEquipTime = Now;
		const float Pitch = PlayerComp->bEquipped ? Rng.FRandRange(1.01f, 1.06f) : Rng.FRandRange(0.88f, 0.93f);
		Play2DCue(World, MantleEquip, 0.30f, Pitch, LocalCombatConcurrency);
	}

	// 5. Foundry downed / revive cues (strictly local to rescuer or downed player; no repeating channel ticks).
	const bool bCurDowned = PlayerComp->IsDowned();
	const bool bCurRescuing = PlayerComp->IsRescuing();
	const bool bCurInRescueChannel = bCurRescuing || PlayerComp->IsBeingRevived();

	if (!bInGrace && (Now - LastRescueCueTime) >= 0.45f)
	{
		// Downed player revived by ally (partial HP) or recovered back up at the safe alcove (full HP).
		if (bPrevDowned && !bCurDowned && PlayerComp->Hp > 0)
		{
			LastRescueCueTime = Now;
			const bool bAllyRevived = PlayerComp->Hp < UHuntPlayerComponent::MaxHp;
			const float Pitch = bAllyRevived ? Rng.FRandRange(1.02f, 1.06f) : Rng.FRandRange(0.92f, 0.96f);
			Play2DCue(World, MantleDrop, 0.28f, Pitch, LocalCombatConcurrency);
		}
		// Local rescuer completed a revive (tracked target transitioned from downed to standing).
		else if (bPrevRescuing && !bCurRescuing)
		{
			if (const ACalyxCharacter* Target = PrevRescueTarget.Get();
				Target && Target->Hunt && !Target->Hunt->IsDowned() && Target->Hunt->Hp > 0)
			{
				LastRescueCueTime = Now;
				Play2DCue(World, MantleDrop, 0.26f, Rng.FRandRange(1.04f, 1.08f), LocalCombatConcurrency);
			}
		}
		// Brief quiet catch when entering a revive channel (rescuer or downed).
		else if (!bPrevInRescueChannel && bCurInRescueChannel)
		{
			LastRescueCueTime = Now;
			Play2DCue(World, MantleEquip, 0.22f, Rng.FRandRange(1.04f, 1.08f), LocalCombatConcurrency);
		}
	}

	// 6. Emerald Reach <-> Redrock Foundry passage arrival / return settle (skips stale history).
	const double CurPassageTime = PlayerComp->Passage.LastPassageTime;
	if (!bInGrace && CurPassageTime > PrevPassageTime + 0.05 && (Now - LastPassageCueTime) >= 0.80f)
	{
		const double PassageAge = PlayerComp->GetClockTime() - CurPassageTime;
		if (PassageAge >= -0.25 && PassageAge < 1.0)
		{
			LastPassageCueTime = Now;
			AirTime = 0.f;
			bPrevFalling = false;
			LastStepTime = Now;
			const bool bArrivedFoundry = IsInRedrockCourt(OwnerChar->GetActorLocation());
			const float Pitch = bArrivedFoundry ? Rng.FRandRange(0.84f, 0.88f) : Rng.FRandRange(1.02f, 1.06f);
			Play2DCue(World, MantleEquip, 0.24f, Pitch, LocalCombatConcurrency);
		}
	}

	PrevPlayerHp = PlayerComp->Hp;
	PrevPlayerSalvage = PlayerComp->Salvage;
	bPrevHasMantle = PlayerComp->bHasMantle;
	bPrevEquipped = PlayerComp->bEquipped;
	bPrevDowned = bCurDowned;
	bPrevRescuing = bCurRescuing;
	bPrevInRescueChannel = bCurInRescueChannel;
	PrevRescueTarget = bCurRescuing ? PlayerComp->GetRescueTarget() : nullptr;
	PrevPassageTime = CurPassageTime;
}

void UHuntSoundComponent::TickSupportComponent(UWorld* World, ACalyxCharacter* OwnerChar, float Now)
{
	UCalyxSupportComponent* SupportComp = Cast<UCalyxSupportComponent>(CachedSupportComp.Get());
	if (!SupportComp)
	{
		SupportComp = OwnerChar->Support
			? OwnerChar->Support.Get()
			: OwnerChar->FindComponentByClass<UCalyxSupportComponent>();
		if (!SupportComp) return;
		CachedSupportComp = SupportComp;
	}

	const int32 CurShield = SupportComp->Shield();
	const bool bCurBeacon = SupportComp->HasBeacon();
	const uint8 CurCleanseSerial = SupportComp->CleanseCueSerial();
	const uint8 CurAbsorbSerial = SupportComp->ShieldAbsorbCueSerial();
	const TArray<FCalyxSupportReceipt>& Receipts = SupportComp->RecentReceipts();

	if (!bSupportCompSeeded)
	{
		PrevSupportShield = CurShield;
		bPrevSupportBeacon = bCurBeacon;
		PrevCleanseSerial = CurCleanseSerial;
		PrevShieldAbsorbSerial = CurAbsorbSerial;
		PrevSupportReceiptSerial = Receipts.Num() > 0 ? Receipts.Last().Serial : 0u;
		bSupportCompSeeded = true;
		return;
	}

	bool bReceiptAbsorbed = false;
	bool bReceiptCleansed = false;
	bool bReceiptShielded = false;
	bool bReceiptIncomingHeal = false;

	const bool bInsideOwnCircle = SupportComp->HasActiveCircle()
		&& FVector::DistSquared2D(OwnerChar->GetActorLocation(), SupportComp->CircleCenter())
			<= FMath::Square(SupportComp->CircleRadiusCm() + 60.f);

	for (const FCalyxSupportReceipt& Receipt : Receipts)
	{
		if (Receipt.Serial <= PrevSupportReceiptSerial) continue;
		PrevSupportReceiptSerial = Receipt.Serial;
		if ((Now - Receipt.When) > 0.45f) continue;

		if (Receipt.IsIncoming())
		{
			if (Receipt.DidAbsorb())
			{
				bReceiptAbsorbed = true;
			}
			if (Receipt.DidCleanse())
			{
				bReceiptCleansed = true;
			}
			if (Receipt.DidShield())
			{
				bReceiptShielded = true;
			}
			if (Receipt.Amount > 0 && !Receipt.DidShield() && !Receipt.DidAbsorb())
			{
				// Avoid chiming on every tick of the Mender's own deployed Circle.
				const bool bOwnCircleTick = (Receipt.Action == ECalAction::Circle && bInsideOwnCircle);
				if (!bOwnCircleTick)
				{
					bReceiptIncomingHeal = true;
				}
			}
		}
	}

	const bool bInGrace = (Now < LocalControlGraceUntil);
	const bool bAbsorbSerialChanged = (CurAbsorbSerial != PrevShieldAbsorbSerial);
	const float AbsorbAge = SupportComp->ShieldAbsorbCueAge();
	const bool bAbsorbFresh = (AbsorbAge >= 0.f && AbsorbAge < MaxFreshEventAgeSec);
	const int32 ShieldDrop = PrevSupportShield - CurShield;

	const bool bCleanseSerialChanged = (CurCleanseSerial != PrevCleanseSerial);
	const float CleanseAge = SupportComp->CleanseCueAge();
	const bool bCleanseFresh = (CleanseAge >= 0.f && CleanseAge < MaxFreshEventAgeSec);

	// Strict single-cue priority per tick: Shield Absorb > Cleanse > Downed Beacon > Ally Shield > Ally Heal.
	if (!bInGrace)
	{
		// Real hit absorbed by Beacon shield (ignore 2-7 HP Burn/Shock/Corrupt ticks absorbed silently).
		if ((bReceiptAbsorbed || (bAbsorbSerialChanged && bAbsorbFresh && ShieldDrop > 7))
			&& (Now - LastSupportAbsorbCueTime) >= 0.35f)
		{
			LastSupportAbsorbCueTime = Now;
			Play2DCue(World, HoundJawHit, 0.26f, Rng.FRandRange(1.08f, 1.14f), LocalCombatConcurrency);
			DuckAmbience(Now, 0.75f);
		}
		else if (((bCleanseSerialChanged && bCleanseFresh) || bReceiptCleansed)
			&& (Now - LastLocalPurgeTime) >= 0.40f
			&& (Now - LastSupportCueTime) >= 0.45f)
		{
			LastSupportCueTime = Now;
			LastIncomingHealCueTime = Now;
			Play2DCue(World, MantleDrop, 0.26f, Rng.FRandRange(1.18f, 1.24f), LocalCombatConcurrency);
		}
		else if (!bPrevSupportBeacon && bCurBeacon && (Now - LastSupportCueTime) >= 0.50f)
		{
			// Downed player received a Mender's Revive Beacon speedup.
			LastSupportCueTime = Now;
			Play2DCue(World, MantleEquip, 0.26f, Rng.FRandRange(1.16f, 1.22f), LocalCombatConcurrency);
		}
		else if ((bReceiptShielded || CurShield > PrevSupportShield)
			&& (Now - LastLocalBeaconTime) >= 0.40f
			&& (Now - LastSupportCueTime) >= 0.50f)
		{
			LastSupportCueTime = Now;
			Play2DCue(World, MantleEquip, 0.22f, Rng.FRandRange(1.08f, 1.14f), LocalCombatConcurrency);
		}
		else if (bReceiptIncomingHeal
			&& (Now - LastLocalPurgeTime) >= 0.40f
			&& (Now - LastSupportCueTime) >= 0.45f
			&& (Now - LastIncomingHealCueTime) >= 1.50f)
		{
			// Single restrained confirmation when an ally begins healing you; never ticks per beam/circle pulse.
			LastIncomingHealCueTime = Now;
			Play2DCue(World, MantleEquip, 0.16f, Rng.FRandRange(1.18f, 1.24f), LocalCombatConcurrency);
		}
	}

	PrevSupportShield = CurShield;
	bPrevSupportBeacon = bCurBeacon;
	PrevCleanseSerial = CurCleanseSerial;
	PrevShieldAbsorbSerial = CurAbsorbSerial;
}

void UHuntSoundComponent::TickScrapHounds(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now)
{
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		AScrapHound* Hound = *It;
		if (!Hound) continue;

		const bool bDead = Hound->IsDead();
		const int32 CurHp = Hound->Hp;
		const int32 CurJawHp = Hound->JawHp;
		const float Windup = Hound->Windup01();

		FHoundAudioState* Existing = TrackedHounds.Find(Hound);
		if (!Existing)
		{
			FHoundAudioState& Fresh = TrackedHounds.Add(Hound);
			Fresh.Hp = CurHp;
			Fresh.JawHp = CurJawHp;
			Fresh.bDead = bDead;
			Fresh.bWindupPlayed = Windup >= 0.08f;
			continue;
		}

		const FVector Loc = Hound->GetActorLocation();
		const float DistSq = FVector::DistSquared(ListenerLoc, Loc);

		// 1. Clear attack telegraph windup
		if (!bDead && Windup >= 0.08f)
		{
			if (!Existing->bWindupPlayed && (Now - Existing->LastTelegraphTime) >= 0.85f && DistSq <= MaxHoundAudibleDistSq)
			{
				Existing->LastTelegraphTime = Now;
				LastWorldCombatCueTime = Now;
				PlaySpatialCue(World, HoundTelegraph, Loc, 0.52f, Rng.FRandRange(0.96f, 1.04f), CombatConcurrency);
				DuckAmbience(Now, 1.7f);
			}
			Existing->bWindupPlayed = true;
		}
		else if (Windup < 0.03f || bDead)
		{
			Existing->bWindupPlayed = false;
		}
		// The jaw spring winding for the second snap, half a second ahead of it.
		const bool bSecond = !bDead && Hound->GetPhase() == EScrapHoundPhase::Swipe2;
		if (bSecond && !Existing->bSecondPlayed && DistSq <= MaxHoundAudibleDistSq)
		{
			LastWorldCombatCueTime = Now;
			PlaySpatialCue(World, WeaponSwap, Loc, 0.34f, Rng.FRandRange(1.10f, 1.18f), CombatConcurrency);
		}
		Existing->bSecondPlayed = bSecond;

		// 2. Machine down / killed
		const bool bJustDied = (!Existing->bDead && bDead) || (Existing->Hp > 0 && CurHp <= 0);
		if (bJustDied)
		{
			if (DistSq <= MaxHoundDownDistSq)
			{
				LastWorldCombatCueTime = Now;
				PlaySpatialCue(World, HoundDown, Loc, 0.50f, Rng.FRandRange(0.95f, 1.03f), CombatConcurrency);
				DuckAmbience(Now, 1.6f);
			}
		}
		else if (DistSq <= MaxHoundAudibleDistSq && (Now - Existing->LastHitTime) >= 0.11f)
		{
			const float Overlap = ComputeWorldOverlapScale(Now);
			const float Dull = GlancingScale(OwnerChar, Hound, Now);
			// 3. Damage hierarchy: Jaw break > Jaw weakpoint hit > Body hit (one clear cue per impact).
			if (Existing->JawHp > 0 && CurJawHp <= 0)
			{
				Existing->LastHitTime = Now;
				LastWorldCombatCueTime = Now;
				LastWorldHitCueTime = Now;
				PlaySpatialCue(World, HoundJawBreak, Loc, 0.54f * Overlap, Rng.FRandRange(0.96f, 1.04f), CombatConcurrency);
				DuckAmbience(Now, 1.5f);
			}
			else if (CurJawHp < Existing->JawHp && CurJawHp > 0)
			{
				Existing->LastHitTime = Now;
				LastWorldCombatCueTime = Now;
				LastWorldHitCueTime = Now;
				PlaySpatialCue(World, HoundJawHit, Loc, 0.46f * Overlap * Dull, Rng.FRandRange(0.96f, 1.05f) * Dull, CombatConcurrency);
				DuckAmbience(Now, 1.2f);
			}
			else if (CurHp < Existing->Hp && !bDead && (Now - LastWorldHitCueTime) >= 0.10f)
			{
				Existing->LastHitTime = Now;
				LastWorldCombatCueTime = Now;
				LastWorldHitCueTime = Now;
				if (HoundHits.Num() > 0)
				{
					const int32 DeltaHp = Existing->Hp - CurHp;
					const bool bBurnTick = OwnerChar && !OwnerChar->IsPracticePilot() && DeltaHp <= 14;
					const float Vol = (bBurnTick ? 0.22f : 0.40f) * Overlap;
					USoundWave* Wave = HoundHits[HoundHitBag.Next(HoundHits.Num(), Rng)];
					PlaySpatialCue(World, Wave, Loc, Vol * Dull, Rng.FRandRange(0.94f, 1.06f) * Dull, CombatConcurrency);
					if (!bBurnTick)
					{
						DuckAmbience(Now, 1.0f);
					}
				}
			}
		}

		Existing->Hp = CurHp;
		Existing->JawHp = CurJawHp;
		Existing->bDead = bDead;
	}
}

void UHuntSoundComponent::TickReachMachines(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now)
{
	// Iterates only the cached TrackedMachines map (seeded once + updated via OnWorldActorSpawned).
	for (auto& Pair : TrackedMachines)
	{
		AReachMachine* Machine = Cast<AReachMachine>(Pair.Key.Get());
		if (!Machine) continue;

		FReachMachineAudioState& State = Pair.Value;
		const ECalMachine Kind = Machine->Kind();
		const EReachMachinePhase CurPhase = Machine->Phase();
		const uint8 CurPhaseByte = static_cast<uint8>(CurPhase);
		const uint8 CurBrokenMask = Machine->BrokenMask();
		const uint32 CurHitSerial = Machine->LastHitSerial();
		const uint32 CurFuelBurstSerial = Machine->FuelBurstSerial();
		const uint32 CurEpoch = Machine->Epoch();
		const bool bDead = Machine->IsDead();
		const bool bFuseLit = Machine->IsFuelFuseLit();

		// First tick after late replication: absorb current state silently to skip late-join history.
		if (!State.bSeeded)
		{
			State.bSeeded = true;
			State.LastHitSerial = CurHitSerial;
			State.LastFuelBurstSerial = CurFuelBurstSerial;
			State.Epoch = CurEpoch;
			State.BrokenMask = CurBrokenMask;
			State.PrevPhase = CurPhaseByte;
			State.bDead = bDead;
			State.bFuelFuseLit = bFuseLit;
			continue;
		}

		// Encounter reset to fresh life: re-sync cleanly without emitting stale transition cues.
		if (CurEpoch != State.Epoch)
		{
			State.LastHitSerial = CurHitSerial;
			State.LastFuelBurstSerial = CurFuelBurstSerial;
			State.Epoch = CurEpoch;
			State.BrokenMask = CurBrokenMask;
			State.PrevPhase = CurPhaseByte;
			State.bDead = bDead;
			State.bFuelFuseLit = bFuseLit;
			continue;
		}

		const FVector CenterLoc = Machine->TargetCenter();
		const float DistSq = FVector::DistSquared(ListenerLoc, CenterLoc);
		const bool bIsFanear = (Kind == ECalMachine::Fanear);
		const bool bIsSower = (Kind == ECalMachine::Sower);

		// 1. Restrained spatial warnings:
		//    - Fanear Focused Pulse (Windup): taut high optical/fan focus spool
		//    - Fanear Close Lunge (SecondaryWindup): short coiled latch-spring
		//    - Sower Plow Charge (Windup): deep heavy charge warning
		const bool bPhaseChanged = (CurPhaseByte != State.PrevPhase);
		const bool bFreshPhase = (Machine->PhaseElapsedSec() < MaxFreshEventAgeSec);
		if (!bDead && bPhaseChanged && bFreshPhase)
		{
			if (CurPhase == EReachMachinePhase::Windup
				&& (Now - State.LastWarningTime) >= 0.90f
				&& DistSq <= MaxMachineFocusWarnDistSq)
			{
				State.LastWarningTime = Now;
				LastWorldCombatCueTime = Now;
				const float Vol = bIsSower ? 0.46f : 0.42f;
				const float Pitch = bIsSower ? Rng.FRandRange(0.72f, 0.78f) : Rng.FRandRange(1.24f, 1.30f);
				PlaySpatialCue(World, HoundTelegraph, CenterLoc, Vol, Pitch, CombatConcurrency);
				DuckAmbience(Now, 1.6f);
			}
			else if (bIsFanear && CurPhase == EReachMachinePhase::SecondaryWindup
				&& (Now - State.LastWarningTime) >= 0.55f
				&& DistSq <= MaxMachineLungeWarnDistSq)
			{
				State.LastWarningTime = Now;
				LastWorldCombatCueTime = Now;
				PlaySpatialCue(World, WeaponSwap, CenterLoc, 0.34f, Rng.FRandRange(1.18f, 1.26f), CombatConcurrency);
				DuckAmbience(Now, 1.1f);
			}
		}

		// 2. Discrete combat outcomes in strict single-cue priority order (never stack multiple cues on one tick):
		//    Fuel Blast > Yield/Down > Part Tear > Fuel Fuse > One Worthwhile Hit.
		const bool bFuelBurst = (CurFuelBurstSerial != State.LastFuelBurstSerial)
			&& (Machine->FuelBurstAge() >= 0.f && Machine->FuelBurstAge() < MaxFreshEventAgeSec);
		const bool bJustDied = (!State.bDead && bDead && bFreshPhase);
		// Bit 1 on Sower is the ruptured Fuel Cartridge (handled by bFuelBurst); tear bits are Fans (0x03) / Plow (0x01).
		const uint8 TearBits = bIsFanear ? 0x03u : 0x01u;
		const uint8 NewlyTornBits = (CurBrokenMask & ~State.BrokenMask) & TearBits;
		const float HitAge = Machine->LastHitAge();
		const bool bFreshHit = (HitAge >= 0.f && HitAge < MaxFreshEventAgeSec);
		const bool bHitChanged = (CurHitSerial != State.LastHitSerial);
		const bool bJustTorePart = (NewlyTornBits != 0u) && (!bHitChanged || bFreshHit);
		const bool bJustLitFuse = (!State.bFuelFuseLit && bFuseLit && !bDead);

		if (bFuelBurst)
		{
			if (DistSq <= MaxMachineMajorEventDistSq)
			{
				LastWorldCombatCueTime = Now;
				LastWorldHitCueTime = Now;
				LastFuelBlastCueTime = Now;
				// Deep rupture burst + debris scatter (clearly distinct from part tear and power-down).
				PlaySpatialCue(World, HoundJawBreak, CenterLoc, 0.54f, Rng.FRandRange(0.68f, 0.74f), CombatConcurrency);
				DuckAmbience(Now, 1.8f);
			}
		}
		else if (bJustDied)
		{
			if (DistSq <= MaxMachineMajorEventDistSq)
			{
				LastWorldCombatCueTime = Now;
				const float Vol = bIsSower ? 0.46f : 0.44f;
				const float Pitch = bIsSower ? Rng.FRandRange(0.82f, 0.88f) : Rng.FRandRange(1.04f, 1.10f);
				PlaySpatialCue(World, HoundDown, CenterLoc, Vol, Pitch, CombatConcurrency);
				DuckAmbience(Now, 1.5f);
			}
		}
		else if (bJustTorePart)
		{
			const bool bLocalHit = HasRecentLocalImpactOn(OwnerChar, Machine, Now);
			const float MaxRangeSq = bLocalHit ? MaxMachineLocalShotDistSq : MaxMachineHitDistSq;
			if (DistSq <= MaxRangeSq)
			{
				State.LastHitTime = Now;
				LastWorldCombatCueTime = Now;
				LastWorldHitCueTime = Now;
				const int32 TornBit = (NewlyTornBits & 0x01u) ? 0 : 1;
				const FVector TearLoc = Machine->PartCenter(TornBit);
				const float Overlap = ComputeWorldOverlapScale(Now);
				const float Vol = (bIsSower ? 0.50f : 0.48f) * Overlap;
				const float Pitch = bIsSower ? Rng.FRandRange(0.82f, 0.88f) : Rng.FRandRange(1.06f, 1.14f);
				PlaySpatialCue(World, HoundJawBreak, TearLoc, Vol, Pitch, CombatConcurrency);
				DuckAmbience(Now, 1.4f);
			}
		}
		else if (bJustLitFuse)
		{
			const bool bLocalHit = HasRecentLocalImpactOn(OwnerChar, Machine, Now);
			const float MaxRangeSq = bLocalHit ? MaxMachineLocalShotDistSq : MaxMachineHitDistSq;
			if (DistSq <= MaxRangeSq)
			{
				State.LastHitTime = Now;
				LastWorldCombatCueTime = Now;
				const FVector FuelLoc = Machine->PartCenter(1);
				// Single crisp ignition hiss+catch on the exposed cartridge (never loops).
				PlaySpatialCue(World, MantleDrop, FuelLoc, 0.36f, Rng.FRandRange(1.28f, 1.34f), CombatConcurrency);
				DuckAmbience(Now, 1.2f);
			}
		}
		else if (bHitChanged && bFreshHit && !bDead)
		{
			const FReachMachineHitRep& Hit = Machine->LastHitInfo();
			// Skip secondary splash hit echoes immediately after a fuel detonation.
			const bool bRecentBlastSplash = Hit.WasFuelBlast() && (Now - LastFuelBlastCueTime) < 0.18f;
			const bool bLocalHit = HasRecentLocalImpactOn(OwnerChar, Machine, Now);
			const float MaxRangeSq = bLocalHit ? MaxMachineLocalShotDistSq : MaxMachineHitDistSq;

			if (!bRecentBlastSplash && DistSq <= MaxRangeSq)
			{
				const FVector HitLoc = Hit.HitLocation.IsNearlyZero() ? CenterLoc : FVector(Hit.HitLocation);
				const float Overlap = ComputeWorldOverlapScale(Now);
				const float Dull = GlancingScale(OwnerChar, Machine, Now);
				const bool bChannelHit = IsChannelHitAction(Hit.Action);
				const bool bBurnTick = ((Hit.Action == ECalAction::None && !Hit.IsWeak() && !Hit.WasFuelBlast() && Hit.Damage <= 15)
					|| IsBlazePoolTickHit(Hit.Action, Hit.IsWeak(), Hit.Damage));

				if (Hit.IsWeak())
				{
					const float WeakGap = bChannelHit ? 0.22f : 0.09f;
					if ((Now - State.LastHitTime) >= WeakGap)
					{
						State.LastHitTime = Now;
						LastWorldCombatCueTime = Now;
						LastWorldHitCueTime = Now;
						const float Vol = (bChannelHit ? 0.34f : 0.40f) * Overlap;
						const float Pitch = bIsSower ? Rng.FRandRange(0.88f, 0.95f) : Rng.FRandRange(1.04f, 1.12f);
						PlaySpatialCue(World, HoundJawHit, HitLoc, Vol * Dull, Pitch * Dull, CombatConcurrency);
						DuckAmbience(Now, 1.0f);
					}
				}
				else if (bBurnTick)
				{
					if ((Now - State.LastBurnTickTime) >= 0.45f
						&& (Now - LastWorldBurnCueTime) >= 0.40f
						&& (Now - State.LastHitTime) >= 0.20f
						&& StepTrail.Num() > 0)
					{
						State.LastBurnTickTime = Now;
						LastWorldBurnCueTime = Now;
						USoundWave* Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
						PlaySpatialCue(World, Wave, HitLoc, 0.14f * Overlap, Rng.FRandRange(1.15f, 1.25f), CombatConcurrency);
					}
				}
				else
				{
					const float MachineHitGap = bChannelHit ? 0.28f : 0.13f;
					const float GlobalHitGap = bChannelHit ? 0.20f : 0.10f;
					if ((Now - State.LastHitTime) >= MachineHitGap && (Now - LastWorldHitCueTime) >= GlobalHitGap && HoundHits.Num() > 0)
					{
						State.LastHitTime = Now;
						LastWorldCombatCueTime = Now;
						LastWorldHitCueTime = Now;
						const float BaseVol = (bIsSower ? 0.36f : 0.34f) * (bChannelHit ? 0.82f : 1.0f);
						const float Pitch = bIsSower ? Rng.FRandRange(0.82f, 0.90f) : Rng.FRandRange(1.00f, 1.08f);
						USoundWave* Wave = HoundHits[HoundHitBag.Next(HoundHits.Num(), Rng)];
						PlaySpatialCue(World, Wave, HitLoc, BaseVol * Overlap * Dull, Pitch * Dull, CombatConcurrency);
						DuckAmbience(Now, 0.95f);
					}
				}
			}
		}

		State.LastHitSerial = CurHitSerial;
		State.LastFuelBurstSerial = CurFuelBurstSerial;
		State.Epoch = CurEpoch;
		State.BrokenMask = CurBrokenMask;
		State.PrevPhase = CurPhaseByte;
		State.bDead = bDead;
		State.bFuelFuseLit = bFuseLit;
	}
}

void UHuntSoundComponent::TickBellowBulls(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now)
{
	// Iterates only the cached TrackedBulls map (seeded once + updated via OnWorldActorSpawned).
	for (auto& Pair : TrackedBulls)
	{
		ABellowBull* Bull = Cast<ABellowBull>(Pair.Key.Get());
		if (!Bull) continue;

		FBullAudioState& State = Pair.Value;
		const EBellowBullPhase CurPhase = Bull->Phase();
		const uint8 CurPhaseByte = static_cast<uint8>(CurPhase);
		const uint8 CurCastSerial = Bull->CastGeometry().Serial;
		const uint8 CurBrokenMask = Bull->BrokenMask();
		const uint32 CurHitSerial = Bull->LastHitSerial();
		const uint32 CurEpoch = Bull->Epoch();
		const bool bDead = Bull->IsDead();

		// First observation after spawn/late replication: absorb current state silently (skip late-join history).
		if (!State.bSeeded)
		{
			State.bSeeded = true;
			State.LastHitSerial = CurHitSerial;
			State.Epoch = CurEpoch;
			State.LastCastSerial = CurCastSerial;
			State.BrokenMask = CurBrokenMask;
			State.PrevPhase = CurPhaseByte;
			State.bDead = bDead;
			continue;
		}

		// Encounter reset to fresh life: re-sync cleanly without replaying stale transitions.
		if (CurEpoch != State.Epoch)
		{
			State.LastHitSerial = CurHitSerial;
			State.Epoch = CurEpoch;
			State.LastCastSerial = CurCastSerial;
			State.BrokenMask = CurBrokenMask;
			State.PrevPhase = CurPhaseByte;
			State.bDead = bDead;
			continue;
		}

		const FVector CenterLoc = Bull->TargetCenter();
		const float DistSq = FVector::DistSquared(ListenerLoc, CenterLoc);

		// 1. Distinctive subtle spatial warnings for Ram vs Sweep vs Stack (+ restrained Heave):
		//    - Ram   (Brace    -> red line):  deep low furnace spool (SW_HoundTelegraph @ 0.64-0.70)
		//    - Sweep (Charge   -> red cone):  wide airy bellows inhale + valve unlatch (SW_MantleEquip @ 0.70-0.76)
		//    - Stack (Pressure -> gold ring): crisp beacon clasp at CastTarget() (SW_MantleDrop @ 1.18-1.24)
		//    - Smash (Heave    -> red circle): subtle low ground weight at CastTarget() (SW_PlayerHurt @ 0.72-0.78)
		const bool bNewWarningEdge = (CurPhaseByte != State.PrevPhase) || (CurCastSerial != State.LastCastSerial);
		const bool bFreshPhase = (Bull->PhaseElapsedSec() < MaxFreshEventAgeSec);
		if (!bDead && bNewWarningEdge && bFreshPhase && (Now - State.LastWarningTime) >= 0.75f && DistSq <= MaxBullAudibleDistSq)
		{
			if (CurPhase == EBellowBullPhase::Brace)
			{
				State.LastWarningTime = Now;
				LastBullWarningTime = Now;
				LastWorldCombatCueTime = Now;
				PlayBossCue(World, HoundTelegraph, CenterLoc, 0.50f, Rng.FRandRange(0.64f, 0.70f));
				DuckAmbience(Now, 1.8f);
			}
			else if (CurPhase == EBellowBullPhase::Charge)
			{
				State.LastWarningTime = Now;
				LastBullWarningTime = Now;
				LastWorldCombatCueTime = Now;
				const float ColdOffset = Bull->IsColdVapor() ? 0.08f : 0.f;
				PlayBossCue(World, MantleEquip, CenterLoc, 0.44f, Rng.FRandRange(0.70f, 0.76f) + ColdOffset);
				DuckAmbience(Now, 1.6f);
			}
			else if (CurPhase == EBellowBullPhase::Pressure)
			{
				const FVector StackLoc = Bull->CastTarget().IsNearlyZero() ? CenterLoc : Bull->CastTarget();
				if (FVector::DistSquared(ListenerLoc, StackLoc) <= MaxBullAudibleDistSq)
				{
					State.LastWarningTime = Now;
					LastBullWarningTime = Now;
					LastWorldCombatCueTime = Now;
					PlayBossCue(World, MantleDrop, StackLoc, 0.46f, Rng.FRandRange(1.18f, 1.24f));
					DuckAmbience(Now, 1.8f);
				}
			}
			else if (CurPhase == EBellowBullPhase::Heave && DistSq <= MaxBullHeaveWarnDistSq)
			{
				const FVector SlamLoc = Bull->CastTarget().IsNearlyZero() ? CenterLoc : Bull->CastTarget();
				State.LastWarningTime = Now;
				LastBullWarningTime = Now;
				LastWorldCombatCueTime = Now;
				PlayBossCue(World, PlayerHurt, SlamLoc, 0.34f, Rng.FRandRange(0.72f, 0.78f));
				DuckAmbience(Now, 1.3f);
			}
		}

		// 2. Single-cue priority per tick: Death > Valve Break > One Worthwhile Hit (never doubles).
		const bool bJustDied = (!State.bDead && bDead && bFreshPhase);
		const uint8 NewlyBrokenValves = (CurBrokenMask & ~State.BrokenMask) & BellowBullRules::BothValvesMask;
		const float HitAge = Bull->LastHitAge();
		const bool bFreshHit = (HitAge >= 0.f && HitAge < MaxFreshEventAgeSec);
		const bool bHitChanged = (CurHitSerial != State.LastHitSerial);
		const bool bJustBrokeValve = (NewlyBrokenValves != 0u) && (!bHitChanged || bFreshHit);

		if (bJustDied)
		{
			if (DistSq <= MaxBullAudibleDistSq)
			{
				LastBullWarningTime = Now;
				LastWorldCombatCueTime = Now;
				PlayBossCue(World, HoundDown, CenterLoc, 0.54f, Rng.FRandRange(0.68f, 0.74f));
				DuckAmbience(Now, 2.0f);
			}
		}
		else if (bJustBrokeValve)
		{
			if (DistSq <= MaxBullAudibleDistSq)
			{
				State.LastHitTime = Now;
				LastBullWarningTime = Now;
				LastWorldCombatCueTime = Now;
				LastWorldHitCueTime = Now;
				const int32 BrokenPart = (NewlyBrokenValves & BellowBullRules::LeftValveBit)
					? BellowBullRules::LeftValvePart
					: BellowBullRules::RightValvePart;
				const FVector BreakLoc = Bull->PartCenter(BrokenPart);
				PlayBossCue(World, HoundJawBreak, BreakLoc, 0.54f, Rng.FRandRange(0.76f, 0.82f));
				DuckAmbience(Now, 1.6f);
			}
		}
		else if (bHitChanged && bFreshHit && !bDead && DistSq <= MaxBullAudibleDistSq)
		{
			const FBellowBullHitRep& Hit = Bull->LastHitInfo();
			const FVector HitLoc = Hit.HitLocation.IsNearlyZero() ? CenterLoc : FVector(Hit.HitLocation);
			const bool bLocalHit = HasRecentLocalImpactOn(OwnerChar, Bull, Now);
			const float Overlap = ComputeWorldOverlapScale(Now);
			const bool bChannelHit = IsChannelHitAction(Hit.Action);
			const bool bBurnTick = ((Hit.Action == ECalAction::None && !Hit.IsWeak() && Hit.Damage <= 15)
				|| IsBlazePoolTickHit(Hit.Action, Hit.IsWeak(), Hit.Damage));

			if (Hit.IsWeak())
			{
				const float WeakGap = bChannelHit ? 0.24f : (bLocalHit ? 0.10f : 0.16f);
				if ((Now - State.LastHitTime) >= WeakGap)
				{
					State.LastHitTime = Now;
					LastWorldCombatCueTime = Now;
					LastWorldHitCueTime = Now;
					const float Vol = (bChannelHit ? 0.32f : 0.38f) * Overlap;
					PlayBossCue(World, HoundJawHit, HitLoc, Vol, Rng.FRandRange(0.78f, 0.86f));
					DuckAmbience(Now, 1.0f);
				}
			}
			else if (bBurnTick)
			{
				if ((Now - State.LastBurnTickTime) >= 0.50f
					&& (Now - LastWorldBurnCueTime) >= 0.45f
					&& (Now - State.LastHitTime) >= 0.22f
					&& StepTrail.Num() > 0)
				{
					State.LastBurnTickTime = Now;
					LastWorldBurnCueTime = Now;
					USoundWave* Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
					PlayBossCue(World, Wave, HitLoc, 0.13f * Overlap, Rng.FRandRange(1.15f, 1.25f));
				}
			}
			else
			{
				const float BossHitGap = bChannelHit ? 0.30f : 0.18f;
				const float GlobalHitGap = bChannelHit ? 0.20f : 0.12f;
				if ((Now - State.LastHitTime) >= BossHitGap && (Now - LastWorldHitCueTime) >= GlobalHitGap && HoundHits.Num() > 0)
				{
					State.LastHitTime = Now;
					LastWorldCombatCueTime = Now;
					LastWorldHitCueTime = Now;
					const float BaseVol = bChannelHit ? 0.26f : 0.32f;
					USoundWave* Wave = HoundHits[HoundHitBag.Next(HoundHits.Num(), Rng)];
					PlayBossCue(World, Wave, HitLoc, BaseVol * Overlap, Rng.FRandRange(0.74f, 0.82f));
					DuckAmbience(Now, 0.9f);
				}
			}
		}

		State.LastHitSerial = CurHitSerial;
		State.Epoch = CurEpoch;
		State.LastCastSerial = CurCastSerial;
		State.BrokenMask = CurBrokenMask;
		State.PrevPhase = CurPhaseByte;
		State.bDead = bDead;
	}
}

void UHuntSoundComponent::TickTrainingDummies(UWorld* World, const ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now)
{
	for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
	{
		ACalyxTrainingDummy* Dummy = *It;
		if (!Dummy) continue;

		const bool bDown = Dummy->IsDown();
		const bool bWindingUp = Dummy->IsWindingUp();
		const uint32 CurHitId = Dummy->GetLastHitId();
		const uint32 CurPulseSerial = Dummy->GetLastPulseSerial();
		const uint32 CurEpoch = Dummy->Epoch();

		FDummyAudioState* Existing = TrackedDummies.Find(Dummy);
		if (!Existing)
		{
			FDummyAudioState& Fresh = TrackedDummies.Add(Dummy);
			Fresh.LastHitId = CurHitId;
			Fresh.LastPulseSerial = CurPulseSerial;
			Fresh.Epoch = CurEpoch;
			Fresh.bDown = bDown;
			Fresh.bWindupPlayed = bWindingUp;
			continue;
		}

		const FVector BaseLoc = Dummy->GetActorLocation();
		const float DistSq = FVector::DistSquared(ListenerLoc, BaseLoc);

		// 1. Practice target telegraph windup (kept scoped to practice court so Scrap-Hound fight stays uncluttered).
		if (!bDown && bWindingUp)
		{
			if (!Existing->bWindupPlayed && (Now - Existing->LastTelegraphTime) >= 0.90f && DistSq <= MaxDummyTelegraphDistSq)
			{
				Existing->LastTelegraphTime = Now;
				LastWorldCombatCueTime = Now;
				PlaySpatialCue(World, HoundTelegraph, BaseLoc + FVector(0.f, 0.f, 140.f), 0.42f, Rng.FRandRange(0.84f, 0.90f), CombatConcurrency);
				DuckAmbience(Now, 1.4f);
			}
			Existing->bWindupPlayed = true;
		}
		else
		{
			Existing->bWindupPlayed = false;
		}

		// 2. Radial pulse release (weighted stones hitting the ground).
		if (CurPulseSerial != Existing->LastPulseSerial)
		{
			const float Age = Dummy->PulseAge();
			if (Age >= 0.f && Age < MaxFreshEventAgeSec && (Now - Existing->LastPulseTime) >= 0.35f && DistSq <= MaxDummyPulseDistSq)
			{
				Existing->LastPulseTime = Now;
				LastWorldCombatCueTime = Now;
				PlaySpatialCue(World, PlayerHurt, BaseLoc + FVector(0.f, 0.f, 40.f), 0.46f, Rng.FRandRange(0.82f, 0.88f), CombatConcurrency);
				DuckAmbience(Now, 1.2f);
			}
		}

		// 3. Practice target defeated or hit feedback (strict cooldown prevents 20-player pounding).
		const bool bJustDowned = (!Existing->bDown && bDown);
		const bool bHitChanged = (CurHitId != Existing->LastHitId);
		if (bJustDowned)
		{
			const float MaxRangeSq = HasRecentLocalImpactOn(OwnerChar, Dummy, Now) ? MaxDummyLocalShotDistSq : MaxDummyHitDistSq;
			if (DistSq <= MaxRangeSq)
			{
				LastWorldCombatCueTime = Now;
				PlaySpatialCue(World, HoundDown, BaseLoc + FVector(0.f, 0.f, 110.f), 0.42f, Rng.FRandRange(0.96f, 1.02f), CombatConcurrency);
				DuckAmbience(Now, 1.3f);
			}
		}
		else if (bHitChanged)
		{
			const float Age = Dummy->HitAge();
			const bool bLocalHit = HasRecentLocalImpactOn(OwnerChar, Dummy, Now);
			const float MaxRangeSq = bLocalHit ? MaxDummyLocalShotDistSq : MaxDummyHitDistSq;
			if (Age >= 0.f && Age < MaxFreshEventAgeSec && DistSq <= MaxRangeSq)
			{
				const FTrainingHitFeedback& Hit = Dummy->GetLastHit();
				const FVector HitLoc = Hit.HitLocation.IsNearlyZero() ? (BaseLoc + FVector(0.f, 0.f, 116.f)) : FVector(Hit.HitLocation);
				const float Overlap = ComputeWorldOverlapScale(Now);
				const bool bChannelHit = IsChannelHitAction(Hit.Action);
				const bool bBurnTick = ((Hit.Action == ECalAction::None && !Hit.IsWeak() && Hit.Damage <= 18)
					|| IsBlazePoolTickHit(Hit.Action, Hit.IsWeak(), Hit.Damage));

				if (Hit.IsWeak())
				{
					const float WeakGap = bChannelHit ? 0.22f : 0.09f;
					if ((Now - Existing->LastHitTime) >= WeakGap)
					{
						Existing->LastHitTime = Now;
						LastWorldCombatCueTime = Now;
						LastWorldHitCueTime = Now;
						const float Vol = (bChannelHit ? 0.34f : 0.42f) * Overlap;
						PlaySpatialCue(World, HoundJawHit, HitLoc, Vol, Rng.FRandRange(0.94f, 1.02f), CombatConcurrency);
						DuckAmbience(Now, 0.95f);
					}
				}
				else if (Hit.Action == ECalAction::Tear
					|| Hit.Action == ECalAction::Leap
					|| (Hit.Action == ECalAction::Slam && Hit.IsEmpowered()))
				{
					if ((Now - Existing->LastHitTime) >= 0.10f)
					{
						Existing->LastHitTime = Now;
						LastWorldCombatCueTime = Now;
						LastWorldHitCueTime = Now;
						PlaySpatialCue(World, HoundJawBreak, HitLoc, 0.40f * Overlap, Rng.FRandRange(0.90f, 0.98f), CombatConcurrency);
						DuckAmbience(Now, 1.05f);
					}
				}
				else if (bBurnTick)
				{
					// Quiet ember tick with wide spacing so Fire Arrow / Blaze pool DoT never pounds rhythmically.
					if ((Now - Existing->LastBurnTickTime) >= 0.45f
						&& (Now - LastWorldBurnCueTime) >= 0.40f
						&& (Now - Existing->LastHitTime) >= 0.20f
						&& StepTrail.Num() > 0)
					{
						Existing->LastBurnTickTime = Now;
						LastWorldBurnCueTime = Now;
						USoundWave* Wave = StepTrail[TrailBag.Next(StepTrail.Num(), Rng)];
						PlaySpatialCue(World, Wave, HitLoc, 0.15f * Overlap, Rng.FRandRange(1.15f, 1.25f), CombatConcurrency);
					}
				}
				else
				{
					const float DummyHitGap = bChannelHit ? 0.28f : 0.13f;
					const float GlobalHitGap = bChannelHit ? 0.20f : 0.10f;
					if ((Now - Existing->LastHitTime) >= DummyHitGap && (Now - LastWorldHitCueTime) >= GlobalHitGap && HoundHits.Num() > 0)
					{
						Existing->LastHitTime = Now;
						LastWorldCombatCueTime = Now;
						LastWorldHitCueTime = Now;
						const float BaseVol = (Hit.IsExposed() ? 0.36f : 0.32f) * (bChannelHit ? 0.82f : 1.0f);
						USoundWave* Wave = HoundHits[HoundHitBag.Next(HoundHits.Num(), Rng)];
						PlaySpatialCue(World, Wave, HitLoc, BaseVol * Overlap, Rng.FRandRange(0.86f, 0.95f), CombatConcurrency);
					}
				}
			}
		}

		// 4. Subtle latch when the training automaton winds back upright after respawn.
		if (CurEpoch != Existing->Epoch && Existing->bDown && !bDown && DistSq <= MaxDummyTelegraphDistSq)
		{
			PlaySpatialCue(World, WeaponSwap, BaseLoc + FVector(0.f, 0.f, 110.f), 0.22f, Rng.FRandRange(0.88f, 0.94f), CombatConcurrency);
		}

		Existing->LastHitId = CurHitId;
		Existing->LastPulseSerial = CurPulseSerial;
		Existing->Epoch = CurEpoch;
		Existing->bDown = bDown;
	}
}

void UHuntSoundComponent::TickPracticePosts(UWorld* World, const FVector& ListenerLoc, float Now)
{
	for (TActorIterator<ACalyxPost> It(World); It; ++It)
	{
		ACalyxPost* Post = *It;
		if (!Post) continue;

		FPostAudioState* Existing = TrackedPosts.Find(Post);
		if (!Existing)
		{
			TrackedPosts.Add(Post).Hp = Post->Hp;
			continue;
		}

		if (Post->Hp < Existing->Hp && (Now - Existing->LastHitTime) >= 0.12f)
		{
			const FVector Loc = Post->GetActorLocation();
			if (FVector::DistSquared(ListenerLoc, Loc) <= MaxPostAudibleDistSq && HoundHits.Num() > 0)
			{
				Existing->LastHitTime = Now;
				USoundWave* Wave = HoundHits[HoundHitBag.Next(HoundHits.Num(), Rng)];
				PlaySpatialCue(World, Wave, Loc, 0.32f, Rng.FRandRange(0.85f, 0.94f), CombatConcurrency);
			}
		}

		Existing->Hp = Post->Hp;
	}
}

void UHuntSoundComponent::TickRemotePlayers(UWorld* World, ACalyxCharacter* OwnerChar, const FVector& ListenerLoc, float Now)
{
	// In the Foundry yard where up to 20 crew are co-located around the boss, tighten distance,
	// spacing, and gain so teammate weapon swings and support casts never form a distracting chorus.
	const bool bInYard = IsInRedrockCourt(ListenerLoc);
	const float MaxDistSq = bInYard ? MaxYardRemoteAttackDistSq : MaxRemoteAttackDistSq;
	const float MinGlobalGap = bInYard ? 0.95f : 0.42f;
	const float RemoteVol = bInYard ? 0.12f : 0.18f;

	const float MaxSupportDistSq = bInYard ? MaxYardRemoteSupportDistSq : MaxRemoteSupportDistSq;
	const float MinSupportGap = bInYard ? 1.60f : 1.10f;
	const float RemoteSupportVol = bInYard ? 0.14f : 0.18f;

	ACalyxCharacter* ClosestActor = nullptr;
	ECalyxWeapon ClosestWeapon = ECalyxWeapon::Spear;
	float BestDistSq = MaxDistSq;

	bool bHasRemoteSupport = false;
	ECalAction ClosestSupportAction = ECalAction::None;
	FVector ClosestSupportLoc = FVector::ZeroVector;
	float BestSupportDistSq = MaxSupportDistSq;

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Other = *It;
		if (!Other || Other == OwnerChar) continue;

		FRemoteAudioState* Existing = TrackedRemotes.Find(Other);
		if (!Existing)
		{
			FRemoteAudioState& Fresh = TrackedRemotes.Add(Other);
			Fresh.AttackSerial = Other->LastAttack.Serial;
			if (const UCalyxSupportComponent* RemoteSupport = Other->Support)
			{
				Fresh.CircleSerial = RemoteSupport->CircleSerial();
				Fresh.PurgeSerial = RemoteSupport->PurgeCueSerial();
				Fresh.BeaconSerial = RemoteSupport->BeaconCueSerial();
			}
			continue;
		}

		// 1. Track high-value remote Mender deployments (Purge, Beacon, Circle) with freshness checks.
		if (const UCalyxSupportComponent* RemoteSupport = Other->Support)
		{
			const uint8 CurPurge = RemoteSupport->PurgeCueSerial();
			const uint8 CurBeacon = RemoteSupport->BeaconCueSerial();
			const uint8 CurCircle = RemoteSupport->CircleSerial();

			if (CurPurge != Existing->PurgeSerial)
			{
				Existing->PurgeSerial = CurPurge;
				const float Age = RemoteSupport->PurgeCueAge();
				if (Age >= 0.f && Age < MaxFreshEventAgeSec)
				{
					const FVector Loc = RemoteSupport->PurgeCueOrigin();
					const float DistSq = FVector::DistSquared(ListenerLoc, Loc);
					if (DistSq < BestSupportDistSq)
					{
						BestSupportDistSq = DistSq;
						ClosestSupportAction = ECalAction::Purge;
						ClosestSupportLoc = Loc;
						bHasRemoteSupport = true;
					}
				}
			}

			if (CurBeacon != Existing->BeaconSerial)
			{
				Existing->BeaconSerial = CurBeacon;
				const float Age = RemoteSupport->BeaconCueAge();
				if (Age >= 0.f && Age < MaxFreshEventAgeSec)
				{
					const FVector Loc = RemoteSupport->BeaconCueTarget();
					const float DistSq = FVector::DistSquared(ListenerLoc, Loc);
					if (DistSq < BestSupportDistSq)
					{
						BestSupportDistSq = DistSq;
						ClosestSupportAction = ECalAction::Beacon;
						ClosestSupportLoc = Loc;
						bHasRemoteSupport = true;
					}
				}
			}

			if (CurCircle != Existing->CircleSerial)
			{
				Existing->CircleSerial = CurCircle;
				if (RemoteSupport->HasActiveCircle() && RemoteSupport->CircleProgress01() < 0.20f)
				{
					const FVector Loc = RemoteSupport->CircleCenter();
					const float DistSq = FVector::DistSquared(ListenerLoc, Loc);
					if (DistSq < BestSupportDistSq)
					{
						BestSupportDistSq = DistSq;
						ClosestSupportAction = ECalAction::Circle;
						ClosestSupportLoc = Loc;
						bHasRemoteSupport = true;
					}
				}
			}
		}

		// 2. Track closest remote weapon cast (once per authoritative action serial; zero channel spam).
		if (Other->LastAttack.Serial != Existing->AttackSerial)
		{
			Existing->AttackSerial = Other->LastAttack.Serial;
			const ECalAction RemoteAction = Other->Combat ? Other->Combat->Action() : ECalAction::None;
			if (!IsRemoteSupportDeployAction(RemoteAction))
			{
				const float DistSq = FVector::DistSquared(ListenerLoc, Other->GetActorLocation());
				if (DistSq < BestDistSq)
				{
					BestDistSq = DistSq;
					ClosestActor = Other;
					ClosestWeapon = (RemoteAction != ECalAction::None)
						? CalyxWeapons::WeaponFor(RemoteAction)
						: (CalyxRoster::Valid(Other->Weapon) ? Other->Weapon : Other->LastAttack.Weapon);
				}
			}
		}
	}

	// Keep local foreground and active boss warnings clear.
	if ((Now - LastLocalAttackCueTime) < 0.25f) return;
	if (bInYard && (Now - LastBullWarningTime) < 0.75f) return;

	// Prefer at most one nearby remote support deployment over a generic teammate swing.
	if (bHasRemoteSupport && MantleDrop && (Now - LastRemoteSupportTime) >= MinSupportGap)
	{
		LastRemoteSupportTime = Now;
		LastRemoteAttackTime = Now;
		float Pitch = Rng.FRandRange(0.90f, 0.96f);
		if (ClosestSupportAction == ECalAction::Purge)
		{
			Pitch = Rng.FRandRange(1.12f, 1.18f);
		}
		else if (ClosestSupportAction == ECalAction::Beacon)
		{
			Pitch = Rng.FRandRange(1.04f, 1.10f);
		}
		PlaySpatialCue(World, MantleDrop, ClosestSupportLoc, RemoteSupportVol, Pitch, CombatConcurrency);
		return;
	}

	if (!ClosestActor || (Now - LastRemoteAttackTime) < MinGlobalGap) return;
	LastRemoteAttackTime = Now;

	USoundWave* Wave = nullptr;
	float Pitch = Rng.FRandRange(0.95f, 1.05f);
	switch (ClosestWeapon)
	{
	case ECalyxWeapon::Spear:
		if (SpearAttacks.Num() > 0)
		{
			Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
		}
		break;

	case ECalyxWeapon::Maul:
		if (SpearAttacks.Num() > 0)
		{
			Wave = SpearAttacks[SpearBag.Next(SpearAttacks.Num(), Rng)];
			Pitch = Rng.FRandRange(0.66f, 0.74f);
		}
		break;

	case ECalyxWeapon::Pulse:
		if (BowReleases.Num() > 0)
		{
			Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
			Pitch = Rng.FRandRange(1.18f, 1.28f);
		}
		break;

	case ECalyxWeapon::Mender:
		if (MantleEquip)
		{
			Wave = MantleEquip;
			Pitch = Rng.FRandRange(1.08f, 1.16f);
		}
		break;

	case ECalyxWeapon::Bow:
	default:
		if (BowReleases.Num() > 0)
		{
			Wave = BowReleases[BowBag.Next(BowReleases.Num(), Rng)];
		}
		break;
	}

	if (Wave)
	{
		PlaySpatialCue(World, Wave, ClosestActor->GetActorLocation(), RemoteVol, Pitch, CombatConcurrency);
	}
}
