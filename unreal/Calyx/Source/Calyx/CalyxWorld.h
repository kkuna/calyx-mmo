#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "CalyxWorld.generated.h"

class UStaticMeshComponent;
class ACalyxCharacter;
class ACalyxController;
class ACalyxPlayerState;
enum class ECalBind : uint8;

struct FCalyxGuestHold
{
	TWeakObjectPtr<ACalyxCharacter> Pawn;
	TWeakObjectPtr<ACalyxPlayerState> State;
	FRotator View = FRotator::ZeroRotator;
	double Until = 0;
};

/** Writes one JSON object per line when -CalyxLog=<file> is given. Silent otherwise. */
struct FCalyxTelemetry
{
	static bool On();
	static void Event(const UWorld* World, const TCHAR* Kind, const FString& Fields);
	static void Close();
};

UCLASS()
class ACalyxPost : public AActor
{
	GENERATED_BODY()
public:
	ACalyxPost();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void ServerHit(int32 Damage, const FVector& Dir, ACalyxCharacter* By);
	UPROPERTY(ReplicatedUsing = OnRep_Hp) int32 Hp = 100;
	UPROPERTY(Replicated) FVector_NetQuantizeNormal HitDir = FVector::ForwardVector;
	float ShownHp = 100, LastHit = -100;
	int32 LastDamage = 0;
private:
	UFUNCTION() void OnRep_Hp(int32 Old);
	void React(int32 Old);
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY() TObjectPtr<USceneComponent> Hinge;
	UPROPERTY() TObjectPtr<class UCapsuleComponent> Solid;
	float Fall = 0;
	FTimerHandle ResetTimer;
};

UCLASS()
class ACalyxArrow : public AActor
{
	GENERATED_BODY()
public:
	ACalyxArrow();
	void Fly(const FVector& A, const FVector& B, float Seconds);
	virtual void Tick(float Dt) override;
private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	FVector From, To;
	float Time = 0, Flight = 0.1f;
};

/** Ground collision on every machine; light, grass, trees and sky only where someone is looking. */
UCLASS()
class ACalyxClearing : public AActor
{
	GENERATED_BODY()
public:
	ACalyxClearing();
	virtual void BeginPlay() override;
private:
	UPROPERTY() TObjectPtr<USceneComponent> Base;
};

UCLASS()
class ACalyxGameState : public AGameStateBase
{
	GENERATED_BODY()
public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** Server time at which scripted runs begin. 0 until everyone has joined. */
	UPROPERTY(Replicated) double GoTime = 0;
};

UCLASS()
class ACalyxGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ACalyxGameMode();
	virtual void StartPlay() override;
	virtual void RestartPlayer(AController* C) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	void AdmitGuest(ACalyxController* PC, FGuid Handle);
	bool HoldGuest(ACalyxController* PC);
	void ExpireGuests();
	virtual void Tick(float Dt) override;
	int32 Ready = 0;
	// One transient transaction store per server world, shared by all local guest pawns.
	class FCalHuntLedger& Ledger();
	/** The machines that live in the valley. Null while a check places its own. */
	const class FCalyxPopulation* Wildlife() const { return Population.Get(); }
private:
	void SpawnMachine();
	TSharedPtr<class FCalHuntLedger> HuntLedger;
	TSharedPtr<class FCalyxPopulation> Population;
	TMap<FGuid, FCalyxGuestHold> Holds;
	int32 RequiredPlayers = 1;
#if WITH_EDITOR
	FString LocalStopRequest;
	double NextStopCheck = 0;
#endif
	bool bAutomated = false, bHuntTest = false, bPostTest = false;
	float NextSample = 0;
	double QuitAt = 0;
};

UCLASS()
class ACalyxHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
};

UCLASS()
class ACalyxController : public APlayerController
{
	GENERATED_BODY()
public:
	bool bShowNames = true;
	virtual void PawnLeavingGame() override;
	virtual void CleanupPlayerState() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UFUNCTION(Client, Reliable) void ClientRequestGuest();
	UFUNCTION(Server, Reliable) void ServerJoinGuest(FGuid Handle);
	UFUNCTION(Client, Reliable) void ClientGuestJoined(FGuid Handle, bool bResumed);
	UFUNCTION(Server, Reliable) void ServerResetTrail();
	UFUNCTION(Client, Reliable) void ClientResetTrail();
	// Private to the server and this connection. This value never goes in public player state or a travel URL.
	FGuid GuestHandle;
	bool bAwaitingGuest = false;
	void SetCursorFree(bool bFree);
	bool IsCursorFree() const { return bCursorFree; }
	bool IsSocialOpen() const;
	bool IsProfileOpen() const;
	TSharedPtr<class FCalyxDesktop> Desktop;
	/** The job offer, the journal and the map. Drawn by the HUD. Null where nobody is at the keys. */
	TSharedPtr<class FCalyxJobPanel> Jobs;
	bool IsJobsOpen() const;
	bool IsDesktopOpen() const;
	bool ActionDown(ECalBind Action) const;
	bool ActionPressed(ECalBind Action) const;
	bool ActionReleased(ECalBind Action) const;
	virtual void FlushPressedKeys() override;
	bool PreviewProfile(struct FMinimalViewInfo& Camera) const;
	virtual void BeginPlay() override;
	virtual void PreProcessInput(const float DeltaTime, const bool bGamePaused) override;
	/** Runs between reading the keys and applying the look rotation, so mouse movement lands on the same frame. */
	virtual void PostProcessInput(const float Dt, const bool bPaused) override;
	/** Scripted clients call this once shaders and assets have settled, so the run starts on smooth frames. */
	UFUNCTION(Server, Reliable) void ServerReady();
private:
	bool bCounted = false, bReadySent = false, bHuntTest = false;
	TSharedPtr<struct FCalyxSocialPanel> SocialPanel;
	TSharedPtr<class FCalyxProfilePanel> ProfilePanel;
	TSharedPtr<class FCalyxActionMap> ActionMap;
	bool bCursorFree = false;
	bool bHoldingGuest = false;
	double PreviousReset = -10.;
	float Settled = 0.f, CaptureAt = 0.f;
	FString CaptureDir;
	bool bAwaitingOpeningFrame = false;
#if WITH_EDITOR
	TSharedPtr<struct FCalyxRouteCheck> RouteCheck;
	TSharedPtr<struct FCalyxStrideCheck> StrideCheck;
#endif
};
