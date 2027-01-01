#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "CalyxWeaponKind.h"
#include "CalyxWeaponData.h"
#include "CalyxImpactCamera.h"
#include "CalyxFireField.h"
#include "CalyxCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UStaticMesh;
struct FMinimalViewInfo;

/** Stock predicted movement. The one change: an about-turn always swings through the camera's forward side. */
UCLASS()
class UCalyxMovement : public UCharacterMovementComponent
{
	GENERATED_BODY()
public:
	UCalyxMovement();
	virtual FRotator ComputeOrientToMovementRotation(const FRotator& CurrentRotation, float DeltaTime, FRotator& DeltaRotation) const override;
	virtual void OnClientCorrectionReceived(class FNetworkPredictionData_Client_Character& ClientData, float TimeStamp, FVector NewLocation, FVector NewVelocity, FMovementBaseInterfaceData* NewMovementBaseInterfaceData, FName NewBaseBoneName, bool bHasBase, bool bBaseRelativePosition, uint8 ServerMovementMode, FVector ServerGravityDirection) override;
	int32 Corrections = 0;
	float LargestCorrection = 0;
};

/** Everything the pose needs, gathered on the game thread once per frame. */
struct FCalyxPoseInput
{
	FTransform MeshToWorld = FTransform::Identity;
	FVector Velocity = FVector::ZeroVector;
	float ActorYaw = 0;
	float WishYaw = 0;
	bool bWish = false;
	float ViewYaw = 0;
	float ViewPitch = 0;
	float Aim = 0;          // 0 relaxed carry, 1 weapon up
	float DodgeTime = -1;
	bool bSprinting = false;
	float AttackTime = -1;  // seconds since the attack began, -1 when idle
	float SwapTime = -1;
	float Draw = 0;
	ECalAction Action = ECalAction::None;
	float ActionAge = -1.f;
	float Guard = 0.f;
	bool bDrawing = false;
	ECalyxWeapon Held = ECalyxWeapon::Spear;
	ECalyxWeapon Stowed = ECalyxWeapon::Bow;
	float Charge = 0.f;
	bool bCharging = false;
	float ActionPace = 1.f;
};

/** Numbers the pose reports back, used by the telemetry. */
struct FCalyxPoseReport
{
	float Phase = 0, MoveWeight = 0, Twist = 0, Lean = 0;
	float StrikeEvaluated = -1;
	bool bLeftPlanted = false, bRightPlanted = false;
};

/** Authoritative, owner-only result of a single hit. Several can arrive on the same frame. */
struct FCalyxImpact
{
	uint32 Serial = 0;
	TWeakObjectPtr<AActor> Target;
	FVector At = FVector::ZeroVector;
	int32 Amount = 0;
	bool bWeak = false;
	ECalAction Action = ECalAction::None;
	float When = 0.f;
};

/**
 * While Nell's offer is open, the owner's view swings round until both people stand side by side, left of the panel.
 * It only changes the finished view. Control rotation, the boom and everything the server sees stay as they were.
 */
class FCalyxTalkCamera
{
public:
	void Present(const ACalyxCharacter& Me, float Dt, bool bTalking, bool bHurry, FMinimalViewInfo& View);
	void Reset() { *this = FCalyxTalkCamera(); }

private:
	struct FShot { FVector Focus = FVector::ZeroVector, Spot = FVector::ZeroVector; FRotator Look = FRotator::ZeroRotator; };
	FShot Frame(const FVector& Mine, double LookYaw, double Away) const;
	bool IsClear(const ACalyxCharacter& Me, const FVector& Mine, double LookYaw, double Away) const;
	bool Choose(const ACalyxCharacter& Me, const FVector& Mine, double ViewYaw);

	FVector Theirs = FVector::ZeroVector; // Nell's feet
	double Yaw = 0, Distance = 0;         // the chosen angle, kept until the view is back with the player
	float Swing = 0;                      // how far the view has to turn for it, degrees
	float Blend = 0, Speed = 0;           // 0 the player's own view, 1 the conversation
	float Reach = 1;                      // below 1 while something solid holds the camera in
	bool bHeld = false, bRefused = false;
};

USTRUCT()
struct FCalyxAttack
{
	GENERATED_BODY()
	UPROPERTY() uint8 Serial = 0;
	UPROPERTY() ECalyxWeapon Weapon = ECalyxWeapon::Spear;
};

UCLASS()
class ACalyxCharacter : public ACharacter
{
	GENERATED_BODY()
public:
	ACalyxCharacter(const FObjectInitializer& Init);
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Local player intent
	void Look(float Yaw, float Pitch);
	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;
	void SetAiming(bool bInAiming);
	void SwapWeapon();
	void Attack();
	void ServerResolveMove(ECalAction Action, float DrawAlpha, bool bEmpowered, const FRotator* BowView = nullptr);
	void CommitSwap(ECalyxWeapon NewWeapon);
	void CombatPose(ECalAction Action);
	const TArray<FCalyxImpact>& RecentImpacts() const { return HitReceipts; }
	UFUNCTION(Client, Reliable) void ClientStrike(AActor* Target, FVector_NetQuantize At, FVector_NetQuantizeNormal Normal,
		int32 Amount, bool bWeak, ECalAction Action, bool bSecondary);
	void SetSprinting(bool bRequested);
	void Dodge(const FVector& Wish);
	bool IsDodging() const;
	bool IsEvadingDamage() const;
	bool CanAct() const;
	bool HasEnteredWorld() const;
	virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override;

	UFUNCTION(Server, Reliable) void ServerSprint(bool bRequested);
	UFUNCTION(Server, Reliable) void ServerDodge(FVector_NetQuantizeNormal Direction);
	UPROPERTY(Replicated) bool bSprinting = false;
	UPROPERTY(ReplicatedUsing = OnRep_Dodge) uint8 DodgeSerial = 0;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UHuntPlayerComponent> Hunt;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UCalyxCombatComponent> Combat;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UCalyxSupportComponent> Support;
	bool IsPracticePilot() const { return bPracticePilot; }
	UPROPERTY(VisibleAnywhere) TObjectPtr<class USeekerAppearanceComponent> Outfit;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UWeaverKitComponent> WeaverKit;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class USeekerArmoryComponent> Armory;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class USeekerImplementsComponent> Implements;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UCalyxBattleFx> BattleFx;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UCalyxFittingComponent> Fitting;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UCalyxProfileComponent> Profile;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UHuntSoundComponent> HuntSound;

	UFUNCTION(Server, Reliable) void ServerSetAiming(bool bInAiming);
	UFUNCTION(Server, Reliable) void ServerSetWeapon(ECalyxWeapon InWeapon);
	/** Carries no target, damage or position. The server works all of that out from its own copy of the player. */
	UFUNCTION(Server, Reliable) void ServerAttack();
	UFUNCTION(NetMulticast, Unreliable) void MulticastArrow(FVector_NetQuantize Start, FVector_NetQuantize End, float Flight, ECalAction Action);

	UPROPERTY(ReplicatedUsing = OnRep_Weapon) ECalyxWeapon Weapon = ECalyxWeapon::Spear;
	UPROPERTY(Replicated) bool bAiming = false;
	UPROPERTY(Replicated) FCalyxFireField FireField;
	// Server-only. An old field, arrow or delayed blast must never outlive a profile change.
	uint32 CombatEpoch = 1;
	UPROPERTY(ReplicatedUsing = OnRep_Attack) FCalyxAttack LastAttack;
	/** Input heading for other players: 0 = no input, otherwise 1 + yaw in 254 steps. Lets the torso lead turns remotely too. */
	UPROPERTY(Replicated) uint8 WishHeading = 0;
	UPROPERTY(Replicated) uint8 Seat = 0;
	// Authority-only hunt key. A signed-in local character keeps its rights across seat changes.
	FString HuntGuestId() const;

	FCalyxPoseInput PoseInput;
	FCalyxPoseReport PoseReport;
	FString SeatName() const { return FString::Chr(TCHAR('A' + FMath::Min<int32>(Seat, 19))); }
	float Cooldown() const { return Weapon == ECalyxWeapon::Spear ? 0.62f : 0.85f; }
	UCalyxMovement* Move() const { return CastChecked<UCalyxMovement>(GetCharacterMovement()); }

	UPROPERTY() TObjectPtr<USpringArmComponent> Boom;
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;

private:
	float DodgeStart = -100.f;
	UFUNCTION() void OnRep_Dodge();
	void BeginDodge(const FVector& Direction);
	UFUNCTION() void OnRep_Weapon();
	UFUNCTION() void OnRep_Attack();
	void BeginAttackPose(ECalyxWeapon InWeapon);
	void BeginSwapPose();
	void UpdateFacing();
	void UpdateGear(float Dt);
	void ServerResolveAttack(ECalyxWeapon InWeapon);
	UStaticMeshComponent* AddGear(const TCHAR* Mesh, FName Name);
	void AttachInMeshSpace(USceneComponent* Part, FName Bone, const FTransform& MeshSpace);

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Spear;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Bow;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> StringTop;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> StringBottom;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Arrow;
	ECalyxWeapon Shown = ECalyxWeapon::Spear;
	ECalyxWeapon ShownBack = ECalyxWeapon::Bow;
	float LastBlowAge = -1.f;
	float AttackStart = -100, SwapStart = -100, LastServerAttack = -100, LastLocalAttack = -100;
	ECalyxWeapon AttackWeapon = ECalyxWeapon::Spear;
	FTimerHandle ImpactTimer;
	bool bPlacedGear = false;
	bool bPracticePilot = false;
	TArray<FCalyxImpact> HitReceipts;
	uint32 HitSerial = 0;
	FCalyxImpactCamera ImpactCamera;
	FCalyxTalkCamera TalkCamera;
};
