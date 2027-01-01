#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CalyxWeaponData.h"
#include "CalyxBattleFx.generated.h"

class ACalyxCharacter;
class UCalyxCombatComponent;
class UCalyxSupportComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

/**
 * The light of all five weapons' skills, for one character. Cosmetic only: no colliders, no replication, no rules.
 * Create it as a default subobject of the character and call Present, then PresentKits, once per client tick. Everything it
 * shows stays where it was made, apart from wards, held beams and markers, which follow whoever they belong to. Every call returns at once on a dedicated server or
 * without a renderer. See design/battlefx.md.
 */
UCLASS(ClassGroup = (Calyx))
class UCalyxBattleFx : public UActorComponent
{
	GENERATED_BODY()
public:
	UCalyxBattleFx();

	/**
	 * Action, ActionAge: what the character is doing and for how long. The lunge, taunt and slam show as their windup ends.
	 * DomeTimeLeft, DomeCenter: seconds left of this character's own Aegis Dome, 0 for none, and the point it was cast from.
	 * ShieldTimeLeft: seconds left of the character's own shield, 0 for none.
	 */
	void Present(float Dt, ECalAction Action, float ActionAge, float DomeTimeLeft, FVector DomeCenter, float ShieldTimeLeft);

	/**
	 * The maul, the pulse staff and the Mender's Staff. Call it right after Present. It reads Who's Combat, Support and FireField, and changes nothing.
	 * Tip: the light on the weapon in hand, in the world. Null while there is none, and the chest stands in for it.
	 */
	void PresentKits(float Dt, const ACalyxCharacter& Who, const FVector* Tip);

	/** A blow or an arrow lands. Call it once when it does. A tear's blast follows by itself. */
	void Impact(ECalAction Action, FVector At, FVector Normal, bool bWeak);

	/** An arrow, a bolt or a cast leaves Start and reaches End after Flight seconds. Call it once for each. What bursts at the far end follows by itself. */
	void Arrow(ECalAction Action, FVector Start, FVector End, float Flight);

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	/**
	 * Every piece a character can have on screen at once. Each is made on first use, then reused.
	 * In the order of their meshes: what lies on the ground, domes and wards, tapes, bursts.
	 */
	enum EPiece : int32
	{
		DomeEdge, CircleEdge, CirclePulse, FireEdge, FireBed, Wave,
		Dome = Wave + 3, Ward, Bark,
		Streak, Ray = Streak + 8, Gather, Pillar, MarkTape,
		Rope = MarkTape + 3, Burst = Rope + 18, PieceCount = Burst + 6 // three ropes to each of six machines
	};
	/** What a shader is told when its effect starts. The order is SENT in scripts/battlefx_import.py. */
	struct FLook { FLinearColor Hue; float Kind = 0, Life = 1, Level = 1; FVector4 X = FVector4(0, 0, 0, 0); float Late = 0, Fade = 0; };
	struct FShell { double Start = 0, End = 0; bool bUp = false; };
	/** A standing ring that beats: a healing circle or a burning field. */
	struct FZone { double End = 0; int32 Beat = INDEX_NONE; uint8 Serial = 0; bool bUp = false; };
	/** Something in flight, and what it does when it gets there. */
	struct FLanding { FVector At = FVector::ZeroVector, From = FVector::ZeroVector; double Due = 0; float Radius = 0, Level = 0; ECalAction Action = ECalAction::None; };

	bool Build();
	void Show(int32 Piece, const FTransform& Where, const FLook& Look);
	void Hide(int32 Piece);
	/** The free piece out of Count, or else the one nearest its end. */
	int32 Free(int32 First, int32 Count) const;
	void ShowStreak(const FVector& From, const FVector& To, FLook Look, float TailCm, float LeadCm);
	void ShowBurst(const FVector& At, const FVector& Normal, const FLinearColor& Hue, float Kind, float Life, float Size, bool bWeak, float Level = -1);
	void ShowGround(int32 Piece, const FVector& At, float Yaw, float ReachCm, FLook Look);
	void Strike(ECalAction Action, float Late);
	void UpdateDome(float TimeLeft, const FVector& Center);
	void UpdateShell(int32 Piece, FShell& Shell, float TimeLeft, const FLinearColor& Hue, const FVector& Size);
	void BlowTear();
	void Light(const FVector& From, const FVector& To, float Travel, const FLinearColor& Hue);
	void UpdateLight();
	FVector Feet() const;
	bool InSight(const FVector& At, float Reach) const;
	/** The floor under a point, and whether it is the open terrain that the shader can follow. */
	float Floor(const FVector& At, bool& bTerrain) const;

	// CalyxRoleFx.inl
	bool IsMine() const;
	float Allow(const FVector& At, bool bBasic);
	float Shared(int32 Piece) const;
	bool IsHeld(int32 Piece) const;
	void Hold(int32 Piece, const FVector& From, const FVector& To, FLook Look);
	void Release(int32 Piece);
	void Close(int32 Piece);
	void Sweep(const FVector& Mid, float FromYaw, float ToYaw, float Radius, float Height, int32 Parts, float Sec, FLook Look);
	void Blast(const FVector& At, float Kind, float Radius, float Life, const FLinearColor& Hue, float Level);
	FVector Ground(const FVector& At) const;
	void KitShot(ECalAction Action, const FVector& Start, const FVector& End, float Flight);
	void KitHit(ECalAction Action, const FVector& At, const FVector& Normal, bool bWeak);
	void Arrive(const FLanding& Landing);
	void KitBlows(const ACalyxCharacter& Who, const UCalyxCombatComponent& Combat);
	void Blow(const FCalMove& Move, float Late, float Yaw, bool bSurge);
	void KitGather(const ACalyxCharacter& Who, const UCalyxCombatComponent& Combat);
	void KitRay(float Dt, const ACalyxCharacter& Who, const UCalyxSupportComponent& Support);
	int32 StepZone(int32 Edge, FZone& Zone, bool bOn, uint8 Serial, const FVector& At, float Radius, float Span, float Left, float BeatSec, const FLinearColor& Hue);
	void KitZones(const ACalyxCharacter& Who, const UCalyxCombatComponent& Combat, const UCalyxSupportComponent& Support);
	void KitAid(const ACalyxCharacter& Who, const UCalyxSupportComponent& Support);
	void KitMachines(const ACalyxCharacter& Who);

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> Meshes;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Heights;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GroundLook;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Lamp;

	double Until[PieceCount] = {}, Born[PieceCount] = {};
	FLook Sent[PieceCount];
	double Now = 0, DomeEnd = 0, TearDue = -10, LampStart = 0, LampEnd = 0;
	FVector DomeAt = FVector::ZeroVector, ActionFrom = FVector::ZeroVector, TearAt = FVector::ZeroVector, LampFrom = FVector::ZeroVector, LampTo = FVector::ZeroVector;
	FLinearColor LampHue = FLinearColor::White;
	float ShownQuiet = 1, LastAge = 0, LampTravel = 0;
	ECalAction LastAction = ECalAction::None;
	bool bTried = false, bReady = false, bStruck = false, bDomeUp = false, bTearHeld = false;
	FShell WardShell, BarkShell;

	// The three kits of Part 8
	FLanding Landings[6];
	FZone CircleZone, FlameZone;
	TWeakObjectPtr<const ACalyxCharacter> Patient;
	TWeakObjectPtr<const AActor> Marked[3], Tied[6]; // only the local player's own component fills these
	FVector TiedAt[6], Pegs[6][3];                   // where a tied machine stood when its ropes were pegged, and the pegs
	FVector TipAt = FVector::ZeroVector, RayEnd = FVector::ZeroVector, RayAt = FVector::ZeroVector;
	double Busy = 0, RayUntil = 0, LastBlowAt = -10, FlashEnd = 0, ScanDue = 0;
	float Load = 0;
	int32 Cuts = 0;
	ECalAction LastBlow = ECalAction::None;
	uint8 BeamSeen = 0, PurgeSeen = 0, BeaconSeen = 0, CleanseSeen = 0, AbsorbSeen = 0;
	bool bFresh = false, bBack = false, bTip = false;
};
