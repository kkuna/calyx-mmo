#pragma once
#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "SignalPost.generated.h"

class ACalyxClearing;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * The Reach's tuning station: a small copy of the broken ring, standing in the shallows beside the ford. See signal.md.
 * It knows nothing about players, saves, jobs or the network. Whoever does tells it whether it has been restored.
 */

/** Where a Seeker's feet go to work it. Add the capsule's half height for an actor location. The same on every machine, needs no world. */
FVector ReachSignalStand();

/** Just above it: the place for a floating marker. */
FVector ReachSignalMarker();

/**
 * Call once from ACalyxClearing::BeginPlay on every machine, BEFORE ReachNavigation::NotifyLateSolidsAndBuild. The landing and the
 * solid parts are built everywhere under the same names. What is drawn is only built where there is a view. Starts broken.
 */
void BuildReachSignal(ACalyxClearing* Clearing);

/**
 * Call after BuildReachSignal, whenever the shared state is known or changes. Does nothing on a machine that does not draw.
 * bPlayFirstRepair shows it coming to life, for people who were here when it happened. Everyone else gets the finished look at once.
 * Repeating a call is harmless: it never starts the repair again and never cuts one short.
 */
void SetReachSignalRestored(ACalyxClearing* Clearing, bool bRestored, bool bPlayFirstRepair);

/** What is drawn of it. Ticks only during the few seconds of a repair somebody is looking at. Made by BuildReachSignal. */
UCLASS()
class UReachSignalComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	UReachSignalComponent();
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void Build();
	void SetRestored(bool bRestored, bool bPlay);

private:
	UStaticMeshComponent* Add(UStaticMesh* Mesh, bool bMoves, bool bShadow, float Cull);
	bool IsWatched() const;
	void Finish();
	void Pose(double Seconds);

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Body;
	/** In the order of ReachSignal::EMover. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Movers;
	/** In the order of ReachSignal::ELight. */
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Lights;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Lamp;
	double Clock = 0;
	bool bWhole = false;
};
