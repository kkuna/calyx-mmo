#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CalyxWeaponData.h"
#include "CalyxBattleFx.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

/**
 * The light of the spear and bow skills, for one character. Cosmetic only: no colliders, no replication, no rules.
 * Create it as a default subobject of the character and call Present once per client tick. Everything it shows stays where
 * it was made, apart from the ward, which moves with the character. Every call returns at once on a dedicated server or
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

	/** A blow or an arrow lands. Call it once when it does. A tear's blast follows by itself. */
	void Impact(ECalAction Action, FVector At, FVector Normal, bool bWeak);

	/** An arrow leaves Start and reaches End after Flight seconds. Call it once per arrow. */
	void Arrow(ECalAction Action, FVector Start, FVector End, float Flight);

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	/** Every piece a character can have on screen at once. Each is made on first use, then reused. */
	enum EPiece : int32 { DomeEdge, Wave, Dome = Wave + 2, Ward, Streak, Burst = Streak + 5, PieceCount = Burst + 4 };
	/** What a shader is told when its effect starts. The order is SENT in scripts/battlefx_import.py. */
	struct FLook { FLinearColor Hue; float Kind = 0, Life = 1, Level = 1; FVector4 X = FVector4(0, 0, 0, 0); float Late = 0, Fade = 0; };

	bool Build();
	void Show(int32 Piece, const FTransform& Where, const FLook& Look);
	void Hide(int32 Piece);
	/** The free piece out of Count, or else the one nearest its end. */
	int32 Free(int32 First, int32 Count) const;
	void ShowStreak(const FVector& From, const FVector& To, FLook Look, float TailCm, float LeadCm);
	void ShowBurst(const FVector& At, const FVector& Normal, const FLinearColor& Hue, float Kind, float Life, float Size, bool bWeak);
	void ShowGround(int32 Piece, const FVector& At, float Yaw, float ReachCm, FLook Look);
	void Strike(ECalAction Action, float Late);
	void UpdateDome(float TimeLeft, const FVector& Center);
	void UpdateWard(float TimeLeft);
	void BlowTear();
	void Light(const FVector& From, const FVector& To, float Travel, const FLinearColor& Hue);
	void UpdateLight();
	FVector Feet() const;
	bool InSight(const FVector& At, float Reach) const;
	/** The floor under a point, and whether it is the open terrain that the shader can follow. */
	float Floor(const FVector& At, bool& bTerrain) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> Meshes;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Heights;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GroundLook;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Lamp;

	double Until[PieceCount] = {};
	double Now = 0, DomeEnd = 0, WardStart = 0, WardEnd = 0, TearDue = -10, LampStart = 0, LampEnd = 0;
	FVector DomeAt = FVector::ZeroVector, ActionFrom = FVector::ZeroVector, TearAt = FVector::ZeroVector, LampFrom = FVector::ZeroVector, LampTo = FVector::ZeroVector;
	FLinearColor LampHue = FLinearColor::White;
	float ShownQuiet = 1, LastAge = 0, LampTravel = 0;
	ECalAction LastAction = ECalAction::None;
	bool bTried = false, bReady = false, bStruck = false, bDomeUp = false, bWardUp = false, bTearHeld = false;
};
