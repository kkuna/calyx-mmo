#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CalyxProfileTypes.h"
#include "SeekerAppearanceComponent.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMesh;
class USkeletalMeshComponent;
struct FStreamableHandle;

/**
 * Dresses a mannequin-driven character as the Seeker. The character's own mesh keeps its animation instance, weapons and sockets
 * and turns invisible. The Seeker, her woven drape and the salvaged shoulder mantle copy its bones every frame.
 * The drape's dye and weave follow the character's replicated seat, so every friend in a session reads differently.
 * An active profile replaces all of that with its own person, build, dye and armour. When it ends the seat's guest returns as it was.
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

	/** The guest's mantle. Cosmetic only. Safe before BeginPlay, on any net role and with the value it already has. An active profile shows its own Back piece and only remembers this. */
	void SetMantleEquipped(bool bEquipped);
	bool IsMantleEquipped() const { return Profile.bActive ? Profile.Back == 2 : bMantleEquipped; }

	/** Shows a confirmed outfit or a preview, or the seat's guest again when bActive is false. Cosmetic only, never replicates. Safe before BeginPlay and with the value it already has. */
	void ApplyProfile(const FCalOutfit& Outfit);
	bool ShowsProfile() const { return Profile.bActive; }
	/** Effective headgear design currently applied to this outfit (0 when bare or hidden). */
	uint8 ShownHead() const { return (Profile.bActive && !Profile.Look.bHideHelmet) ? Profile.Head : 0; }
	/** Last applied profile outfit state (cosmetic mirror; active iff ShowsProfile()). */
	const FCalOutfit& AppliedProfile() const { return Profile; }
	/** 0 slight, 1 as sculpted, 2 broad. Read by the pose. */
	uint8 Build() const { return Profile.bActive ? FMath::Min<uint8>(Profile.Look.Build, 2) : 1; }
	/** True with armour on the forearms, which the folded shield has to clear. */
	bool WearsGuards() const { return Profile.bActive && Profile.Gloves != 0; }
	/** Gives any cloth material with the drape's parameters one of the eight dyes. */
	static void Tint(UMaterialInstanceDynamic* Fabric, int32 Dye);

private:
	USkeletalMeshComponent* Wear(USkeletalMesh* Asset, FName Name);
	void ShowMantle();
	void HidePlaceholderArmour();
	void SizeGear();
	void WearDrape();
	void Dye(uint8 Seat);
	void WearProfile();
	void WearWeapons();
	void FitGuestKit() const;

	UPROPERTY() TObjectPtr<USkeletalMesh> SeekerMesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> MantleMesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> DrapeMesh;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Driver;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY(Transient) TObjectPtr<class USeekerKin> Kin;
	UPROPERTY(Transient) TObjectPtr<class USeekerWardrobe> Wardrobe;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Mantle;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Drape;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Cloth;
	FVector Swing = FVector::ZeroVector, SwingSpeed = FVector::ZeroVector; // how far loose hems trail, in world centimetres
	FVector CapeAt = FVector::ZeroVector, CapeSpeed = FVector::ZeroVector; // a point on the left upper arm, seen from the Seeker, as the cape's hem follows it
	TSharedPtr<FStreamableHandle> WeaponLoad; // the spear's and the bow's looks, held while she carries them
	FCalOutfit Profile;
	int32 DyedSeat = INDEX_NONE;
	uint8 SizedBuild = 1; // the build the slung gear was last adjusted for
	bool bMantleEquipped = false;
};
