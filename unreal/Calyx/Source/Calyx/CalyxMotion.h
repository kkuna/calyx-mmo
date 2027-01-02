#pragma once
#include "CoreMinimal.h"
#include "CalyxInertia.h"
#include "Engine/DataAsset.h"
#include "CalyxMotion.generated.h"

class UAnimSequence;
struct FPoseContext;

/** What a clip is for. */
UENUM()
enum class ECalMotionKind : uint8
{
	Stand,  // the resting loop
	Ready,  // the resting loop with a weapon up
	Break,  // shifting weight and looking round, now and then
	Turn,   // turning on the spot
	Go,     // everything that travels and ends travelling: loops, starts, pivots, corners
	Stop,
	Leap,   // off the ground
	Fall,
	Land,
};

USTRUCT()
struct FCalMotionClip
{
	GENERATED_BODY()
	UPROPERTY() ECalMotionKind Kind = ECalMotionKind::Go;
	UPROPERTY() bool bLoop = false;
	UPROPERTY() bool bHeavy = false; // a landing from high up. Of a leap: she only steps off an edge
	UPROPERTY() bool bStays = false; // ends at rest
	UPROPERTY() int32 First = 0;  // of its frames in Move and Down
	UPROPERTY() int32 Count = 0;
	UPROPERTY() float Event = 0;  // seconds: a leap leaves the ground here, a landing touches it
};

/**
 * Motion-captured clips and what the game knows about every frame of them. scripts/motion_import.py makes the asset.
 * A frame is found again by where the feet are, how they move, and where the body goes next. See design/movement.md.
 */
UCLASS(BlueprintType)
class UCalyxMotionSet : public UDataAsset
{
	GENERATED_BODY()
public:
	static constexpr int32 Rate = 60;        // frames a second in Move and Down
	static constexpr int32 Skip = 2;         // every second one can be searched for
	static constexpr int32 Pose = 14;        // both feet, their speeds, and the speed of the hips
	static constexpr int32 Path = 12;        // where the body will be, and will face, at three moments
	static constexpr int32 Width = 28;       // both, filled up to whole registers
	static constexpr float Ahead[3] = { 0.2f, 0.4f, 0.6f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion") TArray<TObjectPtr<UAnimSequence>> Clips;
	UPROPERTY() TArray<FCalMotionClip> Index;
	UPROPERTY() TArray<FVector3f> Move;      // where the clip travels in its own frame, cm/s, and how fast it turns, degrees a second
	UPROPERTY() TArray<uint8> Down;          // 1 left ball on the ground, 2 right
	UPROPERTY() TArray<float> Features;      // Width numbers for every searchable frame, already brought to one scale
	UPROPERTY() TArray<float> Mean;
	UPROPERTY() TArray<float> Scale;

	/** Editor only. Reads the clips and fills in everything above. Returns a line for the log. */
	UFUNCTION(BlueprintCallable, Category = "Motion") FString Measure();

	bool IsReady() const;
	/** The set, or null without the art, on a server, when nothing is drawn and until it has loaded. Never waits. Game thread. */
	static const UCalyxMotionSet* Get();
	/** Start reading it from the disk in the background. */
	static void Preload();

	struct FFound { int32 Clip = INDEX_NONE; float Time = 0, Cost = 1e9f; };
	/** The closest frame to Want among these kinds. Around: only this many seconds after each clip's event. Not: a stretch of one clip to leave out. Passing: what a clip that is no loop costs extra. */
	FFound Search(const float* Want, uint32 Kinds, float Around = -1, int32 NotClip = INDEX_NONE, float NotTime = 0, bool bHeavy = false, float PathWeight = 1, float Passing = 0, bool bStays = false) const;
	const float* FeatureAt(int32 Clip, float Time) const;
	int32 FrameAt(int32 Clip, float Time) const;
	float Cost(const float* Want, const float* Is, float PathWeight = 1) const;
	float Normal(int32 N, float Value) const { return (Value - Mean[N]) * Scale[N]; }
	float Length(int32 Clip) const;
};

inline constexpr uint32 CalBit(ECalMotionKind K) { return 1u << uint32(K); }

/** What the game wants of the body this frame. Directions are in the body's own frame: Y ahead, X to its left. */
struct FCalMotionAsk
{
	FVector2f Speed = FVector2f::ZeroVector; // of the capsule
	FVector2f Want = FVector2f::ZeroVector;  // where the player wants it to go, zero without input
	float TurnTo = 0;     // degrees the body still has to turn
	float BodyYaw = 0;    // world
	float FallSpeed = 0;  // downwards, cm/s
	bool bWish = false, bUp = false, bAir = false, bJump = false, bHold = false; // hold: a dodge has the legs
	bool bFresh = false;  // something other than a clip posed the feet, so go by where they really are
	FVector Foot[2] = {}, FootSpeed[2] = {}; // for bFresh: in the body's frame, speeds over the ground
	uint32 Seed = 0;
	float Dt = 0;
};

/** Plays one captured clip at a time, chooses the next one, and lets the body carry its swing from one into the other. */
struct FCalMotionPlayer
{
	void Step(const UCalyxMotionSet& Set, const FCalMotionAsk& Ask);
	void Sample(const UCalyxMotionSet& Set, FPoseContext& Output, float Dt);
	void Reset() { *this = FCalMotionPlayer(); }

	bool Resting() const { return bResting; }
	bool Landing() const { return bLanding; }
	bool Down(int32 Foot) const { return (Contact >> Foot) & 1; }

	int32 Clip = INDEX_NONE;
	float Time = 0, Pace = 1;
	float Stride = 1;      // what the steps still have to be stretched by
	float Warp = 0;        // degrees the legs turn under the chest
	FVector2f Travel = FVector2f::ZeroVector; // how the body would move by the clip alone, in its own frame, cm/s
	int32 Switches = 0;

private:
	void Play(const UCalyxMotionSet& Set, int32 InClip, float InTime, float Half);
	void Ask26(const UCalyxMotionSet& Set, const FCalMotionAsk& Ask, float* Out) const;

	float Steady = 0;      // seconds of running straight on at one speed
	float Age = 9, Since = 9, AirTime = 0, RestTime = 0, NextBreak = 9, HalfLife = 0.09f;
	float FeetYaw = 0, WarpV = 0, PaceV = 0, StrideV = 0;
	float WarpTo = 0;
	FVector2f LastWant = FVector2f::ZeroVector;
	uint8 Contact = 3;
	bool bResting = true, bLanding = false, bWasAir = false, bNew = false, bWasHold = false, bWasUp = false;
	FCalInertia Inertia; // what is left of the pose before the last change
};
