#include "HuntBullPilot.h"

#if WITH_EDITOR

#include "BellowBull.h"
#include "BellowBullRules.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"
#include "HuntPlayerComponent.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace HuntBullPilot
{
namespace
{
	constexpr float SampleIntervalSec = 0.10f;
	constexpr float MinEdgeSampleGapSec = 0.02f;
	constexpr float NetStatsIntervalSec = 1.0f;
	constexpr float PostKillExitGraceSec = 3.5f;

	// Foundry combat floor clamps: strictly inside 2900 cm yard and outside arrival alcove (localX <= -1820).
	constexpr double SpawnRingRadiusCm = 1650.0;
	constexpr float CombatFloorRadiusCm = 2200.f;
	constexpr float SafeAlcoveMinFightX = -1600.f;

	enum class EBullPilotPhase : uint8
	{
		Init,
		SwapToBow,
		Engage,
		VictoryHold,
	};

	const TCHAR* PhaseName(EBullPilotPhase Phase)
	{
		switch (Phase)
		{
		case EBullPilotPhase::Init:        return TEXT("init");
		case EBullPilotPhase::SwapToBow:   return TEXT("swap_bow");
		case EBullPilotPhase::Engage:      return TEXT("engage");
		case EBullPilotPhase::VictoryHold: return TEXT("victory_hold");
		default:                           return TEXT("unknown");
		}
	}

	const TCHAR* TelegraphName(EBellowBullTelegraph Shape)
	{
		switch (Shape)
		{
		case EBellowBullTelegraph::Cone:     return TEXT("Cone");
		case EBellowBullTelegraph::Line:     return TEXT("Line");
		case EBellowBullTelegraph::Circle:   return TEXT("Circle");
		case EBellowBullTelegraph::GoldRing: return TEXT("GoldRing");
		default:                             return TEXT("None");
		}
	}

	struct FClientPilotState
	{
		EBullPilotPhase Phase = EBullPilotPhase::Init;
		float PhaseEnteredAt = 0.f;
		float LastElapsed = -1000.f;

		// Normal controller input tracking (keys only; zero direct RPC or rotation cheats)
		TMap<FKey, bool> HeldKeys;
		TArray<FKey> PendingRelease;

		// Deterministic ring placement
		bool bSlotInit = false;
		float BaseAngleDeg = 180.f;
		float RingRadiusCm = 1280.f;

		// Combat pacing & hit confirmation
		bool bLoggedNetConfig = false;
		bool bHoldingDraw = false;
		float DrawStartedAt = -10.f;
		float NextSwapRetryAt = 0.f;
		float LastActionAt = -10.f;
		float AimStartedAt = -10.f;
		bool bWasAiming = false;
		float LastDodgeAt = -10.f;
		bool bLandedHit = false;
		uint32 LastObservedImpactSerial = 0;
		int32 ShotsWithoutHit = 0;
		float DeathObservedAt = -1.f;

		// ~10 Hz + edge-triggered snapshot state
		float NextSampleAt = 0.f;
		float LastSampleAt = -10.f;
		int32 SampledHp = INDEX_NONE;
		int32 SampledBroken = INDEX_NONE;
		int32 SampledScaled = INDEX_NONE;
		int32 SampledDead = INDEX_NONE;
		int32 SampledWeapon = INDEX_NONE;
		FString SampledPhase;
	};

	struct FServerSamplerState
	{
		TWeakObjectPtr<UWorld> World;
		float NextNetStatsAt = 0.f;
		bool bEmittedKillTally = false;
		bool bEmittedNetConfig = false;
	};

	TMap<TWeakObjectPtr<ACalyxController>, FClientPilotState> GClientStates;
	FServerSamplerState GServerState;

	FString EscapeJson(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (TCHAR Ch : In)
		{
			if (Ch == TEXT('"') || Ch == TEXT('\\') || Ch < 32)
			{
				Out.AppendChar(TEXT('_'));
			}
			else
			{
				Out.AppendChar(Ch);
			}
		}
		return Out.IsEmpty() ? FString(TEXT("none")) : Out;
	}

	ABellowBull* FindBull(const UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ABellowBull> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				return *It;
			}
		}
		return nullptr;
	}

	FString ResolveStableGuestId(const ACalyxCharacter* Player)
	{
		if (!IsValid(Player))
		{
			return FString();
		}
		const FString& Id = Player->HuntGuestId();
		return !Id.IsEmpty() ? Id : FString::Printf(TEXT("seat:%u"), static_cast<uint32>(Player->Seat));
	}

	FViewport* GetViewportPtr()
	{
		return (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->Viewport : nullptr;
	}

	void InjectKey(ACalyxController* Controller, const FKey& Key, bool bDown)
	{
		const FInputKeyEventArgs Args(
			GetViewportPtr(),
			UInputDeviceLibrary::GetDefaultInputDevice(),
			Key,
			bDown ? IE_Pressed : IE_Released,
			bDown ? 1.f : 0.f,
			false,
			FPlatformTime::Cycles64());
		Controller->InputKey(Args);
	}

	void HoldKey(ACalyxController* Controller, FClientPilotState& State, const FKey& Key, bool bDown)
	{
		bool& bWasDown = State.HeldKeys.FindOrAdd(Key, false);
		if (bWasDown == bDown)
		{
			return;
		}
		bWasDown = bDown;
		InjectKey(Controller, Key, bDown);
	}

	void TapKey(ACalyxController* Controller, FClientPilotState& State, const FKey& Key)
	{
		HoldKey(Controller, State, Key, true);
		State.PendingRelease.AddUnique(Key);
	}

	void ReleasePendingTaps(ACalyxController* Controller, FClientPilotState& State)
	{
		for (const FKey& Key : State.PendingRelease)
		{
			HoldKey(Controller, State, Key, false);
		}
		State.PendingRelease.Reset();
	}

	void ReleaseAllKeys(ACalyxController* Controller, FClientPilotState& State)
	{
		TArray<FKey> KeysToRelease;
		for (const TPair<FKey, bool>& Pair : State.HeldKeys)
		{
			if (Pair.Value)
			{
				KeysToRelease.Add(Pair.Key);
			}
		}
		for (const FKey& Key : KeysToRelease)
		{
			HoldKey(Controller, State, Key, false);
		}
		State.PendingRelease.Reset();
		State.bHoldingDraw = false;
	}

	void InjectMouse(ACalyxController* Controller, float DeltaX, float DeltaY, float Dt)
	{
		FViewport* VP = GetViewportPtr();
		const FInputDeviceId Dev = UInputDeviceLibrary::GetDefaultInputDevice();
		const uint64 Cycles = FPlatformTime::Cycles64();
		if (FMath::Abs(DeltaX) > KINDA_SMALL_NUMBER)
		{
			Controller->InputKey(FInputKeyEventArgs(VP, Dev, EKeys::MouseX, DeltaX, Dt, 1, Cycles));
		}
		if (FMath::Abs(DeltaY) > KINDA_SMALL_NUMBER)
		{
			Controller->InputKey(FInputKeyEventArgs(VP, Dev, EKeys::MouseY, DeltaY, Dt, 1, Cycles));
		}
	}

	/** Matches CalyxStrikes.cpp over-shoulder bow sight ray and drives camera purely via MouseX/MouseY. */
	void AimAtPoint(
		ACalyxController* Controller,
		const ACalyxCharacter* Me,
		const FVector& TargetWorld,
		float Dt,
		float& OutAbsYawErr,
		float& OutAbsPitchErr)
	{
		const FRotator View = Controller->GetControlRotation();
		const FRotationMatrix ViewM(View);
		const FVector RayOrigin = Me->GetActorLocation() + FVector(0.f, 0.f, 55.f)
			+ ViewM.GetUnitAxis(EAxis::Y) * 48.f
			+ ViewM.GetUnitAxis(EAxis::Z) * 22.f;

		FRotator Want = (TargetWorld - RayOrigin).Rotation();
		Want.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Want.Pitch), -52.f, 38.f);

		const float DYaw = FRotator::NormalizeAxis(Want.Yaw - View.Yaw);
		const float DPitch = FRotator::NormalizeAxis(Want.Pitch - View.Pitch);
		OutAbsYawErr = FMath::Abs(DYaw);
		OutAbsPitchErr = FMath::Abs(DPitch);

		float SensX = 0.07f;
		float SensY = 0.07f;
		if (Controller->PlayerInput)
		{
			const float SX = Controller->PlayerInput->GetMouseSensitivityX();
			const float SY = Controller->PlayerInput->GetMouseSensitivityY();
			if (SX > 0.001f) SensX = SX;
			if (SY > 0.001f) SensY = SY;
		}

		const float AimScale = Me->bAiming ? 0.6f : 1.f;
		const float Gain = FMath::Clamp(Dt * 12.f, 0.16f, 0.50f);
		constexpr float MaxStepDeg = 32.f;
		const float StepYaw = FMath::Clamp(DYaw * Gain, -MaxStepDeg, MaxStepDeg);
		const float StepPitch = FMath::Clamp(DPitch * Gain, -MaxStepDeg, MaxStepDeg);

		const float RawX = StepYaw / (SensX * 2.5f * AimScale);
		const float RawY = StepPitch / (SensY * 2.5f * AimScale);
		InjectMouse(Controller, RawX, RawY, Dt);
	}

	void SteerWithWASD(ACalyxController* Controller, FClientPilotState& State, const FVector& DesiredMoveDir2D)
	{
		if (DesiredMoveDir2D.SizeSquared2D() < 0.04f)
		{
			HoldKey(Controller, State, EKeys::W, false);
			HoldKey(Controller, State, EKeys::S, false);
			HoldKey(Controller, State, EKeys::A, false);
			HoldKey(Controller, State, EKeys::D, false);
			return;
		}

		const FVector Dir = DesiredMoveDir2D.GetSafeNormal2D();
		const FRotator Flat(0.f, Controller->GetControlRotation().Yaw, 0.f);
		const FVector FlatFwd = Flat.RotateVector(FVector::ForwardVector);
		const FVector FlatRight = Flat.RotateVector(FVector::RightVector);

		const float F = FVector::DotProduct(Dir, FlatFwd);
		const float R = FVector::DotProduct(Dir, FlatRight);
		HoldKey(Controller, State, EKeys::W, F > 0.25f);
		HoldKey(Controller, State, EKeys::S, F < -0.25f);
		HoldKey(Controller, State, EKeys::D, R > 0.25f);
		HoldKey(Controller, State, EKeys::A, R < -0.25f);
	}

	FVector ClampToCombatFloor(const FVector& Point, const FVector& ArenaCenter)
	{
		FVector Local = Point - ArenaCenter;
		Local.Z = 0.0;
		const double Dist = Local.Size2D();
		if (Dist > static_cast<double>(CombatFloorRadiusCm) && Dist > 1.0)
		{
			Local *= (static_cast<double>(CombatFloorRadiusCm) / Dist);
		}
		if (Local.X < static_cast<double>(SafeAlcoveMinFightX))
		{
			Local.X = static_cast<double>(SafeAlcoveMinFightX);
		}
		return FVector(ArenaCenter.X + Local.X, ArenaCenter.Y + Local.Y, ArenaCenter.Z);
	}

	FVector ComputeSeparationVector(const UWorld* World, const ACalyxCharacter* Me, float MinSepCm)
	{
		FVector Push = FVector::ZeroVector;
		if (!World || !Me)
		{
			return Push;
		}
		const FVector MyPos = Me->GetActorLocation();
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Other = *It;
			if (!IsValid(Other) || Other == Me)
			{
				continue;
			}
			FVector Away = MyPos - Other->GetActorLocation();
			Away.Z = 0.f;
			const float Dist = Away.Size();
			if (Dist > 1.f && Dist < MinSepCm)
			{
				Push += (Away / Dist) * ((MinSepCm - Dist) / MinSepCm);
			}
			else if (Dist <= 1.f)
			{
				const float A = FMath::DegreesToRadians(Me->Seat * 137.5f);
				Push += FVector(FMath::Cos(A), FMath::Sin(A), 0.f);
			}
		}
		return Push;
	}

	float LocalBearingDeg(const FVector& Point, const FVector& CastOrigin, const FVector& CastDir2D)
	{
		FVector Fwd = CastDir2D;
		Fwd.Z = 0.0;
		if (!Fwd.Normalize())
		{
			return 0.f;
		}
		const FVector Right(-Fwd.Y, Fwd.X, 0.0);
		FVector Delta = Point - CastOrigin;
		Delta.Z = 0.0;
		if (Delta.SizeSquared2D() < 1.0)
		{
			return 0.f;
		}
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(
			FVector::DotProduct(Right, Delta),
			FVector::DotProduct(Fwd, Delta))));
	}

	void EmitAction(const UWorld* World, const ACalyxCharacter* Me, EBullPilotPhase Phase, const TCHAR* Action, const TCHAR* Detail)
	{
		if (!FCalyxTelemetry::On() || !World || !Me)
		{
			return;
		}
		FCalyxTelemetry::Event(
			World,
			TEXT("hunt_action"),
			FString::Printf(
				TEXT("\"me\":\"%s\",\"phase\":\"%s\",\"action\":\"%s\",\"detail\":\"%s\""),
				*EscapeJson(Me->SeatName()),
				PhaseName(Phase),
				Action,
				Detail));
	}

	void EnterPhase(const UWorld* World, const ACalyxCharacter* Me, FClientPilotState& State, EBullPilotPhase Next, float Elapsed)
	{
		if (State.Phase == Next)
		{
			return;
		}
		State.Phase = Next;
		State.PhaseEnteredAt = Elapsed;
		EmitAction(World, Me, Next, TEXT("phase"), PhaseName(Next));
	}

	void EmitClientNetConfig(const UWorld* World, const ACalyxCharacter* Me)
	{
		if (!World || !Me || !FCalyxTelemetry::On())
		{
			return;
		}
		const UNetDriver* NetDriver = World->GetNetDriver();
		const UNetConnection* ServerConn = NetDriver ? NetDriver->ServerConnection.Get() : nullptr;
		const bool bConnected = (ServerConn != nullptr && ServerConn->GetConnectionState() == USOCK_Open);
		int32 PktLag = 0;
		int32 PktLoss = 0;
#if DO_ENABLE_NET_TEST
		if (NetDriver)
		{
			PktLag = NetDriver->PacketSimulationSettings.PktLag;
			PktLoss = NetDriver->PacketSimulationSettings.PktLoss;
		}
#endif
		FCalyxTelemetry::Event(
			World,
			TEXT("net_config"),
			FString::Printf(
				TEXT("\"role\":\"client\",\"me\":\"%s\",\"pktLag\":%d,\"pktLoss\":%d,\"connected\":%d"),
				*EscapeJson(Me->SeatName()),
				PktLag,
				PktLoss,
				bConnected ? 1 : 0));
	}

	void EmitSnapshot(
		const UWorld* World,
		float Elapsed,
		bool bIsServer,
		const ACalyxCharacter* Me,
		const FClientPilotState* PilotState)
	{
		if (!World || !FCalyxTelemetry::On())
		{
			return;
		}

		const ABellowBull* Bull = FindBull(World);
		FString Out;
		Out.Reserve(3072);

		const float FrameMs = World->GetDeltaSeconds() * 1000.f;
		if (bIsServer)
		{
			const double WorkMs = FMath::Max(0.0, FApp::GetDeltaTime() - FApp::GetIdleTime()) * 1000.0;
			Out += FString::Printf(
				TEXT("\"role\":\"server\",\"me\":\"server\",\"elapsed\":%.3f,\"ms\":%.2f,\"workMs\":%.3f"),
				Elapsed,
				FrameMs,
				WorkMs);
		}
		else
		{
			const FString MeName = Me ? EscapeJson(Me->SeatName()) : FString(TEXT("?"));
			const UCalyxMovement* MoveComp = Me ? Cast<UCalyxMovement>(Me->GetCharacterMovement()) : nullptr;
			const int32 Corrections = MoveComp ? MoveComp->Corrections : 0;
			const float LargestCorr = MoveComp ? MoveComp->LargestCorrection : 0.f;
			Out += FString::Printf(
				TEXT("\"role\":\"client\",\"me\":\"%s\",\"elapsed\":%.3f,\"phase\":\"%s\",\"ms\":%.2f,\"corr\":%d,\"corrMax\":%.1f"),
				*MeName,
				Elapsed,
				PilotState ? PhaseName(PilotState->Phase) : TEXT("none"),
				FrameMs,
				Corrections,
				LargestCorr);
		}

		if (Bull)
		{
			const FVector BP = Bull->GetActorLocation();
			Out += FString::Printf(
				TEXT(",\"bull\":{\"p\":[%.1f,%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"maxHp\":%d,\"lvHp\":%d,\"lvMaxHp\":%d,\"rvHp\":%d,\"rvMaxHp\":%d,\"broken\":%u,\"scaled\":%d,\"participants\":%d,\"dead\":%d,\"phase\":\"%s\",\"cast\":\"%s\",\"down01\":%.3f,\"epoch\":%u}"),
				BP.X, BP.Y, BP.Z,
				Bull->GetActorRotation().Yaw,
				Bull->Hp(),
				Bull->MaxHp(),
				Bull->PartHp(BellowBullRules::LeftValvePart),
				Bull->PartMaxHp(BellowBullRules::LeftValvePart),
				Bull->PartHp(BellowBullRules::RightValvePart),
				Bull->PartMaxHp(BellowBullRules::RightValvePart),
				static_cast<uint32>(Bull->BrokenMask()),
				Bull->ScaledPlayers(),
				Bull->ParticipantCount(),
				Bull->IsDead() ? 1 : 0,
				Bull->CurrentPhaseName(),
				TelegraphName(Bull->ActiveTelegraph()),
				Bull->Down01(),
				Bull->Epoch());
		}
		else
		{
			Out += TEXT(",\"bull\":null");
		}

		TArray<const ACalyxCharacter*> Players;
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				Players.Add(*It);
			}
		}
		Players.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B) { return A.Seat < B.Seat; });

		Out += FString::Printf(TEXT(",\"nPlayers\":%d,\"players\":{"), Players.Num());
		for (int32 I = 0; I < Players.Num(); ++I)
		{
			const ACalyxCharacter* C = Players[I];
			const UHuntPlayerComponent* Comp = C->Hunt.Get();
			const FVector P = C->GetActorLocation();
			const int32 Contrib = (bIsServer && Bull) ? Bull->ContributionOf(ResolveStableGuestId(C)) : -1;
			if (I > 0)
			{
				Out += TEXT(",");
			}
			Out += FString::Printf(
				TEXT("\"%s\":{\"seat\":%d,\"p\":[%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"wp\":%d,\"aim\":%d,\"atk\":%d,\"down\":%d,\"contrib\":%d}"),
				*EscapeJson(C->SeatName()),
				static_cast<int32>(C->Seat),
				P.X, P.Y,
				C->GetActorRotation().Yaw,
				Comp ? Comp->Hp : -1,
				static_cast<int32>(C->Weapon),
				C->bAiming ? 1 : 0,
				static_cast<int32>(C->LastAttack.Serial),
				(Comp && Comp->IsDowned()) ? 1 : 0,
				Contrib);
		}
		Out += TEXT("}");

		FCalyxTelemetry::Event(World, TEXT("hunt"), Out);
	}

	void MaybeSampleClient(
		const UWorld* World,
		float Elapsed,
		const ACalyxCharacter* Me,
		const ABellowBull* Bull,
		FClientPilotState& State)
	{
		if (!FCalyxTelemetry::On() || Elapsed < 0.f)
		{
			return;
		}

		const int32 CurHp = Bull ? Bull->Hp() : INDEX_NONE;
		const int32 CurBroken = Bull ? static_cast<int32>(Bull->BrokenMask()) : INDEX_NONE;
		const int32 CurScaled = Bull ? Bull->ScaledPlayers() : INDEX_NONE;
		const int32 CurDead = Bull ? (Bull->IsDead() ? 1 : 0) : INDEX_NONE;
		const int32 CurWp = Me ? static_cast<int32>(Me->Weapon) : INDEX_NONE;
		const FString CurPhase = Bull ? Bull->CurrentPhaseName() : TEXT("none");

		const bool bChanged =
			CurHp != State.SampledHp
			|| CurBroken != State.SampledBroken
			|| CurScaled != State.SampledScaled
			|| CurDead != State.SampledDead
			|| CurWp != State.SampledWeapon
			|| CurPhase != State.SampledPhase;

		const bool bPeriodicDue = Elapsed >= State.NextSampleAt;
		const bool bEdgeDue = bChanged && (Elapsed - State.LastSampleAt >= MinEdgeSampleGapSec);
		if (!bPeriodicDue && !bEdgeDue)
		{
			return;
		}

		EmitSnapshot(World, Elapsed, false, Me, &State);
		State.LastSampleAt = Elapsed;
		if (bPeriodicDue)
		{
			State.NextSampleAt = FMath::Max(State.NextSampleAt + SampleIntervalSec, Elapsed + SampleIntervalSec * 0.5f);
		}
		State.SampledHp = CurHp;
		State.SampledBroken = CurBroken;
		State.SampledScaled = CurScaled;
		State.SampledDead = CurDead;
		State.SampledWeapon = CurWp;
		State.SampledPhase = CurPhase;
	}

	void PruneStaleStates()
	{
		if (GClientStates.Num() <= 24)
		{
			return;
		}
		for (auto It = GClientStates.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}

	FVector SelectAimTarget(const ACalyxCharacter* Me, const ABellowBull* Bull, const FClientPilotState& State)
	{
		const FVector BullVel = Bull->GetVelocity();
		// Server traces bow shots at RPC arrival (~60 ms one-way lag), so lead gently and cap lead
		// inside the boss silhouette so shots stay accurate even during 900 cm/s Rush bursts.
		FVector Lead = BullVel * 0.055f;
		Lead.Z = 0.f;
		const float LeadSize = Lead.Size2D();
		if (LeadSize > 75.f)
		{
			Lead *= (75.f / LeadSize);
		}

		// Guarantee first tag and quick recovery after misses by aiming squarely at center mass.
		if (!State.bLandedHit || State.ShotsWithoutHit >= 2)
		{
			return Bull->TargetCenter() + Lead;
		}

		const int32 Seat = static_cast<int32>(Me->Seat);
		const int32 Role = Seat % 3;
		if (Role == 0 && !Bull->IsLeftValveBroken())
		{
			return Bull->PartCenter(BellowBullRules::LeftValvePart) + Lead;
		}
		if (Role == 1 && !Bull->IsRightValveBroken())
		{
			return Bull->PartCenter(BellowBullRules::RightValvePart) + Lead;
		}
		return Bull->TargetCenter() + Lead;
	}
} // namespace

bool IsEnabled()
{
	static const bool bEnabled =
		FParse::Param(FCommandLine::Get(), TEXT("HuntTest"))
		&& FParse::Param(FCommandLine::Get(), TEXT("HuntBull"));
	return bEnabled;
}

FTransform FoundryRingSpawnTransform(uint8 Seat)
{
	const FVector Center = BellowBullRules::DefaultArenaCenter();
	const FVector BossHome = Center + BellowBullRules::HomeOffset();
	const int32 Slot = (Seat % 2 == 1) ? ((static_cast<int32>(Seat) + 1) / 2) : (-static_cast<int32>(Seat) / 2);
	const double AngleDeg = 180.0 + static_cast<double>(Slot) * 18.0;
	const double AngleRad = FMath::DegreesToRadians(AngleDeg);
	const FVector SpawnPos(
		Center.X + FMath::Cos(AngleRad) * SpawnRingRadiusCm,
		Center.Y + FMath::Sin(AngleRad) * SpawnRingRadiusCm,
		Center.Z + 95.0);
	const FRotator Facing = (BossHome - SpawnPos).GetSafeNormal2D().Rotation();
	return FTransform(FRotator(0.f, Facing.Yaw, 0.f), SpawnPos);
}

void SpawnBoss(UWorld* World)
{
	if (!IsEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (FindBull(World))
	{
		return;
	}

	const FVector Home = BellowBullRules::DefaultArenaCenter() + BellowBullRules::HomeOffset();
	const FTransform Xform(FRotator(0.f, BellowBullRules::HomeYawDeg, 0.f), Home);
	if (ABellowBull* Boss = World->SpawnActorDeferred<ABellowBull>(
		ABellowBull::StaticClass(),
		Xform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		Boss->ConfigureArena(BellowBullRules::DefaultArenaCenter());
		Boss->FinishSpawning(Xform);
		UE_LOG(LogCalyx, Display, TEXT("HuntBullPilot: spawned Alpha Bellow-Bull at %s hp=%d/%d scaled=%d"),
			*Boss->GetActorLocation().ToCompactString(), Boss->Hp(), Boss->MaxHp(), Boss->ScaledPlayers());
	}
}

void EmitServerNetConfig(UWorld* World)
{
	if (!World || !FCalyxTelemetry::On() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const UNetDriver* NetDriver = World->GetNetDriver();
	const ABellowBull* Bull = FindBull(World);
	const int32 MaxTickRate = NetDriver ? NetDriver->GetNetServerMaxTickRate() : 0;
	const int32 Conns = NetDriver ? NetDriver->ClientConnections.Num() : 0;
	int32 PktLag = 0;
	int32 PktLoss = 0;
#if DO_ENABLE_NET_TEST
	if (NetDriver)
	{
		PktLag = NetDriver->PacketSimulationSettings.PktLag;
		PktLoss = NetDriver->PacketSimulationSettings.PktLoss;
	}
#endif
	const float BullNetHz = Bull ? Bull->GetNetUpdateFrequency() : 0.f;
	const float CharNetHz = GetDefault<ACalyxCharacter>()->GetNetUpdateFrequency();

	FCalyxTelemetry::Event(
		World,
		TEXT("net_config"),
		FString::Printf(
			TEXT("\"role\":\"server\",\"target\":\"bellow_bull\",\"netServerMaxTickRate\":%d,\"pktLag\":%d,\"pktLoss\":%d,\"connections\":%d,\"bullNetUpdateHz\":%.1f,\"charNetUpdateHz\":%.1f"),
			MaxTickRate,
			PktLag,
			PktLoss,
			Conns,
			BullNetHz,
			CharNetHz));
	GServerState.World = World;
	GServerState.bEmittedNetConfig = true;
}

void EmitServerNetStats(UWorld* World, bool bFinal)
{
	if (!World || !FCalyxTelemetry::On() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const UNetDriver* NetDriver = World->GetNetDriver();
	if (!NetDriver)
	{
		return;
	}
	FCalyxTelemetry::Event(
		World,
		TEXT("net_stats"),
		FString::Printf(
			TEXT("\"role\":\"server\",\"final\":%d,\"conns\":%d,\"inBps\":%u,\"outBps\":%u,\"inBytes\":%u,\"outBytes\":%u,\"inPkts\":%u,\"outPkts\":%u,\"inLost\":%u,\"outLost\":%u"),
			bFinal ? 1 : 0,
			NetDriver->ClientConnections.Num(),
			NetDriver->InBytesPerSecond,
			NetDriver->OutBytesPerSecond,
			NetDriver->InTotalBytes,
			NetDriver->OutTotalBytes,
			NetDriver->InTotalPackets,
			NetDriver->OutTotalPackets,
			NetDriver->InTotalPacketsLost,
			NetDriver->OutTotalPacketsLost));
}

void EmitServerTally(UWorld* World, bool bFinal)
{
	if (!World || !FCalyxTelemetry::On() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const ABellowBull* Bull = FindBull(World);
	if (!Bull)
	{
		return;
	}

	TArray<const ACalyxCharacter*> Players;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			Players.Add(*It);
		}
	}
	Players.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B) { return A.Seat < B.Seat; });
	if (bFinal && GServerState.bEmittedKillTally && Players.IsEmpty())
	{
		return;
	}

	int64 TotalContrib = 0;
	FString MapJson;
	MapJson.Reserve(512);
	for (int32 I = 0; I < Players.Num(); ++I)
	{
		const ACalyxCharacter* C = Players[I];
		const int32 Contrib = Bull->ContributionOf(ResolveStableGuestId(C));
		TotalContrib += Contrib;
		if (I > 0)
		{
			MapJson += TEXT(",");
		}
		MapJson += FString::Printf(TEXT("\"%s\":%d"), *EscapeJson(C->SeatName()), Contrib);
	}

	FCalyxTelemetry::Event(
		World,
		TEXT("bull_tally"),
		FString::Printf(
			TEXT("\"final\":%d,\"epoch\":%u,\"scaled\":%d,\"maxHp\":%d,\"hp\":%d,\"dead\":%d,\"broken\":%u,\"participants\":%d,\"totalContrib\":%lld,\"players\":{%s}"),
			bFinal ? 1 : 0,
			Bull->Epoch(),
			Bull->ScaledPlayers(),
			Bull->MaxHp(),
			Bull->Hp(),
			Bull->IsDead() ? 1 : 0,
			static_cast<uint32>(Bull->BrokenMask()),
			Bull->ParticipantCount(),
			TotalContrib,
			*MapJson));
}

void SampleServer(UWorld* World, float Elapsed)
{
	if (!World || !FCalyxTelemetry::On())
	{
		return;
	}

	if (GServerState.World.Get() != World)
	{
		GServerState = FServerSamplerState();
		GServerState.World = World;
	}
	if (!GServerState.bEmittedNetConfig)
	{
		EmitServerNetConfig(World);
	}

	EmitSnapshot(World, Elapsed, true, nullptr, nullptr);

	if (Elapsed >= GServerState.NextNetStatsAt)
	{
		EmitServerNetStats(World, false);
		GServerState.NextNetStatsAt = Elapsed + NetStatsIntervalSec;
	}

	if (!GServerState.bEmittedKillTally)
	{
		if (const ABellowBull* Bull = FindBull(World); Bull && Bull->IsDead())
		{
			GServerState.bEmittedKillTally = true;
			EmitServerTally(World, false);
			EmitServerNetStats(World, false);
		}
	}
}

bool ShouldMainClientExit(const ACalyxController* Controller, float Elapsed)
{
	if (!Controller || !Controller->IsLocalController())
	{
		return false;
	}
	const UWorld* World = Controller->GetWorld();
	if (!World || IsHuntGuestWorld(World))
	{
		return false;
	}
	if (const FClientPilotState* State = GClientStates.Find(const_cast<ACalyxController*>(Controller)))
	{
		return State->DeathObservedAt >= 0.f && (Elapsed - State->DeathObservedAt) >= PostKillExitGraceSec;
	}
	return false;
}

void RunClient(ACalyxController* Controller, float Elapsed, float Dt)
{
	if (!Controller || !Controller->IsLocalController())
	{
		return;
	}
	UWorld* World = Controller->GetWorld();
	if (!World)
	{
		return;
	}

	PruneStaleStates();
	FClientPilotState& State = GClientStates.FindOrAdd(Controller);
	if (Elapsed < State.LastElapsed - 1.0f)
	{
		State = FClientPilotState();
	}
	State.LastElapsed = Elapsed;

	// Finish single-frame key taps from the prior tick.
	ReleasePendingTaps(Controller, State);

	if (Elapsed < 0.f)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	const float SafeDt = FMath::Clamp(Dt > 0.f ? Dt : World->GetDeltaSeconds(), 0.001f, 0.1f);
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(Controller->GetPawn());
	if (!Me)
	{
		return;
	}

	if (!State.bLoggedNetConfig)
	{
		State.bLoggedNetConfig = true;
		EmitClientNetConfig(World, Me);
	}

	const int32 Seat = FMath::Clamp(static_cast<int32>(Me->Seat), 0, 19);
	if (!State.bSlotInit)
	{
		const int32 Slot = (Seat % 2 == 1) ? ((Seat + 1) / 2) : (-Seat / 2);
		State.BaseAngleDeg = 180.f + static_cast<float>(Slot) * 18.f;
		State.RingRadiusCm = 1180.f + static_cast<float>(Seat % 4) * 135.f; // 11.8m .. 15.85m
		State.bSlotInit = true;
	}

	ABellowBull* Bull = FindBull(World);
	MaybeSampleClient(World, Elapsed, Me, Bull, State);

	if (!Bull)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	// Track authoritative hit receipts returned to this client via ClientStrike.
	for (const FCalyxImpact& Impact : Me->RecentImpacts())
	{
		if (Impact.Serial > State.LastObservedImpactSerial)
		{
			State.LastObservedImpactSerial = Impact.Serial;
			if (Impact.Target.Get() == Bull && Impact.Amount > 0)
			{
				State.bLandedHit = true;
				State.ShotsWithoutHit = 0;
			}
		}
	}

	// Track aim settle time.
	if (Me->bAiming && !State.bWasAiming)
	{
		State.AimStartedAt = Elapsed;
	}
	State.bWasAiming = Me->bAiming;

	// If boss is dead, release combat inputs and hold cleanly so every client records death.
	if (Bull->IsDead())
	{
		if (State.DeathObservedAt < 0.f)
		{
			State.DeathObservedAt = Elapsed;
		}
		EnterPhase(World, Me, State, EBullPilotPhase::VictoryHold, Elapsed);
		ReleaseAllKeys(Controller, State);
		return;
	}

	// If downed, wait calmly while teammates finish or revive (zero cheats).
	if (Me->Hunt && Me->Hunt->IsDefeated())
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	const FVector ArenaCenter = Bull->ArenaCenterLocation();
	const FVector MyPos = Me->GetActorLocation();
	const FVector BullPos = Bull->GetActorLocation();
	const float DistToBull = FVector::Dist2D(MyPos, BullPos);

	// Phase 1: brief staggered start so initial Spear state is sampled cleanly.
	if (State.Phase == EBullPilotPhase::Init)
	{
		float DummyYaw = 0.f, DummyPitch = 0.f;
		AimAtPoint(Controller, Me, Bull->TargetCenter(), SafeDt, DummyYaw, DummyPitch);
		const float StartDelay = 0.20f + static_cast<float>(Seat % 5) * 0.06f;
		if (Elapsed >= StartDelay)
		{
			EnterPhase(World, Me, State, EBullPilotPhase::SwapToBow, Elapsed);
			State.NextSwapRetryAt = Elapsed;
		}
		return;
	}

	// Phase 2: swap to Hunter Bow via real Q key press.
	if (State.Phase == EBullPilotPhase::SwapToBow)
	{
		float DummyYaw = 0.f, DummyPitch = 0.f;
		AimAtPoint(Controller, Me, Bull->TargetCenter(), SafeDt, DummyYaw, DummyPitch);
		if (Me->Weapon == ECalyxWeapon::Bow)
		{
			EnterPhase(World, Me, State, EBullPilotPhase::Engage, Elapsed);
		}
		else if (Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			EmitAction(World, Me, State.Phase, TEXT("tap_Q"), TEXT("to_bow"));
			State.NextSwapRetryAt = Elapsed + 0.70f;
		}
		return;
	}

	// Ensure we stay on Bow during Engage.
	if (Me->Weapon != ECalyxWeapon::Bow)
	{
		if (State.bHoldingDraw)
		{
			HoldKey(Controller, State, EKeys::LeftMouseButton, false);
			State.bHoldingDraw = false;
		}
		if (Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			State.NextSwapRetryAt = Elapsed + 0.70f;
		}
	}

	// ---- Real movement & telegraph evasion ----
	bool bEvading = false;
	bool bWantSprint = false;
	FVector WishMoveDir = FVector::ZeroVector;
	const EBellowBullPhase BossPhase = Bull->Phase();
	const bool bCanDodge = !Me->Combat || Me->Combat->CanDodge();

	auto CancelDraw = [&]()
	{
		if (State.bHoldingDraw)
		{
			HoldKey(Controller, State, EKeys::LeftMouseButton, false);
			State.bHoldingDraw = false;
		}
	};

	// Never linger in the safe arrival alcove (ServerHit rejects attacks from the alcove).
	if (BellowBullRules::IsInArrivalAlcove(MyPos, ArenaCenter))
	{
		CancelDraw();
		WishMoveDir = FVector(1.f, 0.f, 0.f);
		bWantSprint = true;
		bEvading = true;
	}
	// Red Line (Brace / Rush): sidestep perpendicular out of the 180 cm corridor.
	else if (BossPhase == EBellowBullPhase::Brace || BossPhase == EBellowBullPhase::Rush)
	{
		const FVector Origin = Bull->CastOrigin();
		const FVector Dir = Bull->CastDir();
		const FVector Right(-Dir.Y, Dir.X, 0.0);
		const FVector Delta = MyPos - Origin;
		const double Along = FVector::DotProduct(Dir, Delta);
		const double Lat = FVector::DotProduct(Right, Delta);
		const float SafeLat = Bull->CastRadius() + 170.f;
		if (Along >= -180.0 && Along <= static_cast<double>(Bull->CastLength()) + 220.0
			&& FMath::Abs(Lat) < static_cast<double>(SafeLat))
		{
			CancelDraw();
			const double Sign = (Lat >= 0.0) ? 1.0 : -1.0;
			WishMoveDir = (Right * Sign).GetSafeNormal2D();
			bWantSprint = true;
			bEvading = true;
			if (bCanDodge && (BossPhase == EBellowBullPhase::Rush || Bull->CastTimeRemainingSec() <= 0.35f)
				&& (Elapsed - State.LastDodgeAt) > 1.25f)
			{
				TapKey(Controller, State, EKeys::SpaceBar);
				State.LastDodgeAt = Elapsed;
				EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("rush_evade"));
			}
		}
	}
	// Red Circle (Heave / Smash): step or dodge outside 480 cm smash radius.
	else if (BossPhase == EBellowBullPhase::Heave || (BossPhase == EBellowBullPhase::Smash && Bull->Smash01() < 0.32f))
	{
		const FVector Center = Bull->CastOrigin();
		const float SafeR = Bull->CastRadius() + 130.f;
		if (FVector::Dist2D(MyPos, Center) < SafeR)
		{
			CancelDraw();
			FVector Away = (MyPos - Center).GetSafeNormal2D();
			if (Away.IsNearlyZero())
			{
				Away = FVector(1.f, 0.f, 0.f);
			}
			WishMoveDir = Away;
			bWantSprint = true;
			bEvading = true;
			if (bCanDodge && Bull->CastTimeRemainingSec() <= 0.32f && (Elapsed - State.LastDodgeAt) > 1.25f)
			{
				TapKey(Controller, State, EKeys::SpaceBar);
				State.LastDodgeAt = Elapsed;
				EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("smash_evade"));
			}
		}
	}
	// Red Cone (Vent): evade active sweep jet if within cone length and not on safe flank.
	else if (BossPhase == EBellowBullPhase::Vent && Bull->IsVentJetActive())
	{
		const FVector Origin = Bull->CastOrigin();
		const FVector Dir = Bull->CastDir();
		if (FVector::Dist2D(MyPos, Origin) <= Bull->CastLength() + 70.f)
		{
			const float MyYaw = LocalBearingDeg(MyPos, Origin, Dir);
			const float JetYaw = Bull->CurrentSweepYawDeg();
			const bool bOnSafeSide =
				(Bull->SafeSide() == EBellowBullSafeSide::Left && MyYaw < -8.f)
				|| (Bull->SafeSide() == EBellowBullSafeSide::Right && MyYaw > 8.f);
			if (!bOnSafeSide && FMath::Abs(MyYaw - JetYaw) <= 22.f)
			{
				CancelDraw();
				const FVector Right(-Dir.Y, Dir.X, 0.0);
				WishMoveDir = (-Right * 0.8f - Dir * 0.6f).GetSafeNormal2D();
				bWantSprint = true;
				bEvading = true;
				if (bCanDodge && (Elapsed - State.LastDodgeAt) > 1.25f)
				{
					TapKey(Controller, State, EKeys::SpaceBar);
					State.LastDodgeAt = Elapsed;
					EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("vent_evade"));
				}
			}
		}
	}

	// Standard distributed orbit / Gold Pressure Ring soak positioning.
	if (!bEvading)
	{
		FVector DesiredSlot;
		if (BossPhase == EBellowBullPhase::Pressure && FVector::Dist2D(MyPos, Bull->CastOrigin()) <= 950.f)
		{
			// Nearby seats step into the Gold Pressure Ring to contain collapse while still firing.
			const float SpreadAngle = FMath::DegreesToRadians(State.BaseAngleDeg);
			DesiredSlot = ClampToCombatFloor(
				Bull->CastOrigin() + FVector(FMath::Cos(SpreadAngle), FMath::Sin(SpreadAngle), 0.f) * 190.f,
				ArenaCenter);
		}
		else
		{
			const float AngleRad = FMath::DegreesToRadians(State.BaseAngleDeg);
			const FVector RawSlot = BullPos + FVector(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.f) * State.RingRadiusCm;
			DesiredSlot = ClampToCombatFloor(RawSlot, ArenaCenter);
		}

		FVector ToSlot = DesiredSlot - MyPos;
		ToSlot.Z = 0.f;
		const float SlotErr = ToSlot.Size();
		if (SlotErr > 120.f)
		{
			WishMoveDir = ToSlot / SlotErr;
		}
		WishMoveDir += ComputeSeparationVector(World, Me, 180.f) * 1.15f;

		// Keep clear of the boss body if it rushes close.
		if (DistToBull < 420.f)
		{
			const FVector Away = (MyPos - BullPos).GetSafeNormal2D();
			WishMoveDir = (WishMoveDir + Away * 1.6f).GetSafeNormal2D();
		}

		// Don't sprint while securing our opening tag; sprint only for large reposition moves.
		bWantSprint = State.bLandedHit && SlotErr > 480.f && !State.bHoldingDraw;
	}

	// ---- Real camera aiming & bow ability/draw loop ----
	const FVector AimTarget = SelectAimTarget(Me, Bull, State);
	float YawErr = 999.f, PitchErr = 999.f;
	AimAtPoint(Controller, Me, AimTarget, SafeDt, YawErr, PitchErr);

	const bool bWantAim = !bEvading && !bWantSprint && Me->Weapon == ECalyxWeapon::Bow && DistToBull < 5200.f;
	HoldKey(Controller, State, EKeys::RightMouseButton, bWantAim);

	if (bWantAim && Me->Weapon == ECalyxWeapon::Bow)
	{
		if (State.bHoldingDraw)
		{
			const float DrawElapsed = Elapsed - State.DrawStartedAt;
			const bool bDrawReady = (DrawElapsed >= 0.25f && Me->Combat && Me->Combat->Draw01() >= 0.72f)
				|| (DrawElapsed >= 0.72f);
			if (bDrawReady)
			{
				HoldKey(Controller, State, EKeys::LeftMouseButton, false);
				State.bHoldingDraw = false;
				State.LastActionAt = Elapsed;
				++State.ShotsWithoutHit;
				EmitAction(World, Me, State.Phase, TEXT("bow_shot"), State.bLandedHit ? TEXT("part_or_body") : TEXT("tag"));
			}
		}
		else
		{
			const bool bCombatReady = !Me->IsDodging()
				&& (!Me->Combat || (!Me->Combat->IsSwapping() && Me->Combat->Action() == ECalAction::None && !Me->Combat->IsDrawing()));
			const bool bAimSettled = Me->bAiming && (Elapsed - State.AimStartedAt >= 0.14f);
			const bool bAligned = YawErr < 6.5f && PitchErr < 6.5f;

			if (bCombatReady && bAimSettled && bAligned && (Elapsed - State.LastActionAt) >= 0.36f)
			{
				// Rotate real Bow skills (2=Frost Exposed, 3=Tearblast Valve, 4=Volley, 1=Fire) via 1-4 keys.
				const ECalAction PreferredSkills[4] = {
					ECalAction::Frost,
					ECalAction::Tear,
					ECalAction::Volley,
					ECalAction::Fire,
				};
				const FKey SkillKeys[4] = {
					EKeys::Two,
					EKeys::Three,
					EKeys::Four,
					EKeys::One,
				};

				// Offset starting slot by seat so the 20 players stagger Frost/Tear/Volley/Fire smoothly.
				bool bCastSkill = false;
				if (Me->Combat)
				{
					const int32 StartIdx = Seat % 4;
					for (int32 K = 0; K < 4; ++K)
					{
						const int32 Idx = (StartIdx + K) % 4;
						if (Me->Combat->CooldownLeft(PreferredSkills[Idx]) <= 0.f)
						{
							TapKey(Controller, State, SkillKeys[Idx]);
							State.LastActionAt = Elapsed;
							++State.ShotsWithoutHit;
							EmitAction(World, Me, State.Phase, TEXT("bow_skill"), CalyxWeapons::Get(PreferredSkills[Idx]).Name);
							bCastSkill = true;
							break;
						}
					}
				}

				// Otherwise draw and loose a full-draw zoomed arrow via real LMB hold -> release.
				if (!bCastSkill)
				{
					HoldKey(Controller, State, EKeys::LeftMouseButton, true);
					State.bHoldingDraw = true;
					State.DrawStartedAt = Elapsed;
				}
			}
		}
	}
	else if (State.bHoldingDraw)
	{
		HoldKey(Controller, State, EKeys::LeftMouseButton, false);
		State.bHoldingDraw = false;
	}

	HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
	SteerWithWASD(Controller, State, WishMoveDir);
}
} // namespace HuntBullPilot

#endif // WITH_EDITOR
