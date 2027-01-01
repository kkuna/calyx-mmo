#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BullRig.generated.h"

class ABellowBull;
class UBullVisualComponent;
class UHuntTelegraph;
class UShapeComponent;
struct FHitResult;
namespace Bull { class FPoser; struct FInput; }

/**
 * What the Alpha Bellow-Bull is made of, for weapons and for eyes. Everywhere it keeps a set of query-only shapes on the
 * animal's moving parts. Where something is drawn it also creates and drives the body and the warning on the ground.
 *
 * ABellowBull::UpdateRig creates it and calls Present, and the rest of the game asks the bull itself. It reads only the
 * bull's public state, which is replicated, so a server, its clients and someone who joins late agree. The shapes answer
 * ECC_Visibility and nothing else. No asset is loaded for them.
 */
UCLASS(ClassGroup = (Calyx))
class UBullRig : public UActorComponent
{
	GENERATED_BODY()
public:
	UBullRig();

	/**
	 * Once per tick on the server and on every client, after the actor has moved. With Dt 0 it only switches off what has just
	 * broken or died, unless this is the first call or a new life, which is posed at once without easing.
	 */
	void Present(float Dt);

	/** 0: left valve. 1: right valve. 2: throat. INDEX_NONE: the body, a valve that is off, a dead bull, or something else. */
	int32 HitPart(const FHitResult& Hit) const;

	/** The middle of the chest, in the world. A visibility trace that ends here meets the animal if nothing is in the way. */
	FVector TargetCenter() const;

	/** The middle of a part, in the world. A valve that is off gives the place where it belongs. TargetCenter for any other index. */
	FVector PartCenter(int32 PartIndex) const;

	/** Where TargetCenter is before there is a pose, in the actor's space. */
	static FVector RestingCenter() { return FVector(26, 0, 172); }

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	bool Build();
	static Bull::FInput InputOf(const ABellowBull& Animal);
	static bool IsSolid(const ABellowBull& Animal, int32 Part);
	void Pose(const Bull::FInput& In, float Dt);
	void Warn(const ABellowBull& Animal);
	FVector ToWorld(const FVector& Local) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UShapeComponent>> Shapes; // one for each of Bull::Specs
	UPROPERTY(Transient) TObjectPtr<UBullVisualComponent> Visual;
	UPROPERTY(Transient) TObjectPtr<UHuntTelegraph> Tell;
	TSharedPtr<Bull::FPoser> Poser;
	FVector Core = RestingCenter(), Centre[3] = {}; // in the actor's space
	uint32 Life = 0;
	bool bPosed = false, bDrawn = false;
};
