#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class ACalyxController;
class ACalyxCharacter;
class USkeletalMeshComponent;

/**
 * Plays a fixed 52 second movement script on the flat part of the Clearing and writes what the visible Seeker did to stride.csv.
 * A second, short pass takes the pictures, so no capture hitch can reach the numbers. Same calls as the keyboard, no teleport.
 * Run by scripts/check_stride.py with -CalyxStrideCheck=<directory>. Call Step where the keys are read, before the character moves.
 */
struct FCalyxStrideCheck
{
	FString Directory;
	void Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt);

private:
	void Sample(const ACalyxController& PC, const ACalyxCharacter& Player);
	void Drive(ACalyxController& PC, ACalyxCharacter& Player, float Dt);
	void Picture(ACalyxController& PC, const ACalyxCharacter& Player, float Dt);
	void Save();
	void Finish(bool bPassed, const FString& Detail);

	TWeakObjectPtr<USkeletalMeshComponent> Body;
	TWeakObjectPtr<class ACameraActor> Camera;
	TArray<float> Data;
	int32 Stage = 0, LastStage = -1, Columns = 0;
	float Time = 0, LastDt = 0, LastTime = 0, Clock = 0, Settled = 0, Waited = 0, Blocked = 0;
	float ViewYaw = 0, WantYaw = 0;
	int32 Shot = 0;
	bool bReady = false, bEntered = false, bActed = false, bSaved = false, bEnded = false;
};
#endif
