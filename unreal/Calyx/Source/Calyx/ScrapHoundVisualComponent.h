#pragma once
#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "ScrapHoundVisualComponent.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UStaticMeshComponent;
struct FHoundRig;

/**
 * The Scrap-Hound's body: rigid parts on real bearings, posed in code. Cosmetic only, no collision and no replication.
 * Attach it to the hound at floor level (+X nose, +Z up) and call UpdatePose once per frame on every machine.
 * Parts are created on first use and never on a dedicated server. See design/hound.md.
 */
UCLASS(ClassGroup = (Calyx), meta = (BlueprintSpawnableComponent))
class UScrapHoundVisualComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	UScrapHoundVisualComponent();

	/**
	 * Windup01: 0 to 1 through the telegraph. The jaws ratchet at 0.18 and 0.46.
	 * Swipe01: 0 to 1 through the whole attack. Snaps land at 0.24 and 0.72, or once at 0.45 when broken. 0 means not swiping.
	 * Stun01, Death01: 0 to 1, held at 1 for as long as the state lasts.
	 */
	void UpdatePose(float Dt, float SpeedCmPerSec, float Windup01, float Swipe01, float Stun01, float Death01, bool bBroken);
	/** Recoil and sparks. Call on each machine that sees the hit. */
	void PlayHit(bool bWeakSpot);

	/** Where the jaw spring is right now, in world space. The rest position when nothing has been posed, as on a server. */
	FVector GetJawSpringLocation() const;
	/** The same for the centre of the shock cell below the tail. */
	FVector GetShockCellLocation() const;

protected:
	virtual void BeginPlay() override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build();
	void Apply();
	void DrawSparks();

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Cell;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Sparks;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Glow;
	TSharedPtr<FHoundRig> Rig;
	TArray<FTransform> SparkPose;
	bool bTried = false;
	bool bSparksShown = false;
};
