#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ReachTraversal.generated.h"

/** Everything a Seeker can stand on or walk into in the valley, apart from the Scrap-Hound. See design/traversal.md. */
namespace ReachTraversal
{
/** Walkable radius from the middle of the hunting ground, in cm, and from the line WestReach.h draws west of it. EmeraldReach.cpp checks that its stones and brush agree. */
constexpr float Rim = 4850.f;
/** Ground height in world cm, shared by scenery and the collision for its footings. Follows the mesh where its cells widen, west of X -6000. */
float SurfaceZ(const FVector2D& XY);
/** How far the valley's ground lifted the first region's own here. Nothing within 50 m of its middle line. */
float Moved(const FVector2D& XY);
}

enum class EReachShape : uint8
{
	Box,   // Half is the half extent
	Trunk, // upright capsule: Half.X is the radius, Half.Z the half height
	Hull,  // the convex shape of /Game/Hunt/Reach/Collision/SM_Walk<Hull>
};

struct FReachSolid
{
	EReachShape Shape = EReachShape::Box;
	FTransform At;
	FVector Half = FVector::ZeroVector;
	const TCHAR* Hull = nullptr;
	bool bStep = true;   // a Seeker may step up on to it
	bool bPlanted = false; // a trunk or a rock past the first region. -CalyxNoPlants leaves it out, to measure what it costs a server
	bool bCamera = true; // pulls the camera in. Off for thin things, which would make it jump
};

/** The same list in the same order on every machine. Worked out in EmeraldReach.cpp from the layout that is drawn. */
TArray<FReachSolid> ReachSolids();

/**
 * Builds the ground and every solid piece on its owner, on servers and headless clients too.
 * It runs while the level's actors initialise, before BeginPlay, so there is a floor before the first pawn arrives.
 * Each piece has a fixed name and is net addressable, so server corrections can refer to whatever a player stands on.
 */
UCLASS()
class UReachTraversalComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UReachTraversalComponent();
	virtual void InitializeComponent() override;
};
