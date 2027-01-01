#pragma once
#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "RoadCart.generated.h"

class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/** Where the salvage cart is at one moment. World centimetres. See design/road-cart.md. */
struct FRoadCartPose
{
	/** On the ground, midway between the axles. +X is the way it drives, and it leans with the ground under its wheels. */
	FTransform Cart;
	/** The feet of somebody walking beside it, upright, +X the way they face. Always on its right, clear of the hoist and of everything solid. */
	FTransform Escort;
	/** How much of the salvage is aboard: 0 leaving Sunreach, 1 coming back. Rises and falls in thirds while the hoist works. */
	float Cargo01 = 0;
	/** Standing at one of its two work stops. */
	bool bStopped = false;
};

/**
 * The same answer on every machine for the same time. Needs no world, actor, asset or component, so a dedicated server can ask.
 * Pass AGameStateBase::GetServerWorldTimeSeconds(), never wall time. Game thread. The first call works out the route, in a few milliseconds.
 */
FRoadCartPose SampleRoadCart(double ServerSeconds);

/** The places it works and how long it takes, for prompts and quests. Same rules as SampleRoadCart. */
namespace RoadCartRoute
{
/** Seconds for one round trip. */
double Period();
/** Ground at the middle of its yard by the forge, where the soaking tub stands. */
FVector Yard();
/** Ground at the middle of its turning circle by the ford, where the scrap mound lies. */
FVector Turnround();
/** True where the tub and the mound stand, so the meadow can leave them bare. */
bool Covers(const FVector2D& XY);
}

/**
 * Draws the cart, its hoist, the tub and the mound. Cosmetic only: nothing here collides, affects navigation or replicates.
 * Create it on ACalyxClearing where there is a view, attach it to the root, and register it. It does the rest. See design/road-cart.md.
 */
UCLASS(ClassGroup = (Calyx))
class URoadCartComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	URoadCartComponent();
	virtual void OnRegister() override;
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

	/** The moment being drawn. Follows the server's clock without jumping. Pose a visible escort from SampleRoadCart(ShownSeconds()) and it keeps step. */
	double ShownSeconds() const { return Clock; }

private:
	bool Build();
	UStaticMeshComponent* Add(UStaticMesh* Mesh, const FTransform& Where, float Cull, bool bShadow, bool bMoves);
	double ServerSeconds() const;
	void Pose();

	/** In the order of RoadCart::EPart. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	double Clock = -1;
	bool bTried = false;
};
