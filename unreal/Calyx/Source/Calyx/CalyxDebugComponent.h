#pragma once

#include "CoreMinimal.h"
#include "CalyxDebugRegistry.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "CalyxDebugComponent.generated.h"

class FCalyxDebugPanel;

/**
 * One player's line to the debug menu. The server adds it to each controller, and only when debug is on: without -CalyxDebug there is
 * no component, so there is nothing a client could call. Every request is checked again when it arrives.
 * What is switched on lives here and in the subsystem below, in memory only. It is gone when the server stops or the player leaves.
 */
UCLASS(Transient)
class UCalyxDebugComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UCalyxDebugComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Props) const override;
	virtual void TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** The component of whoever plays this pawn, or of this controller. Null with debug off. */
	static UCalyxDebugComponent* Of(const AActor* Pawn);

	// ---- Both sides ----
	bool IsAllowed() const { return bAllowed; }
	ACalyxController* Player() const;
	ACalyxCharacter* Seeker() const;
	/** The value the server holds for a row. On a client as last sent, at most a second old. */
	float Value(FName Id) const;
	bool IsOn(FName Id) const { return Value(Id) != 0.f; }
	float DamageScale() const;
	/** What is switched on, for the corner of the screen. Empty when everything is as it should be. */
	FString MarkText() const;
	float ServerRate() const { return Rate; }

	// ---- Server ----
	/** The one way in. Access is a parameter so that a test can ask what would happen on another server. */
	void Execute(CalyxDebug::EAccess Access, FName Id, float Value);
	void SetAllowed(bool bNow) { bAllowed = bNow; }
	void Remember(FName Id, float Value) { Kept.Add(Id, Value); }
	float Remembered(const FCalDebugAction& Row) const { const float* At = Kept.Find(Row.Id); return At ? *At : Row.Default; }
	void ShowValues();
	/** What the last request came to. Also told to the owner. */
	const FString& LastAnswer() const { return Answer; }
	bool LastOk() const { return bAnswerOk; }
	/** Puts the Seeker on open ground at or near a point, facing it. Asks nothing about fights or distance. */
	bool Travel(const FVector2D& To, FString& OutError);
	bool TravelTo(const FTransform& Stand, FString& OutError);

	// ---- Owning client ----
	bool HandleInput(ACalyxController& Controller, float Dt, bool bOtherPanel);
	bool IsMenuOpen() const;
	void Send(FName Id, float Value) { ServerRun(Id, Value); }
	FCalyxDebugPanel* Menu() const { return Panel.Get(); }

	UFUNCTION(Server, Reliable) void ServerRun(FName Id, float Value);
	/** While the menu is open the values are refreshed four times a second instead of once. */
	UFUNCTION(Server, Reliable) void ServerWatch(bool bOpen);

private:
	friend class UCalyxDebugSubsystem;

	UFUNCTION(Client, Reliable) void ClientAnswer(FName Id, bool bOk, const FString& Text);
	UFUNCTION(Client, Reliable) void ClientArrived(FRotator View);

	void KeepRefilled(ACalyxCharacter& Who) const;
	void KeepFast(ACalyxCharacter& Who);

	UPROPERTY(Replicated) bool bAllowed = false;
	UPROPERTY(Replicated) TArray<float> Values; // one for each row of the registry
	UPROPERTY(Replicated) float Rate = 0.f;

	TMap<FName, float> Kept; // server only, never saved
	FString Answer;
	double NextShow = 0;
	bool bAnswerOk = false;
	bool bWatched = false;
	bool bFastApplied = false;
	TSharedPtr<FCalyxDebugPanel> Panel;
};

/** What the debug menu has changed for everybody in this world. Exists on a server that was started with -CalyxDebug, and nowhere else. */
UCLASS()
class UCalyxDebugSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static bool IsWanted(CalyxDebug::EAccess Access) { return Access != CalyxDebug::EAccess::Off; }
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override { return Type == EWorldType::Game || Type == EWorldType::PIE; }
	virtual void Tick(float Dt) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UCalyxDebugSubsystem, STATGROUP_Tickables); }
	static UCalyxDebugSubsystem* Get(const UActorComponent& Component);

	bool IsFrozen() const { return bFrozen; }
	void Freeze(bool bNow);
	/** Ahead of the Seeker, on open ground. */
	AActor* SpawnMachine(const ACalyxCharacter& By, int32 Kind, int32 Level, int32 Tier, FString& OutError);
	int32 RemoveMachines(const FVector& Around, float RadiusCm);
	int32 ResetMachines();
	static constexpr int32 MaxSpawned = 40;

private:
	void HoldStill();

	TArray<TWeakObjectPtr<AActor>> Spawned;
	bool bFrozen = false;
	double RateFrom = 0;
	int32 RateFrames = 0;
	float Rate = 0.f;
};
