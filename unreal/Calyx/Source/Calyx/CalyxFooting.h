#pragma once
#include "CoreMinimal.h"

class AActor;
class UAnimSequence;

/** When each foot passes under the body in one looping clip. Cycles is 0 when the clip could not be read. */
struct FClipMarkers
{
	int32 Cycles = 0;
	float Stride = 0;            // ground covered by one left and right step, cm
	float L[4] = {}, R[4] = {};  // fractions of the clip
	float Speed = 0;             // the speed the clip was made for, cm/s. Only filled in for measured clips
};

/** What one foot has under it. Written on the game thread before the pose is evaluated, read by the pose. */
struct FFootGround
{
	FVector At = FVector::ZeroVector;
	FVector2D Grade = FVector2D::ZeroVector; // rise per cm along world X and Y
	float Ahead = 0;                         // how far a step in the foot's way stands above this surface
	bool bHit = false;
	double Height(const FVector2D& P) const { return At.Z + (Grade | (P - FVector2D(At)).GetClampedToMaxSize(25.)); }
};

/** Game thread helpers for the hand-written pose. See design/footing.md. */
namespace CalyxFooting
{
/** Mark a smooth incline that stands in for visible stairs 44 cm deep with this, and feet use the treads that are drawn. */
FName TreadTag();
/** 1 close to a player who can see this actor, falling to 0 in the distance. Always 0 on a server and without a renderer. */
float Nearness(const AActor& Who);
/** One short trace under the foot, and a second one in front of it while it swings. Looks up to 50 cm above the body's level and Down below it. */
FFootGround Find(const AActor& Who, const FVector2D& Foot, const FVector2D& Reach, double BodyZ, double Down);
/** Foot timing of the 16 walk clips, 8 unarmed then 8 armed. Measured from the clips on the first call, then shared. */
const FClipMarkers* WalkMarkers(TConstArrayView<const UAnimSequence*> Clips);
}
