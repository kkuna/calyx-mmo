#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SeekerArmoryComponent.generated.h"

class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UWeaverKitComponent;

/**
 * The Seeker's kinetic shield and quiver, drawn on clients only. With the spear in hand the shield rides folded along her left forearm,
 * and unfolds upright behind her fist while she guards. With the bow it hangs folded on her back, beside the quiver.
 * Conduits in its plates fill with charge, so a friend can read it from either side. Cosmetic: no collision, no replication, no tick of its own.
 */
UCLASS()
class USeekerArmoryComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	USeekerArmoryComponent();
	void SetCarried(bool bSpear, bool bBow);
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/**
	 * Call once a frame on every client that draws the character, after its pose input and gear are up to date.
	 * bBow is the weapon wanted, from the moment of the swap. Charge01 is the kinetic charge, Shield01 what is left of a Pulse Taunt's shield.
	 * SwapTime counts seconds since the swap began and is negative at any other time.
	 */
	void Present(float DeltaSeconds, bool bBow, bool bGuarding, float Charge01, float Shield01, float SwapTime);

private:
	bool bShieldCarried = true, bQuiverCarried = true;
	/** A value on a damped spring that stays stable through long frames. */
	struct FSway
	{
		float X = 0, V = 0;
		void Step(float Goal, float Speed, float Damping, float Dt);
		void Snap(float Goal) { X = Goal; V = 0; }
	};
	bool Dress();
	UStaticMeshComponent* Hang(int32 Piece, USceneComponent* Parent, FName Bone = NAME_None);
	void PlaceShield(float Clearance);
	void TurnLeaves();
	void Light(int32 Slot, float Value);
	FTransform Bind(FName Bone) const;

	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Meshes;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Driver;
	UPROPERTY(Transient) TObjectPtr<UWeaverKitComponent> Kit;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> OldQuiver;
	FTransform MountOnArm, StowOnBack; // the bracket against its bone, and the slung shield against the spine
	FSway Raise, Open;                 // 0 along the forearm, 1 upright behind the fist. 0 folded, 1 open
	float Stow = 0;                    // 0 on the arm, 1 on the back
	float LeavesAt = -1, Charge = 0, Pulse = 0;
	float Lit[4] = { -1, -1, -1, -1 };
	uint8 Settled = 0xFF;              // what was asked when everything last came to rest
	bool bTried = false, bPlaced = false;
};
