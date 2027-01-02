#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "CalyxTraversalMoves.generated.h"

/** What a Seeker does beyond walking, jumping and the dodge. The number is the engine's custom movement mode, so it goes over the network. */
enum class ECalyxMove : uint8
{
	None = 0,
	Slide = 1,
	Vault = 2,
};

/** One vault: where her feet start and land, and the obstacle between. Worked out alike by the owner and the server, and sent to friends for the pose. */
USTRUCT()
struct FCalyxVault
{
	GENERATED_BODY()
	UPROPERTY() FVector_NetQuantize10 From = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 To = FVector::ZeroVector;
	UPROPERTY() float Top = 0;     // world height
	UPROPERTY() float Near = 0;    // along the way, where the obstacle begins and ends
	UPROPERTY() float Far = 0;
	UPROPERTY() float Seconds = 0; // 0: none
	float Speed = 0;               // along the ground when it began, and again when it ends

	FVector Way() const { return (To - From).GetSafeNormal2D(); }
	FVector FeetAt(float Age) const;
};

/** What a saved move remembers of these, for when the server corrects it. */
struct FCalyxMoveEnd
{
	ECalyxMove Special = ECalyxMove::None;
	float SinceSlide = 1000;
	bool bLow = false;
	FCalyxVault Vault;
	float VaultAge = 0;
};

/** The slide after a sprint. cm, cm/s, seconds and degrees. See design/traversal-moves.md. */
namespace CalyxSlide
{
constexpr float StartSpeed = 600;  // at least this fast, and sprinting
constexpr float EndSpeed = 300;
constexpr float TopSpeed = 1100;
constexpr float Friction = 350;
constexpr float Gravity = 980;
constexpr float SteepestClimb = 10;
constexpr float Steering = 40;     // degrees a second
constexpr float Pause = 0.5f;      // before the next one
constexpr float HalfHeight = 52;   // of the low capsule, so she fits under 1.1 m
constexpr float CrawlSpeed = 200;
constexpr float KeptPress = 0.18f; // a press this long before she can is kept, as with attacks
constexpr float Step = 20;         // higher than this is a wall to her, not a step

/** Speed after Dt, on ground that climbs this many degrees the way she goes. Below 0 is downhill. */
float SpeedAfter(float Speed, float Climb, float Dt);
/** The heading after Dt, turned towards the wish as far as the steering allows. Pulling back does not turn her. Both flat. */
FVector HeadingAfter(const FVector& Heading, const FVector& Wish, float Dt);
}

/** Over a low obstacle, with the jump key. cm, cm/s and seconds. */
namespace CalyxVault
{
constexpr float StartSpeed = 150;   // towards it
constexpr float Lowest = 40, Highest = 120, Deepest = 120;
constexpr float Near = 80;          // from her front to the obstacle
constexpr float Early = 0.2f;       // or this long before she gets there, if that is further
constexpr float Level = 50;         // the far side may be this much higher or lower. It is a way across, not a way up
constexpr float Shortest = 0.5f, Longest = 0.7f;
constexpr float Facing = 0.77f;     // cosine: no more than 40 degrees off square

float Seconds(float Distance, float Speed);
}
