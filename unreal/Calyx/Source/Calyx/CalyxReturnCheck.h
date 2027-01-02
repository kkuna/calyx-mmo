#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class ACalyxCharacter;
class ACalyxController;
class ACalyxPlayerState;
class AScrapHound;
class UCalyxGuestSession;

/**
 * Two-guest progression entitlement check across a mid-fight disconnect/reconnect and Home reset.
 *
 * Hooked from UCalyxGuestSession::Init (via -CalyxReturnCheck=1|2) and stepped every 0.025s from
 * UCalyxGuestSession::UpdateConnection. Uses only normal player movement, fitting, combat, interact,
 * Home reset, chat, and OpenLevel/ClientTravel inputs.
 *
 * Role 1 ("Kestrel", party "Amber"):
 *   Swaps to Bow, walks CalyxRouteCheck waypoints to the Weaver's Loom, wears Crown + Guards
 *   (confirmed on Role 2), returns to the clearing, lands a real Bow hit on the Scrap-Hound,
 *   disconnects via OpenLevel after chat echo, reconnects to the same server port, verifies
 *   retained GuestId/name/party/seat/Bow/fitting/position/chat/active hunt, observes Role 2
 *   finish the Hound (without landing any post-reconnect hit), claims the mantle once (verifying
 *   a 2nd interact beside the corpse toggles instead of re-claiming), triggers Home reset
 *   (ServerResetTrail), and verifies fitting cleared, trailhead respawn, and mantle retained.
 *
 * Role 2 ("Rowan", party "amber"):
 *   Swaps to Bow, confirms Role 1's replicated fitting, lands a real Bow hit on the Scrap-Hound,
 *   keeps the hunt active and kites safely while Role 1 drops and rejoins, verifies Role 1 away
 *   and return status + Bow + fitting replication, finishes the Hound with Bow skills/arrows at five times the damage
 *   (a debug menu row, so the server runs with -CalyxDebug),
 *   claims its own mantle once (verifying 2nd interact toggles), and confirms Role 1's Home reset.
 */
struct FCalyxReturnCheck
{
	explicit FCalyxReturnCheck(int32 InRole);
	void Step(UCalyxGuestSession& Session);

private:
	enum class EStage : int32
	{
		WaitProfileSync = 0,

		// Role 1 loom trip & pre-drop hit
		R1_WalkToLoom = 10,
		R1_WearFitting = 11,
		R1_ReturnToClearing = 12,
		R1_PreDropHit = 13,
		R1_WaitStandaloneReconnect = 14,
		R1_WaitReconnected = 15,
		R1_WaitHoundDefeated = 16,

		// Role 2 fitting verification, pre-drop hit, kite during drop, finish hunt
		R2_WaitPartnerFitting = 20,
		R2_WaitFightStart = 21,
		R2_PreDropHit = 22,
		R2_HoldHuntDuringDrop = 23,
		R2_FinishHound = 24,

		// Shared individual once-only mantle claim & Home reset verification
		ClaimMantle = 30,
		R1_ResetTrailAndVerify = 31,
		R2_WaitPartnerReset = 32,
		WaitFinish = 40,
		Done = -1,
	};

	void Finish(bool bPassed, const FString& Detail);
	void EnterStage(EStage NextStage, double Now);
	bool MoveToward(ACalyxController& PC, ACalyxCharacter& Self, const FVector& Target, float ToleranceCm, bool bSlowApproach);
	void KiteFromHound(ACalyxController& PC, ACalyxCharacter& Self, const AScrapHound& Hound, const FVector& AvoidSpot, bool bPreferNorthEast);
	void AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint) const;
	void SendParty(ACalyxPlayerState& State, const TCHAR* Token);
	bool HasChat(const ACalyxPlayerState& State, const TCHAR* Token) const;
	void DrainHoundImpacts(const ACalyxCharacter& Self, const AScrapHound& Hound);

	static FRotator SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint);
	static FVector HoundTorsoWorld(const AScrapHound& Hound);
	static FVector TrailheadForSeat(uint8 Seat);
	static FString ResolveServerAddress(const UWorld* World);
	static AScrapHound* FindHound(UWorld* World);
	static ACalyxCharacter* FindPartner(UWorld* World, const ACalyxCharacter& Self);

	int32 Role = 0;
	EStage Stage = EStage::WaitProfileSync;
	double ProcessStarted = 0.0;
	double ActiveStarted = 0.0;
	double StageEntered = 0.0;
	double ActionTime = 0.0;
	double AimLockedAt = 0.0;
	double AwayAt = 0.0;
	double StandaloneEnteredAt = 0.0;

	bool bProfileRequested = false;
	bool bSawPartnerAway = false;
	int32 WaypointIndex = 0;
	int32 SubStep = 0;
	uint32 LastImpactSerial = 0;
	int32 HoundHitsLanded = 0;

	// Identity, reconnect, and reset snapshots
	FGuid PreDropHandle;
	FString ReconnectAddress;
	FString OriginalId;
	FString OriginalName;
	FString OriginalParty;
	FString PartnerGuestId;
	uint8 OriginalSeat = 0;
	FVector OriginalSpot = FVector::ZeroVector;
	FVector PreResetSpot = FVector::ZeroVector;

	TSet<FString> SentTokens;
};

#endif // WITH_EDITOR
