#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BullPose.h"
#include "BullVisualComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UPoseableMeshComponent;

/**
 * The Alpha Bellow-Bull's body. Cosmetic only: no collision, no replication, no decisions.
 * Make it a default subobject of an actor whose pivot is on the ground with +X forward, and call Present once per rendered
 * frame. It builds itself on the first call, and never on a dedicated server. Where its solid parts are comes from
 * Bull::FPoser in BullPose.h, which needs no component. See design/bull.md.
 */
UCLASS(ClassGroup = (Calyx), meta = (BlueprintSpawnableComponent))
class UBullVisualComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UBullVisualComponent();

	/** In.Time is the synchronised clock. Everything else is described on Bull::FInput. */
	void Present(float Dt, const Bull::FInput& In);

	/**
	 * Height of the ground above the pivot, at a point in the owner's space. Hand this and the component to Bull::FPoser::Update
	 * on the server, so that it settles onto the same slope as the animal on screen. Works where nothing has been built.
	 */
	static double Ground(void* Component, double X, double Y);

	/**
	 * Forgets everything about the last life: springs, hooves, heat, loose valves and everything in the air. The next Present
	 * starts from its input without making an event of it. For a respawn or a teleport. Safe before anything is built.
	 */
	void ResetPose();

	/** How many smashes have hit the ground on this screen. A change is the moment for shake and sound. */
	int32 GetLandings() const { return Motion.Landings; }

	/** Where the actor's own pivot is above the ground, if it is not on it. */
	UPROPERTY(EditAnywhere, Category = "Bull") float PivotHeight = 0;

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build();
	void DrawBody();
	void DrawSparks();
	void DrawPuffs();
	void DrawGlow();

	UPROPERTY(Transient) TObjectPtr<UPoseableMeshComponent> Animal;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Paint;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Sparks;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Glow;

	Bull::FMotion Motion;
	Bull::Frame Undo[Bull::NumBones];
	FTransform RestOf[Bull::NumBones];
	FTransform RootRest;
	int32 BoneOf[Bull::NumBones];
	TArray<FTransform> SparkAt, PuffAt;
	double Clock = -1;
	bool bTried = false, bSparksShown = false, bPuffsShown = false;
};
