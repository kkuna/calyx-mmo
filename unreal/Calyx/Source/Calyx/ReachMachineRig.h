#pragma once

#include "CoreMinimal.h"
#include "CalyxMachineData.h"
#include "Components/ActorComponent.h"
#include "ReachMachineRig.generated.h"

class UFanearVisualComponent;
class UShapeComponent;
class USowerVisualComponent;
struct FCollisionQueryParams;
struct FHitResult;
namespace ReachHit { struct FPoser; }

/**
 * What a Fanear or a Sower is made of, for weapons and for eyes. Everywhere it keeps a set of query-only shapes on the
 * animal's moving parts. Where something is drawn it also creates and drives the matching visual component.
 *
 * Create it with NewObject under a fixed name on an actor whose root is on the ground with +X ahead, call SetNetAddressable
 * and RegisterComponent, then call Present once per tick on the server and on every client, after the actor has moved.
 * The shapes answer ECC_Visibility and nothing else. They are found from the values given to Present alone, so a server and
 * its clients agree. No asset is loaded for them.
 */
UCLASS(ClassGroup = (Calyx))
class UReachMachineRig : public UActorComponent
{
	GENERATED_BODY()
public:
	UReachMachineRig();

	/**
	 * Speed: cm/s. Alert: 0 to 1. Turn: degrees per second, positive to the right. ServerTime: the synchronised clock.
	 * Windup01: a Fanear's focus or a Sower's pawing. Attack01: its lunge or its charge. Both 0 otherwise.
	 * Hurt01: jumps up on a blow and fades. Down01: above 0 while dead, when nothing can be hit. 0 makes it whole again.
	 * BrokenMask: bit N for part N. The first call settles which machine this is; later calls must agree.
	 */
	void Present(ECalMachine Kind, float Dt, float Speed, float Alert, float Windup01, float Attack01, float Hurt01, float Down01, uint8 BrokenMask, float Turn, float ServerTime);

	/** 0: left fan or plow. 1: right fan or fuel. 2: the Fanear's sensor. INDEX_NONE: the body, a part that is off, or something else. */
	int32 HitPart(const FHitResult& Hit) const;

	/**
	 * A fan's boxes are a little larger than its pleats. If this line or sweep struck one without touching the fan itself, adds
	 * that whole fan to what Params ignores and returns true: trace again with the same ends. False means the hit stands. Each
	 * fan is skipped at most once, so a line past one animal needs three traces at the very most.
	 * Radius: the thickness given to the shot, in cm. The default covers how far the drawn fan flutters from this one.
	 */
	bool SkipEmpty(const FHitResult& Hit, FCollisionQueryParams& Params, float Radius = 3.f) const;

	/** A point inside the body, in the world. A visibility trace that ends here meets the animal if nothing is in the way. */
	FVector TargetCenter() const;

	/**
	 * A point inside a part, in the world. It is where the part belongs even while that is broken, covered or dead, so it also
	 * suits effects. Ask CalyxMachines::IsPartExposed before aiming at it. TargetCenter for an index the machine has not got.
	 */
	FVector PartCenter(int32 PartIndex) const;

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build(ECalMachine Kind);
	bool IsSolid(int32 Part) const;
	FVector ToWorld(const FVector& Local) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UShapeComponent>> Shapes;
	UPROPERTY(Transient) TObjectPtr<UFanearVisualComponent> FanearVisual;
	UPROPERTY(Transient) TObjectPtr<USowerVisualComponent> SowerVisual;
	TSharedPtr<ReachHit::FPoser> Poser;
	ECalMachine Machine = ECalMachine::Hound; // until the first Present
	uint8 Broken = 0;
	bool bAlive = false;
	bool bWarned = false;
};
