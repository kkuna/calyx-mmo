#pragma once

#include "CoreMinimal.h"

/** What a Seeker does beyond walking, jumping and the dodge. The number is the engine's custom movement mode, so it goes over the network. */
enum class ECalyxMove : uint8
{
	None = 0,
	Slide = 1,
};

/** What a saved move remembers of these, for when the server corrects it. */
struct FCalyxMoveEnd
{
	ECalyxMove Special = ECalyxMove::None;
	float SinceSlide = 1000;
	bool bLow = false;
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
