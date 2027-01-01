#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "SeekerKin.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMesh;
class USkeletalMeshComponent;

/**
 * Gives every seat its own face. Seat 0 stays the first Seeker, on her own mesh and materials. Every other seat shares one headless
 * body and wears one of five heads and five ways of dressing hair, coloured by a fixed table, so all clients see the same person.
 * Held and called by USeekerAppearanceComponent. It never ticks and never replicates. With any asset missing it changes nothing.
 */
UCLASS()
class USeekerKin : public UObject
{
	GENERATED_BODY()
public:
	USeekerKin();

	/**
	 * Makes Body, a follower already wearing the first Seeker's mesh, into the person of this seat.
	 * Safe with the value it already has and at every change of seat. Returns false if that person could not be dressed, and leaves the first Seeker.
	 */
	bool Dress(USkeletalMeshComponent* Body, uint8 Seat);

	/** Takes head and hair off and gives the body its first mesh and materials back. Safe when nothing is worn. */
	void Release();

private:
	USkeletalMeshComponent* Follow(USkeletalMesh* Mesh, const TCHAR* Name) const;

	UPROPERTY() TObjectPtr<USkeletalMesh> BodyMesh;
	UPROPERTY() TArray<TObjectPtr<USkeletalMesh>> Heads;
	UPROPERTY() TArray<TObjectPtr<USkeletalMesh>> Hairs;
	UPROPERTY(Transient) TObjectPtr<USkeletalMesh> FirstMesh;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Worn;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Head;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Hair;
	int32 DressedSeat = INDEX_NONE;
};
