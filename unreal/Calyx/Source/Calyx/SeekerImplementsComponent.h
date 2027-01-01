#pragma once
#include "CoreMinimal.h"
#include "CalyxProfileTypes.h"
#include "CalyxWeaponKind.h"
#include "Components/ActorComponent.h"
#include "UObject/SoftObjectPath.h"
#include "SeekerImplementsComponent.generated.h"

class USeekerAppearanceComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
struct FStreamableHandle;

/**
 * Draws the Shock-Maul, the pulse staff (the Elemental Sling, whose assets keep that name) and the Mender's Staff on clients, in her hand and on her back. The spear and the bow stay with the character.
 * Only carried weapons are loaded, in the background, and a dedicated server loads none. Cosmetic: no collision, no replication, no tick of its own.
 */
UCLASS()
class USeekerImplementsComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	/** What a pose or an effect needs to know. Centimetres in the weapon's own space: the right fist at the origin, +X up the shaft, -Z the way a blow lands. */
	struct FFacts
	{
		const TCHAR* Name;
		FVector BackAt, BackX, BackZ;       // on her back, in the bind pose's mesh space
		FVector QuiverAt, QuiverX, QuiverZ; // the same with the quiver there
		float Butt;                         // the foot of the shaft
		float LeftLeast, LeftUsual, LeftMost; // where the left fist can close
		FVector Strike, Glow;               // the middle of the striking face, and of the light
	};
	/** Null for the spear and the bow. */
	static const FFacts* Facts(ECalyxWeapon Weapon);
	static bool Draws(ECalyxWeapon Weapon) { return Facts(Weapon) != nullptr; }

	USeekerImplementsComponent();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/**
	 * Call once a frame on every client that draws the character, after her pose input is up to date.
	 * InHand is the weapon in her hand at this moment, not the one wanted: it changes as the reaching hand passes the shoulder. OnBack is the other one she carries.
	 * Charge01 fills the lights. Work01 is how hard the weapon is working: it winds the sling's cage up.
	 */
	void Present(float DeltaSeconds, ECalyxWeapon InHand, ECalyxWeapon OnBack, bool bQuiver, float Charge01, float Work01);

	/** A blow, a cast or a mend lands now: light runs out through the weapon in hand, and the maul's block is driven in. */
	void Strike(float Strength01 = 1);

	/** Where the light is, in the world. False while nothing of ours is in hand. */
	bool GlowPoint(FVector& Out) const;

private:
	enum ESlot : int32 { SlotCharge, SlotPulse, SlotLive, SlotMove, SlotMovePrev, NumSlots }; // as in scripts/implements_shader.py
	struct FPart
	{
		TSharedPtr<FStreamableHandle> Load;
		FSoftObjectPath Mesh, Material; // the look for Quality, from CalyxGearLooks
		ECalRarity Quality = ECalRarity::Count; // none asked for yet
		float Move = 0, Speed = 0; // the joint, and how fast it moves or turns
		float Sent[NumSlots] = {};
		uint8 Place = 0;           // 0 nowhere yet, 1 in hand, 2 on her back, 3 on her back beside the quiver
		bool bMissing = false;
	};
	static constexpr int32 First = int32(ECalyxWeapon::Maul), Num = 3;

	bool Ready();
	bool Carry(int32 Index, uint8 Place);
	void Drop(int32 Index);
	void Turn(int32 Index, float Dt, bool bHeld, bool bSnap);
	void Send(int32 Index, ESlot Slot, float Value);

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Driver;
	UPROPERTY(Transient) TObjectPtr<USeekerAppearanceComponent> Outfit;
	FPart Parts[Num];
	float Charge = 0, Work = 0, Pulse = 0;
	int32 Held = INDEX_NONE;
	bool bTried = false;
};
