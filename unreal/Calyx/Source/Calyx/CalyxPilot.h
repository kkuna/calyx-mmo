#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CalyxPilot.generated.h"

/** Plays a fixed script through the game's own viewport input, records what this client sees, and takes screenshots. */
UCLASS()
class UCalyxPilot : public UActorComponent
{
	GENERATED_BODY()
public:
	UCalyxPilot();
	virtual void BeginPlay() override;
	virtual void TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Fn) override;
private:
	void Hold(const FKey& Key, bool bDown);
	void Tap(const FKey& Key);
	void Mouse(float X, float Y);
	void TurnTo(const FVector& Point, float Dt);
	void Script(float T, float Dt);
	void Sample(float T);
	void Shots(float T);
	bool Once(int32 Id) { bool bSeen; Done.Add(Id, &bSeen); return !bSeen; }
	TMap<FKey, bool> Keys;
	TSet<int32> Done;
	TSet<FKey> Release;
	bool bB = false, bCapture = false;
	float NextBurst = 0, Settled = 0;
	FString ShotDir;
	UPROPERTY() TObjectPtr<class ACameraActor> Portrait;
};
