#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TrainingVisualComponent.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;
class UTexture2D;
struct FAutomatonRig;

/** The terms of the browser's packages/shared/src/combat/training.ts in cm, from the actor's origin: ground level, +X forward. */
namespace TrainingAutomaton
{
	// What a blow can land on
	inline const FVector BodyCentre(0, 0, 116);   // straw boss: a disc facing +X that spans X -4 to 34
	constexpr float BodyRadius = 52.f;
	inline const FVector CrownCentre(0, 0, 193);  // weakpoint sphere, top at 217.5
	constexpr float CrownRadius = 24.5f;
	inline const FVector PadMin(-30, -38, 64);    // the body behind the boss
	inline const FVector PadMax(28, 38, 166);
	// What a walking player bumps into: an upright cylinder from the ground
	constexpr float PostRadius = 26.f;
	constexpr float PostTop = 92.f;
	// The ground strike: horizontal distance from the origin, and the largest height difference it reaches
	constexpr float TelegraphRadius = 370.f;
	constexpr float TelegraphHeight = 240.f;
	constexpr float WindupSeconds = 1.15f;
	constexpr float WakeSeconds = 1.1f;
}

/**
 * The browser's training automaton as rigid parts posed in code. Cosmetic only: no colliders, no replication, no rules.
 * Create it as a default subobject of a stationary actor that has a root component, and call Present once per client tick.
 * It builds itself on the first call, and never on a dedicated server or without a renderer. See design/training.md.
 */
UCLASS(ClassGroup = (Calyx))
class UTrainingVisualComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UTrainingVisualComponent();

	/**
	 * Charge01: 0 at rest, then 0 to 1 through the windup. The telegraph shows while it is above 0.
	 * PulseAge, HitAge: seconds since the last strike and the last hit, negative for none. Keep sending them as they grow.
	 * Down01: 1 is dead. Bring it from 1 to 0 over the last WakeSeconds before the respawn.
	 * bExposed: the crown is flung open.
	 */
	void Present(float Charge01, float PulseAge, float Down01, float HitAge, bool bExposed);

	/** Which way the next new hit travels, and whether it struck the crown. Otherwise the body is pushed straight back. */
	void AimHit(const FVector& WorldTravel, bool bCrown, float Power = 1.f);

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build();
	void Settle();
	void Apply();

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Ring;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RingLook;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Heights;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Glow;
	TSharedPtr<FAutomatonRig> Rig;
	FTransform SettledAt;
	FVector4f Shown = FVector4f(-1, -1, -1, -1);
	uint64 LastFrame = 0;
	bool bTried = false;
};
