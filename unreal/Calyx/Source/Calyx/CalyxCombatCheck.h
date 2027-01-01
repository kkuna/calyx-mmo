#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponData.h"

#if WITH_EDITOR

class ACalyxCharacter;
class ACalyxController;
class ACalyxPlayerState;
class ACalyxTrainingDummy;
class UCalyxGuestSession;

/**
 * Compact two-client end-to-end Part 3 combat verification against the live Training Automaton.
 *
 * Hooked from UCalyxGuestSession::Init (via -CalyxCombatCheck=1|2) and stepped every 0.025s from
 * UCalyxGuestSession::UpdateConnection. Uses only real production movement, facing, chat, and
 * UCalyxCombatComponent inputs (no teleports, no authority cheats).
 *
 * Role 1 (Vanguard -> Bow): Spear 3-hit combo, Kinetic Guard block + charge gain, Empowered Arc Slam,
 *   Aegis Dome + Pulse Taunt, Spear->Bow swap, zoomed full-draw crown weakpoint shot, Frost Arrow
 *   exposure, Fire Arrow + burn DoT, Dummy KO + respawn Epoch verification.
 * Role 2 (Ally -> Bow): Dodge i-frame pulse evasion, ally protection inside Role 1's Aegis Dome,
 *   Spear->Bow swap, Tearblast Shot (initial + delayed blast + exposure), Volley Rain.
 */
struct FCalyxCombatCheck
{
	explicit FCalyxCombatCheck(int32 InRole);
	void Step(UCalyxGuestSession& Session);

private:
	enum class EStage : int32
	{
		WaitReady = 0,
		WalkToCourt = 1,
		WaitCourtSync = 2,

		// Role 1 spear + Role 2 dodge/dome cooperation
		R1_SpearCombo = 10,
		R1_GuardPulse = 11,
		R1_EmpoweredSlam = 12,
		R1_DomeAndTaunt = 13,
		R1_WaitDomePulse = 14,

		R2_MoveToRing = 20,
		R2_DodgePulse = 21,
		R2_ReturnForDome = 22,
		R2_VerifyDomeProtect = 23,

		// Shared weapon swap & bow line positioning
		SwapToBow = 30,
		WalkToBowLine = 31,

		// Role 1 bow kit + KO & respawn
		R1_BowWeakDraw = 40,
		R1_BowFrost = 41,
		R1_BowFireBurn = 42,
		R1_FinishDummyKo = 43,
		R1_WaitDummyRespawn = 44,
		R1_WaitRole2Bow = 45,
		R1_ShockLunge = 46,

		// Role 2 bow kit on fresh respawned life
		R2_WaitLife2 = 50,
		R2_BowTearblast = 51,
		R2_BowVolley = 52,

		WaitFinish = 60,
		Done = -1,
	};

	void Finish(bool bPassed, const FString& Detail);
	void EnterStage(EStage NextStage, double Now);
	bool MoveToward(ACalyxController& PC, ACalyxCharacter& Self, const FVector& Target, float ToleranceCm);
	void AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint, bool bOverShoulder) const;
	void CaptureShot(const TCHAR* Name);
	void SendChat(ACalyxPlayerState& State, const TCHAR* Token);
	bool HasChat(const ACalyxPlayerState& State, const TCHAR* Token) const;
	void DrainImpacts(const ACalyxCharacter& Self, const ACalyxTrainingDummy* Dummy);

	static FRotator SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint);
	static ACalyxTrainingDummy* FindDummy(UWorld* World);
	static ACalyxCharacter* FindPartner(UWorld* World, const ACalyxCharacter& Self);

	int32 Role = 0;
	EStage Stage = EStage::WaitReady;
	double ProcessStarted = 0.0;
	double CombatStarted = 0.0;
	double StageEntered = 0.0;
	double ActionTime = 0.0;

	bool bRenderMode = false;
	bool bPendingExit = false;
	bool bExitPassed = false;
	bool bAssetsReady = false;
	double AssetsSettledAt = 0.0;
	FString ShotDir;

	// Chat deduplication (keeps well below 5 msgs / 4s social rate limit)
	TSet<FString> SentTokens;
	TSet<FString> CapturedShots;

	// Impact receipt tracking (monotonic Serial on ACalyxCharacter::RecentImpacts)
	uint32 LastImpactSerial = 0;
	bool bSawThrust1 = false;
	bool bSawThrust2 = false;
	bool bSawThrust3 = false;
	bool bSawSlamEmpowered = false;
	bool bSawTaunt = false;
	bool bSawBowWeakArrow = false;
	bool bSawFrost = false;
	int32 FireInitialCount = 0;
	int32 FireBurnTicks = 0;
	int32 TearHits = 0;
	float FirstTearWhen = -100.f;
	bool bSawTearWeak = false;
	bool bSawTearBlast = false;
	int32 VolleyHits = 0;
	int32 LungeHits = 0;
	int32 LungeDamage = 0;

	// Per-stage verification snapshots
	int32 SubStep = 0;
	int32 SavedHp = 100;
	int32 SavedCharge = 0;
	int32 SavedDummyHp = 500;
	float SavedHitTime = -100.f;
	uint32 SavedPulseSerial = 0;
	uint32 SavedEpoch = 0;
	bool bArmed = false;
	bool bWasInsideDome = false;
	bool bPartnerSawBow = false;

	// Shock Lunge gap-close & cross-client sync snapshots
	FVector LungeStartPos = FVector::ZeroVector;
	FVector LungeAimDir = FVector::ForwardVector;
	float LungeStartDistToDummy = 0.f;
	float LungeForwardMovedCm = 0.f;
	float LungeClosedGapCm = 0.f;
	bool bPartnerLungeArmed = false;
	bool bPartnerSawSpearReturn = false;
	bool bPartnerSawLungeAction = false;
	float PartnerLungeStartDist = 0.f;
	float PartnerLungeMaxClosedGap = 0.f;
	uint32 PartnerLastDummyHitId = 0;
	int32 PartnerLungeDummyHits = 0;
	int32 PartnerLungeDamage = 0;
};

#endif // WITH_EDITOR
