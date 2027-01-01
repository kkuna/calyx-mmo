#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "CalyxProfileTypes.h"
#include "SeekerKin.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMesh;
class USkeletalMeshComponent;
namespace SeekerKinTable { struct FPerson; }

/**
 * Gives every seat its own face. Seat 0 stays the first Seeker, on her own mesh and materials. Every other seat shares one headless
 * body and wears one of five heads and five ways of dressing hair, coloured by a fixed table, so all clients see the same person.
 * A saved profile brings its own person instead, made from the same heads, hair and colours.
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

	/** The same for somebody who chose their own look. Repeated calls keep the meshes and only change what differs, so a preview can call this at every key press. */
	bool Dress(USkeletalMeshComponent* Body, const FCalLook& Look);

	/** Takes head and hair off and gives the body its first mesh and materials back. Safe when nothing is worn. */
	void Release();

private:
	bool Become(USkeletalMeshComponent* Body, const SeekerKinTable::FPerson& Person);
	USkeletalMeshComponent* Follow(USkeletalMesh* Mesh, const TCHAR* Name) const;

	UPROPERTY() TObjectPtr<USkeletalMesh> BodyMesh;
	UPROPERTY() TArray<TObjectPtr<USkeletalMesh>> Heads;
	UPROPERTY() TArray<TObjectPtr<USkeletalMesh>> Hairs;
	UPROPERTY(Transient) TObjectPtr<USkeletalMesh> FirstMesh;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Worn;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Head;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Hair;
	int32 DressedSeat = INDEX_NONE; // INDEX_NONE as well while somebody wears their own look
};
