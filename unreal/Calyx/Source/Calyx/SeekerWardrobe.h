#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "CalyxGearLooks.h"
#include "CalyxProfileTypes.h"
#include "SeekerWardrobe.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMesh;
class USkeletalMeshComponent;

/**
 * The armour a Seeker wears in five slots, two designs to each, mixed freely. CalyxGearLooks swaps in hard armour for the better pieces. Pieces copy the bones of the mesh the body follows, so
 * poses and builds carry over. Only what changed is taken off or put on, and a dye reaches only the woven parts.
 * The hound mantle (Back 2) belongs to USeekerAppearanceComponent. Here it only takes the place of the shoulder pieces.
 * Held and called by that component. Never ticks and never replicates. A missing mesh leaves its slot bare.
 */
UCLASS()
class USeekerWardrobe : public UObject
{
	GENERATED_BODY()
public:
	USeekerWardrobe();

	/** Shows this outfit on a follower that is already dressed as the person. Safe to repeat with any value. An inactive outfit takes everything off. */
	void Dress(USkeletalMeshComponent* Body, const FCalOutfit& Outfit);

	/** Loose hems, cords and streamers trail by this much, in world centimetres: the same value the drape's cloth gets. */
	void Sway(const FVector& Swing);

	/** Takes every piece off. Safe when nothing is worn. */
	void Release();

private:
	void Fit(int32 Place, const CalyxGearLooks::FLook& Look, uint8 Dye);

	UPROPERTY() TArray<TObjectPtr<UObject>> Kept; // every mesh and finish a Seeker can wear
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Leader;
	UPROPERTY(Transient) TArray<TObjectPtr<USkeletalMeshComponent>> Worn; // one to a place, null where bare
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Cloth; // dyed and trailing, one to a place
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Loose; // reeds and cords, trailing only
	TArray<CalyxGearLooks::FLook> Shown; // what each place asked for
	FVector Trail = FVector::ZeroVector;
	uint8 Dyed = 0;
};
