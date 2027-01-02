#pragma once
#include "CoreMinimal.h"
#include "CalyxInertia.h"
#include "CalyxWeaponData.h"
#include "Engine/DataAsset.h"
#include "CalyxKit.generated.h"

class UAnimSequence;
struct FPoseContext;

/** One action and the recorded clip that plays for it. */
USTRUCT(BlueprintType)
struct FCalKitMove
{
	GENERATED_BODY()
	/** An ECalAction by its number. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") int32 Action = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") int32 Clip = 0;
	/** The way back, for a blow that is struck from both sides. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") bool bOther = false;
	/** Until the blow lands the load clip plays, driven by the draw. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") bool bLoads = false;
	/** At the moment of the blow the weapon points exactly where the player aims. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") bool bAimed = true;
	/** Pairs: a phase as in CalyxBattlePose.cpp (1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over), and the second of the clip that belongs there. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<FVector2D> Keys;
	/** For a kit at its own speed, instead of Keys: the second of the clip at the press, and the one where its movement is over. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") double Begin = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") double End = 0;
	/** Degrees the whole clip is turned to the right, so that the point lands where she aims. Nothing in it is bent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") double Turn = 0;
	/** From the clip's hips to the point of the weapon as the blow lands, mesh space. On the move her own hips carry the clip, and the turn follows from this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") FVector Point = FVector(0, 200, 0);
	/** How fast what she did before dies away, in seconds for half of it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") double Blend = 0.06;
	/** The clip steps forward by itself. The step of the server carries it, so her legs stay in the clip meanwhile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") bool bSteps = false;
	/** How much of the player's look up and down the blow follows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") double Follow = 0;
};

/** A weapon in the right fist as it was recorded, sixty times a second, and whether each foot carries weight. */
USTRUCT(BlueprintType)
struct FCalKitGrip
{
	GENERATED_BODY()
	/** X runs to the point. In the frame of the right hand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<FQuat> Turn;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<bool> DownLeft;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<bool> DownRight;
};

/** Where the recorded weapon was through one clip, sixty times a second. In the frame of the recorded body, like its bones. */
USTRUCT(BlueprintType)
struct FCalKitShaft
{
	GENERATED_BODY()
	/** X runs up the shaft to the end that strikes, Z is the striking edge turned round. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<FQuat> Turn;
	/** How far up the shaft each hand is, counted from the butt in cm, and 1 while it holds on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<double> Right;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<double> Left;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<double> OnRight;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<double> OnLeft;
};

/**
 * Recorded fighting motion for one weapon. scripts/kit_import.py makes it and Git ignores it: without it the weapon keeps the drawn poses
 * of CalyxBattlePose.cpp and CalyxRolePose.cpp. The server never reads any of this. See design/battle-pose.md.
 */
UCLASS(BlueprintType)
class UCalyxKit : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<TObjectPtr<UAnimSequence>> Clips;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<FCalKitMove> Moves;
	/** The clip between blows, and the second of it for each tenth of the draw. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") int32 Load = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<double> LoadAt;
	/** The bow in the frame of the left hand, and the nock in the frame of the right one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") FVector GripForward = FVector::ForwardVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") FVector GripUp = FVector::UpVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") FVector Nock = FVector::ZeroVector;
	/** For everything with a shaft: one for each clip, and how long the recorded weapon was. Its actions are the only ones with a clip, and between blows she keeps her own stance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<FCalKitShaft> Shafts;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") double ShaftLength = 0;
	/** Her hips and legs keep the drawn stance, for clips of someone who floats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") bool bUpperBody = false;
	/** One for each clip: the blows play as they were recorded, at their own speed, with nothing bent, and everything else keeps its drawn pose. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kit") TArray<FCalKitGrip> Grips;

	bool IsReady() const;
	bool IsNatural() const { return Grips.Num() > 0; }
	const FCalKitMove* Find(ECalAction Action, bool bOther = false) const;
	/** Start reading whatever is installed from the disk, in the background. */
	static void Preload();
	/** The kit for this weapon, or null without the art, on a server, when nothing is drawn and until it has loaded. Never waits. Game thread. */
	static const UCalyxKit* Get(ECalyxWeapon Weapon);
};

/** What the recorded clip says about this frame, for the arms and the head. Mesh space, hands and elbows measured from between the shoulders. */
struct FCalKitPose
{
	float Weight = 0;   // of the chest and arms
	float Stand = 0;    // of the hips and legs, 0 on the move
	float Aimed = 0;    // how exactly the weapon has to follow the aim
	float OnString = 0; // the right hand belongs to the string
	FVector Wrist[2] = {}, Elbow[2] = {};
	FQuat Shaft = FQuat::Identity;  // as in FCalKitShaft
	float Along[2] = {}, On[2] = {}; // left, right
	FQuat Hand[2] = { FQuat::Identity, FQuat::Identity }, Head = FQuat::Identity;
};

/** Plays the clips of one kit, one at a time. Worker thread. */
struct FCalKitPlayer
{
	/** Puts the pose of this second of the clip into Output. A new clip starts from wherever the last one left the body. */
	void Sample(const UCalyxKit& Kit, int32 Clip, float Time, FPoseContext& Output, float Dt);
	/** The weapon at the same moment. Call it right after Sample. */
	void Hold(const UCalyxKit& Kit, FCalKitPose& Out, float Dt);
	void Reset() { *this = FCalKitPlayer(); }

	float OnString = 0, Aimed = 0;

private:
	FCalInertia Inertia;
	int32 Last = INDEX_NONE;
	float LastTime = 0;
	bool bChanged = false;
	// What the weapon still has of the clip before.
	FQuat WasShaft = FQuat::Identity, OffShaft = FQuat::Identity;
	float Was[4] = {}, Off[4] = {}, Since = 1;
};

/** What a clip that plays as it was recorded needs to know about this frame. */
struct FCalBlowNow
{
	const UAnimSequence* Clip = nullptr; // null is the pose she has anyway
	int32 Serial = 0;                    // another number for every blow
	float Time = 0;                      // second of the clip
	float Stand = 1;                     // 1 the back is exactly the clip's, 0 it turns from her own hips to the clip's chest
	float Legs = 0;                      // how much of the hips and legs is taken here as well. Nothing then fits her feet to the ground
	float HalfLife = 0.06f;              // how fast the rest of the pose before dies away
	float Look = 0;                      // degrees the blow goes up
	float Turn = 0;                      // and to the right, as far as Stand goes. On the move it is worked out from the next three
	FVector Point = FVector::ZeroVector; // from the clip's hips to the point of the weapon as the blow lands. Zero leaves it alone
	FVector Shift = FVector::ZeroVector; // how far the body is from its capsule
	float Aim = 0;                       // degrees the aim is to the right of where the body faces
	FQuat Grip = FQuat::Identity;        // the weapon in the frame of the right hand
};

namespace CalyxKits
{
	/** One moment of a clip as it was recorded. Where somebody walked off to is left out, but not the way they turned: that is part of the blow. */
	void Take(const UAnimSequence& Clip, double At, float Turn, FPoseContext& Out);
}

/** Lays such a clip over a finished pose: back, head, arms and the weapon in the right fist. Worker thread. */
struct FCalBlowPlayer
{
	void Lay(FPoseContext& Output, const FCalBlowNow& Now, float Dt);
	void Forget() { Inertia.Forget(); Held = 0; bWas = false; }

private:
	FCalInertia Inertia;
	int32 Last = 0;
	bool bWas = false;
	float Held = 0;
	FQuat Grip = FQuat::Identity, GripOff = FQuat::Identity; // what is left of how it was held before
	float Turn = 0;
	TArray<FTransform> OwnAt, ClipAt, NewAt;
	TArray<uint8> Part; // what each bone of this level of detail belongs to
	uint16 PartOf = 0;
};
