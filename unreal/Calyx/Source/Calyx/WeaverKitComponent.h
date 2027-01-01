#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WeaverKitComponent.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMesh;
class USkeletalMeshComponent;

/**
 * The weavers' two cosmetic pieces for the Seeker: the woven reed crown and the pair of copper spool guards.
 * Each piece copies the bones of the character's own mesh, over the drape and with or without the mantle.
 * A piece exists only while it is worn, so a character without them draws, ticks and looks exactly as before.
 * Nothing here replicates. Dedicated servers and runs without rendering keep the choice and create nothing.
 */
UCLASS()
class UWeaverKitComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UWeaverKitComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function) override;

	/** Puts each piece on or takes it off. Cosmetic only. Safe before BeginPlay, on any net role and with the values it already has. */
	void SetFitting(bool bCrown, bool bGuards);
	bool IsCrownWorn() const { return bCrownWorn; }
	bool AreGuardsWorn() const { return bGuardsWorn; }

private:
	void Refresh();
	void Fit(TObjectPtr<USkeletalMeshComponent>& Piece, TObjectPtr<USkeletalMesh>& Mesh, const TCHAR* Path, const TCHAR* Name, bool bWorn);

	UPROPERTY() TObjectPtr<USkeletalMesh> CrownMesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> GuardsMesh;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Driver;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Crown;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Guards;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Reeds;
	FVector Swing = FVector::ZeroVector, SwingSpeed = FVector::ZeroVector; // how far the streamers trail, in world centimetres
	bool bCrownWorn = false;
	bool bGuardsWorn = false;
};
