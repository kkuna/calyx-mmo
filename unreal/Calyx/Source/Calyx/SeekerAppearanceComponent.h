#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SeekerAppearanceComponent.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMesh;
class USkeletalMeshComponent;

/**
 * Dresses a mannequin-driven character as the Seeker. The character's own mesh keeps its animation instance, weapons and sockets
 * and turns invisible. The Seeker, her woven drape and the salvaged shoulder mantle copy its bones every frame.
 * The drape's dye and weave follow the character's replicated seat, so every friend in a session reads differently.
 */
UCLASS()
class USeekerAppearanceComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	USeekerAppearanceComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function) override;

	/** Cosmetic only. Safe before BeginPlay, on any net role and with the value it already has. */
	void SetMantleEquipped(bool bEquipped);
	bool IsMantleEquipped() const { return bMantleEquipped; }

private:
	USkeletalMeshComponent* Wear(USkeletalMesh* Asset, FName Name);
	void ShowMantle();
	void HidePlaceholderArmour();
	void WearDrape();
	void Dye(uint8 Seat);

	UPROPERTY() TObjectPtr<USkeletalMesh> SeekerMesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> MantleMesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> DrapeMesh;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Driver;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY(Transient) TObjectPtr<class USeekerKin> Kin;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Mantle;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Drape;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Cloth;
	FVector Swing = FVector::ZeroVector, SwingSpeed = FVector::ZeroVector; // how far loose hems trail, in world centimetres
	int32 DyedSeat = INDEX_NONE;
	bool bMantleEquipped = false;
};
