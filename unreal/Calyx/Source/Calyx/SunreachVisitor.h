#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SunreachPose.h"
#include "SunreachVisitor.generated.h"

class URoadCartComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Somebody to look at. An ACharacter only because USeekerAppearanceComponent dresses one. It is made by a rendering client for itself:
 * it has no controller, never replicates, collides with nothing, cannot be hurt and its movement component never runs.
 * Code that looks for players looks for ACalyxCharacter and does not find it. Made by BuildSunreachPeople.
 */
UCLASS(Transient, NotBlueprintable, NotPlaceable)
class ASunreachVisitor : public ACharacter
{
	GENERATED_BODY()
public:
	ASunreachVisitor(const FObjectInitializer& Init);
	/** Before FinishSpawning: the mechanic, or the guard. */
	void Become(bool bInSmith, URoadCartComponent* InCart);
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

	/** For the pose. Written in Tick, which always runs before the mesh is posed. */
	const FSunreachAsk& Ask() const { return Told; }

private:
	void Dress();
	void Colour();
	FTransform Into(FName Bone) const;
	UStaticMeshComponent* Hang(UStaticMesh* Shape, FName Bone, bool bInHand);
	void KeepTime(float Dt);
	bool InRange();
	void Work();
	void Patrol();
	/** Where the local player stands, when that is near enough and not behind. Degrees from straight ahead. */
	bool Notice(double Range, double Widest, float& OutYaw) const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<class USeekerAppearanceComponent> Outfit;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Collar; // stays on the horn, wherever the mechanic looks
	TWeakObjectPtr<URoadCartComponent> EscortCart;
	FSunreachAsk Told;
	FVector Feet = FVector::ZeroVector;
	FVector CollarAt = FVector::ZeroVector;
	FQuat CollarAxis = FQuat::Identity;
	float Regard = 0;   // eased, how much of the guard's look belongs to a player
	float RegardYaw = 0;
	float Step = 0;
	bool bShown = true;
};
