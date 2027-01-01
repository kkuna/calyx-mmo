#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SowerVisualComponent.generated.h"

class UStaticMeshComponent;
struct FSowerRig;

/** Bits of BrokenMask in USowerVisualComponent::Present. */
namespace SowerBroken
{
	constexpr uint8 Plow = 1; // torn off: no more charges, and the guard falls open over the fuel cartridge
	constexpr uint8 Fuel = 2; // burned out
}

/**
 * The Sower's body: rigid parts posed in code. Cosmetic only, with no colliders, replication or rules.
 * Create it as a default subobject of an actor whose origin is on the ground with +X ahead, and call Present once per
 * client tick, after the actor has moved. It builds itself on the first call, and never on a dedicated server or without
 * a renderer. Feet are planted in the world, so the actor must really travel at Speed. See design/sower.md.
 */
UCLASS(ClassGroup = (Calyx))
class USowerVisualComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	USowerVisualComponent();

	/**
	 * Speed: cm/s. Alert: 0 calm and tending, 1 wary. Turn: degrees per second, positive to the right.
	 * Paw01: 0 to 1 through the warning. Charge01: above 0 through the charge. Both 0 otherwise.
	 * Hurt01: jumps up when a blow lands and fades. Down01: 1 once dead, as a step or a ramp. Back to 0 stands it up.
	 * BrokenMask: SowerBroken bits. A break plays only if an earlier call was without it, so late visitors see none.
	 */
	void Present(float Dt, float Speed, float Alert, float Paw01, float Charge01, float Hurt01, float Down01, uint8 BrokenMask, float Turn, float ServerTime);

	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build();
	void Apply();

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Seeds;
	TSharedPtr<FSowerRig> Rig;
	TArray<FVector4f> Shown;       // the look last sent for each part
	FVector3f ShownSeed = FVector3f(-1.f);
	uint64 LastFrame = 0;
	float Waiting = 0.f;           // time saved up while far away or out of sight
	bool bTried = false;
};
