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

	bool IsReady() const;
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
