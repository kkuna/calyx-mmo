#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FanearMotion.h"
#include "FanearVisualComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UPoseableMeshComponent;

/**
 * The Fanear's body. Cosmetic only: no collision, no replication, no decisions.
 * Make it a default subobject of an actor whose pivot is on the ground with +X forward, and call Present once per rendered
 * frame. It builds itself on the first call, and never on a dedicated server. Where its solid parts are comes from
 * Fanear::Volumes in FanearMotion.h, which needs no component. See design/fanear.md.
 */
UCLASS(ClassGroup = (Calyx), meta = (BlueprintSpawnableComponent))
class UFanearVisualComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UFanearVisualComponent();

	/**
	 * Speed in cm/s. Alert 0 to 1. Focus01 climbs to 1 through the windup and drops to 0 in one step when the pulse leaves.
	 * Lunge01 runs 0 to 1 through the lunge. Hurt01 jumps to 1 on a stagger and runs down. Down01 climbs to 1 and stays.
	 * BrokenMask: 1 left fan, 2 right fan. Turn in degrees a second, positive to the right. ServerTime is the synchronised clock.
	 */
	void Present(float Dt, float Speed, float Alert, float Focus01, float Lunge01, float Hurt01, float Down01, uint8 BrokenMask, float Turn, float ServerTime);

	/** Where the actor's own pivot is above the ground, if it is not on it. */
	UPROPERTY(EditAnywhere, Category = "Fanear") float PivotHeight = 0;

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build();
	void DrawBody();
	void DrawEffects(const FTransform& Where, float Dt);
	static double GroundUnder(void* Self, double X, double Y, double Z);

	UPROPERTY(Transient) TObjectPtr<UPoseableMeshComponent> Animal;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Paint;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Sparks;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Waves;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Glow;

	Fanear::FMotion Motion;
	Fanear::Frame Undo[Fanear::NumBones];
	FTransform RestOf[Fanear::NumBones];
	FTransform RootRest;
	int32 BoneOf[Fanear::NumBones];
	TArray<FTransform> SparkAt, WaveAt;
	FTransform PulseFrom;
	double Clock = -1;
	bool bTried = false, bSparksShown = false, bWavesShown = false;
};
