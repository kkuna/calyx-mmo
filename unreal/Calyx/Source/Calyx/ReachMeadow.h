#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Tasks/Task.h"
#include "ReachMeadow.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

/** What EmeraldReach.cpp knows about grass and flowers: where each grows and what it looks like. */
namespace ReachMeadow
{
/** One mesh in one colouring, and everywhere it stands in a square. */
struct FGroup { int32 Look = 0; TArray<FTransform> At; };
/** Cm along one side of a square. */
float TileSize();
/** All the grass and flowers of one square. The same every time. Safe on any thread. */
TArray<FGroup> Plant(FIntPoint Tile, float Density);
/** A component that draws one look. Nothing stands in it yet. Null if its mesh is missing. */
UHierarchicalInstancedStaticMeshComponent* Make(AActor& Owner, int32 Look);
/** Every mesh a look can need. */
TArray<UStaticMesh*> Meshes();
}

/**
 * Draws the grass and flowers of the whole Reach, in squares of 32 m round the camera. No grass is drawn past 64 m, so a square further off
 * costs nothing: it is not there. Worker threads work out the plants, and the game thread places a few groups in a frame.
 * Client only, and only where there is a view. Nothing here is solid. See design/planting.md.
 */
UCLASS()
class UReachMeadowComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UReachMeadowComponent();
	virtual void OnRegister() override;
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FTile
	{
		UE::Tasks::TTask<TArray<ReachMeadow::FGroup>> Work;
		TArray<TPair<int32, TWeakObjectPtr<UHierarchicalInstancedStaticMeshComponent>>> Parts;
		int32 Placed = 0;
		bool bDone = false;
	};
	void Clear(FTile& Tile);
	/** Places groups of one square until the time is up. True once all of them stand. */
	bool Place(FTile& Tile, double Until);

	TMap<FIntPoint, FTile> Tiles;
	TMap<int32, TArray<TWeakObjectPtr<UHierarchicalInstancedStaticMeshComponent>>> Spare; // empty ones, kept because repainting a mesh is the slow part
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> Kept;
	float Density = -1.f;
	bool bStarted = false;
};
