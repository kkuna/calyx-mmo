#include "CalyxCharacter.h"
#include "CalyxFitting.h"
#include "CalyxJobPanel.h"
#include "CalyxProfileComponent.h"
#include "CalyxSocial.h"
#include "CalyxCombatComponent.h"
#include "CalyxSupportComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "WeaverKitComponent.h"
#include "SeekerArmoryComponent.h"
#include "SeekerImplementsComponent.h"
#include "CalyxBattleFx.h"
#include "Calyx.h"
#include "CalyxTraversalPose.h"
#include "CalyxTrial.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "HuntSoundComponent.h"
#include "ScrapHound.h"
#include "SeekerAppearanceComponent.h"
#include "SunreachPeople.h"
#include "GameFramework/RootMotionSource.h"
#include "GameFramework/PlayerState.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

// ---------------------------------------------------------------- movement

UCalyxMovement::UCalyxMovement()
{
	// Values follow packages/shared/src/math/movementMath.ts where the template clips allow it (38 m/s2 in, 44 m/s2 out).
	MaxWalkSpeed = 550.f;
	MaxAcceleration = 3800.f;
	GroundFriction = 6.f;
	bUseSeparateBrakingFriction = true;
	BrakingFriction = 0.f;
	BrakingDecelerationWalking = 4400.f;
	RotationRate = FRotator(0, 760.f, 0);
	bOrientRotationToMovement = true;
	JumpZVelocity = 480.f;
	AirControl = 0.3f;
	// The slide uses the engine's crouch for its low capsule. Nothing else crouches.
	NavAgentProps.bCanCrouch = true;
	bCanWalkOffLedgesWhenCrouching = true;
	SetCrouchedHalfHeight(CalyxSlide::HalfHeight);
	MaxWalkSpeedCrouched = CalyxSlide::CrawlSpeed; // after a slide that ended under something low
	NetworkSmoothingMode = ENetworkSmoothingMode::Exponential;
}

FRotator UCalyxMovement::ComputeOrientToMovementRotation(const FRotator& Current, float Dt, FRotator& Delta) const
{
	if (Special() != ECalyxMove::None && !Velocity.IsNearlyZero(1)) return FRotator(0, Velocity.Rotation().Yaw, 0);
	const FRotator Want = Super::ComputeOrientToMovementRotation(Current, Dt, Delta);
	const float Turn = FRotator::NormalizeAxis(Want.Yaw - Current.Yaw);
	if (FMath::Abs(Turn) < 150.f || !CharacterOwner) return Want;
	// Near 180 degrees the short way round is a coin toss. Pick the side that faces away from the camera, on client and server alike.
	// Both headings are counted from the camera's, so the answer stays the same all the way round. One that changes as she passes the
	// camera's heading holds her there, running backwards.
	const float View = CharacterOwner->GetControlRotation().Yaw, Now = FRotator::NormalizeAxis(Current.Yaw - View);
	float To = FRotator::NormalizeAxis(Want.Yaw - View);
	if (FMath::Abs(To) > 176.f) To = Now < -4.f ? -180.f : 180.f;
	return FRotator(0, Current.Yaw + FMath::Sign(To - Now) * 100.f, 0);
}

void UCalyxMovement::OnClientCorrectionReceived(FNetworkPredictionData_Client_Character& ClientData, float TimeStamp, FVector NewLocation, FVector NewVelocity, FMovementBaseInterfaceData* NewBase, FName NewBaseBoneName, bool bHasBase, bool bBaseRelativePosition, uint8 ServerMovementMode, FVector ServerGravityDirection)
{
	// Compare with where this client was at the move being corrected. Its current position is a round trip further on.
	const FVector Mine = ClientData.LastAckedMove.IsValid() ? ClientData.LastAckedMove->SavedLocation : UpdatedComponent->GetComponentLocation();
	const float Error = FVector::Dist2D(NewLocation, Mine);
	++Corrections;
	LargestCorrection = FMath::Max(LargestCorrection, Error);
	UE_LOG(LogCalyx, Display, TEXT("CORRECTION client=%.1f,%.1f server=%.1f,%.1f"), Mine.X, Mine.Y, NewLocation.X, NewLocation.Y);
	if (!bCorrected) { Shown = UpdatedComponent->GetComponentLocation(); ShownMove = Special(); }
	bCorrected = true;
	PrepareCorrection(ClientData, ServerMovementMode);
	Super::OnClientCorrectionReceived(ClientData, TimeStamp, NewLocation, NewVelocity, NewBase, NewBaseBoneName, bHasBase, bBaseRelativePosition, ServerMovementMode, ServerGravityDirection);
}

float FCalyxFeetJudge::Limit(float RealShare, double Now, double Grace)
{
	if (RealShare > Last + 1e-3f) RoseAt = Now;
	else if (RealShare < Last - 1e-3f)
	{
		// The blink between two repeated swings is not a pause, or every swing would bring a new moment of running.
		if (Now - RoseAt > 0.12) { Before = Last; FellAt = Now; }
	}
	Last = RealShare;
	return Now - FellAt <= Grace ? FMath::Max(Before, RealShare) : RealShare;
}

namespace
{
/** The move a client sends, with the class of movement it was made in and the wish to slide. All four bits Unreal keeps free. */
class FCalyxSavedMove : public FSavedMove_Character
{
public:
	using Super = FSavedMove_Character;
	uint8 Feet = 0;
	bool bWishSlide = false;
	float Pace = 550; // the walking speed of that moment, which a sprint changes
	FCalyxMoveEnd End; // neither is ever sent

	virtual void Clear() override { Super::Clear(); Feet = 0; bWishSlide = false; End = FCalyxMoveEnd(); }
	virtual uint8 GetCompressedFlags() const override
	{
		return Super::GetCompressedFlags() | uint8(Feet * FLAG_Custom_0) | uint8(bWishSlide ? FLAG_Custom_3 : 0);
	}
	virtual void PostUpdate(ACharacter* C, EPostUpdateMode Mode) override
	{
		Super::PostUpdate(C, Mode);
		if (const UCalyxMovement* Move = Cast<UCalyxMovement>(C->GetCharacterMovement())) End = Move->MoveEnd();
	}
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
	{
		const FCalyxSavedMove* Next = static_cast<const FCalyxSavedMove*>(NewMove.Get());
		// Two moves are joined by going back and making both again. What a slide counts would then be counted twice.
		if (bWishSlide || Next->bWishSlide || End.Special != ECalyxMove::None) return false;
		return Feet == Next->Feet && Super::CanCombineWith(NewMove, Character, MaxDelta);
	}
	virtual void SetMoveFor(ACharacter* C, float Dt, FVector const& NewAccel, FNetworkPredictionData_Client_Character& Data) override
	{
		Super::SetMoveFor(C, Dt, NewAccel, Data);
		if (const UCalyxMovement* Move = Cast<UCalyxMovement>(C->GetCharacterMovement())) { Feet = uint8(Move->Feet); bWishSlide = Move->bWishSlide; Pace = Move->MaxWalkSpeed; }
	}
	virtual void PrepMoveFor(ACharacter* C) override
	{
		Super::PrepMoveFor(C);
		if (UCalyxMovement* Move = Cast<UCalyxMovement>(C->GetCharacterMovement())) { Move->Feet = ECalMoveClass(Feet); Move->MaxWalkSpeed = Pace; }
	}
};

class FCalyxPredictionData : public FNetworkPredictionData_Client_Character
{
public:
	explicit FCalyxPredictionData(const UCharacterMovementComponent& Movement) : FNetworkPredictionData_Client_Character(Movement) {}
	virtual FSavedMovePtr AllocateNewMove() override { return FSavedMovePtr(new FCalyxSavedMove()); }
};

/** Attacks that open with a step: the spear's thrusts and the maul's swing and smash. */
bool OpensWithStep(ECalAction Action)
{
	return Action == ECalAction::Thrust1 || Action == ECalAction::Thrust2 || Action == ECalAction::Thrust3
		|| Action == ECalAction::MaulSwing || Action == ECalAction::MaulSmash;
}

float StepSec()
{
	const FCalPacing& Rules = CalyxPacing::Get();
	return Rules.MeleeStepCm / FMath::Max(Rules.MeleeStepSpeedCmPerSec, 1.f);
}
}

FNetworkPredictionData_Client* UCalyxMovement::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		UCalyxMovement* Self = const_cast<UCalyxMovement*>(this);
		Self->ClientPredictionData = new FCalyxPredictionData(*this);
	}
	return ClientPredictionData;
}

/** The engine puts place, speed and mode right. The low capsule and the pause before the next slide it does not know about. */
void UCalyxMovement::PrepareCorrection(const FNetworkPredictionData_Client_Character& ClientData, const uint8 ServerMovementMode)
{
	TEnumAsByte<EMovementMode> Mode(MOVE_None), Ground(MOVE_None);
	uint8 Custom = 0;
	UnpackNetworkMovementMode(ServerMovementMode, Mode, Custom, Ground);
	const ECalyxMove Theirs = Mode == MOVE_Custom ? ECalyxMove(Custom) : ECalyxMove::None;
	const FCalyxSavedMove* Acked = static_cast<const FCalyxSavedMove*>(ClientData.LastAckedMove.Get());
	const FCalyxMoveEnd Mine = Acked ? Acked->End : MoveEnd();
	const bool bAgreed = Mine.Special == Theirs;
	Restore = Mine;
	if (!bAgreed) Restore.Vault = FCalyxVault(); // one that only the server made has no path here. She falls, and the next correction brings her over
	Restore.SinceSlide = bAgreed || Mine.Special != ECalyxMove::Slide ? Mine.SinceSlide : 0.f;
	const bool bLow = Theirs == ECalyxMove::Slide || (bAgreed && Mine.bLow);
	if (bLow == IsCrouching()) return;
	if (bLow) Crouch(false); else StandUp();
}

FVector UCalyxMovement::Ahead() const
{
	return CharacterOwner ? FRotator(0, CharacterOwner->GetControlRotation().Yaw, 0).Vector() : FVector::ForwardVector;
}

ECalMoveClass UCalyxMovement::ChooseFeet()
{
	const ACalyxCharacter* Me = Cast<ACalyxCharacter>(CharacterOwner);
	if (!Me || !Me->Combat || Me->IsPracticePilot()) return ECalMoveClass::Free;
	const ECalMoveClass Class = Me->Combat->MoveClass();
	if (Class != ECalMoveClass::Melee) return Class;
	const double Now = GetWorld()->GetTimeSeconds();
	if (StepSerial != Me->LastAttack.Serial)
	{
		StepSerial = Me->LastAttack.Serial;
		// Somebody backing off while they swing means it, and nobody steps into a machine's legs.
		const FVector Forward = Ahead();
		const bool bBackingOff = (GetCurrentAcceleration().GetSafeNormal2D() | Forward) < -0.3;
		const bool bStep = OpensWithStep(Me->Combat->Action()) && IsMovingOnGround() && !bBackingOff && !Me->Combat->IsStepBlocked(Forward);
		StepUntil = bStep ? Now + StepSec() : -1000;
	}
	return Now < StepUntil ? ECalMoveClass::Step : Class;
}

void UCalyxMovement::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	if (CharacterOwner && CharacterOwner->IsLocallyControlled())
	{
		Feet = ChooseFeet();
		if (GetWorld()->GetTimeSeconds() < KeptSlideUntil && CanStartSlide()) PressSlide();
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

float UCalyxMovement::GetMaxSpeed() const
{
	if (IsSliding()) return CalyxSlide::TopSpeed;
	const float Most = Super::GetMaxSpeed();
	return IsMovingOnGround() ? Most * CalyxPacing::MoveShare(Feet) : Most;
}

void UCalyxMovement::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if (IsSliding()) { SlideVelocity(DeltaTime); return; }
	if (Feet != ECalMoveClass::Step || !IsMovingOnGround())
	{
		Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
		return;
	}
	const FVector Step = Ahead() * CalyxPacing::Get().MeleeStepSpeedCmPerSec;
	Velocity = FVector(Step.X, Step.Y, Velocity.Z);
}

void UCalyxMovement::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	const ECalMoveClass Claim = ECalMoveClass((Flags / FSavedMove_Character::FLAG_Custom_0) & 7);
	Feet = Claim;
	bWishSlide = (Flags & FSavedMove_Character::FLAG_Custom_3) != 0;
	const ACalyxCharacter* Me = Cast<ACalyxCharacter>(CharacterOwner);
	if (!Me || !Me->HasAuthority() || !Me->Combat || Me->IsPracticePilot()) return; // a client replaying its own moves

	const ECalMoveClass Real = Me->Combat->MoveClass();
	const APlayerState* State = Me->GetPlayerState();
	const double Ping = State ? State->GetPingInMilliseconds() * 0.001 : 0.;
	const double Grace = FMath::Clamp(Ping + 0.1, 0.1, 0.4), Now = GetWorld()->GetTimeSeconds();
	const float Limit = Judge.Limit(CalyxPacing::MoveShare(Real), Now, Grace);
	if (Claim == ECalMoveClass::Step)
	{
		const float Asked = CalyxPacing::Get().MeleeStepSpeedCmPerSec / FMath::Max(Super::GetMaxSpeed(), 1.f);
		const bool bStepping = Real == ECalMoveClass::Melee && OpensWithStep(Me->Combat->Action()) && Me->Combat->ActionAge() <= StepSec() + Grace;
		if (!bStepping && Asked > Limit + 1e-3f) Feet = Real;
	}
	else if (CalyxPacing::MoveShare(Claim) > Limit + 1e-3f) Feet = Real;
	// The owner drops the slide with the press that starts an attack. This is for one that does not.
	if (Limit < 1.f - 1e-3f) bWishSlide = false;
	if (Me->bSprinting) SprintedAt = Now;
}

// ---------------------------------------------------------------- character

ACalyxCharacter::ACalyxCharacter(const FObjectInitializer& Init)
	: Super(Init.SetDefaultSubobjectClass<UCalyxMovement>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;
	SetNetUpdateFrequency(60.f);
	SetMinNetUpdateFrequency(30.f);
	GetCapsuleComponent()->InitCapsuleSize(38.f, 92.f);
	GetCapsuleComponent()->SetCanEverAffectNavigation(false);
	// Co-op players can converge on the same part without obstructing each other's arrows.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Outfit = CreateDefaultSubobject<USeekerAppearanceComponent>(TEXT("Outfit"));
	WeaverKit = CreateDefaultSubobject<UWeaverKitComponent>(TEXT("WeaverKit"));
	Armory = CreateDefaultSubobject<USeekerArmoryComponent>(TEXT("Armory"));
	Implements = CreateDefaultSubobject<USeekerImplementsComponent>(TEXT("Implements"));
	BattleFx = CreateDefaultSubobject<UCalyxBattleFx>(TEXT("BattleFx"));
	Fitting = CreateDefaultSubobject<UCalyxFittingComponent>(TEXT("Fitting"));
	Profile = CreateDefaultSubobject<UCalyxProfileComponent>(TEXT("Profile"));
	Hunt = CreateDefaultSubobject<UHuntPlayerComponent>(TEXT("Hunt"));
	Support = CreateDefaultSubobject<UCalyxSupportComponent>(TEXT("Support"));
	Combat = CreateDefaultSubobject<UCalyxCombatComponent>(TEXT("Combat"));
	HuntSound = CreateDefaultSubobject<UHuntSoundComponent>(TEXT("HuntSound"));

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Body(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"));
	USkeletalMeshComponent* M = GetMesh();
	M->SetSkeletalMesh(Body.Object);
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetRelativeLocationAndRotation(FVector(0, 0, -94), FRotator(0, -90, 0));
	M->SetAnimInstanceClass(UCalyxTraversalAnimInstance::StaticClass());
	M->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	Boom = CreateDefaultSubobject<USpringArmComponent>(TEXT("Boom"));
	Boom->SetupAttachment(RootComponent);
	Boom->SetRelativeLocation(FVector(0, 0, 55));
	Boom->TargetArmLength = 378.f;
	Boom->SocketOffset = FVector(0, 48, 22);
	Boom->bUsePawnControlRotation = true;
	Boom->bEnableCameraLag = true;
	Boom->CameraLagSpeed = 13.f;
	Boom->CameraLagMaxDistance = 90.f;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Boom, USpringArmComponent::SocketName);
	Camera->SetFieldOfView(82.f);
}

void ACalyxCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACalyxCharacter, Weapon);
	DOREPLIFETIME(ACalyxCharacter, FireField);
	DOREPLIFETIME(ACalyxCharacter, Seat);
	DOREPLIFETIME_CONDITION(ACalyxCharacter, SeenVault, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ACalyxCharacter, bSprinting, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ACalyxCharacter, DodgeSerial, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ACalyxCharacter, bAiming, COND_SkipOwner);
	// Normal combat has a single timestamped action on Combat. Only the old motion probe uses the post.
	if (FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot")))
	{
		DOREPLIFETIME_CONDITION(ACalyxCharacter, LastAttack, COND_SkipOwner);
	}
	else
	{
		DOREPLIFETIME_CONDITION(ACalyxCharacter, LastAttack, COND_Never);
	}
	DOREPLIFETIME_CONDITION(ACalyxCharacter, WishHeading, COND_SkipOwner);
}

UStaticMeshComponent* ACalyxCharacter::AddGear(const TCHAR* MeshName, FName Name)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, Name);
	C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Calyx/Meshes/%s.%s"), MeshName, MeshName)));
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetupAttachment(GetMesh());
	C->RegisterComponent();
	return C;
}

void ACalyxCharacter::AttachInMeshSpace(USceneComponent* Part, FName Bone, const FTransform& MeshSpace)
{
	const FReferenceSkeleton& Ref = GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
	FTransform BoneCS = FTransform::Identity;
	for (int32 I = Ref.FindBoneIndex(Bone); I != INDEX_NONE; I = Ref.GetParentIndex(I)) BoneCS = BoneCS * Ref.GetRefBonePose()[I];
	Part->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, Bone);
	Part->SetRelativeTransform(MeshSpace.GetRelativeTransform(BoneCS));
}

static FTransform Facing(const FVector& At, const FVector& X, const FVector& Z) { return FTransform(FRotationMatrix::MakeFromXZ(X, Z).ToQuat(), At); }

FString ACalyxCharacter::HuntGuestId() const
{
	if (Profile && Profile->Enabled())
	{
		if (!HasAuthority() || !Profile->Playing()) return {};
		return FString::Printf(TEXT("Local/%d"), Profile->LocalSlot());
	}
	if (const ACalyxPlayerState* State = GetPlayerState<ACalyxPlayerState>()) return State->GetGuestId();
	return {};
}

void ACalyxCharacter::BeginPlay()
{
	bPracticePilot = FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot"));
	Super::BeginPlay();
	if (IsNetMode(NM_DedicatedServer)) return;
	Spear = AddGear(TEXT("SM_Spear"), TEXT("Spear"));
	Bow = AddGear(TEXT("SM_Bow"), TEXT("Bow"));
	StringTop = AddGear(TEXT("SM_BowString"), TEXT("StringTop"));
	StringBottom = AddGear(TEXT("SM_BowString"), TEXT("StringBottom"));
	Arrow = AddGear(TEXT("SM_Arrow"), TEXT("Arrow"));
	StringTop->AttachToComponent(Bow, FAttachmentTransformRules::KeepRelativeTransform);
	StringBottom->AttachToComponent(Bow, FAttachmentTransformRules::KeepRelativeTransform);
	// Mesh space: +Y is forward, +X is the character's left.
	AttachInMeshSpace(AddGear(TEXT("SM_Quiver"), TEXT("Quiver")), TEXT("spine_03"), Facing(FVector(-7, -15, 112), FVector(0, -1, 0), FVector(-0.45, 0, 0.9)));
	AttachInMeshSpace(AddGear(TEXT("SM_Satchel"), TEXT("Satchel")), TEXT("pelvis"), Facing(FVector(17, -6, 93), FVector(1, -0.15, 0), FVector(0, 0, 1)));
	Shown = Weapon == ECalyxWeapon::Spear ? ECalyxWeapon::Bow : ECalyxWeapon::Spear; // forces the first placement
}

void ACalyxCharacter::Look(float Yaw, float Pitch)
{
	AddControllerYawInput(Yaw);
	AddControllerPitchInput(Pitch);
}

bool ACalyxCharacter::HasEnteredWorld() const
{
	return !Profile || Profile->AllowsPlay();
}

bool ACalyxCharacter::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
	// A creator sees their own Seeker. Other people only see them once they enter the world.
	if (!HasEnteredWorld() && RealViewer != GetController()) return false;
	return Super::IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation);
}

bool ACalyxCharacter::CanAct() const
{
	return Hunt && !Hunt->IsDefeated() && HasEnteredWorld();
}

bool ACalyxCharacter::IsDodging() const
{
	return GetWorld()->GetTimeSeconds() - DodgeStart < 0.43f;
}

bool ACalyxCharacter::IsEvadingDamage() const
{
	const float Age = GetWorld()->GetTimeSeconds() - DodgeStart;
	return Age >= 0.f && Age < CalyxWeapons::Timing().RollIFrameSec;
}

void ACalyxCharacter::SetSprinting(bool bRequested)
{
	const bool bWant = bRequested && !bAiming && CanAct() && (bPracticePilot || Combat->CanSprint());
	if (bWant == bSprinting) return;
	bSprinting = bWant;
	GetCharacterMovement()->MaxWalkSpeed = bWant ? 735.f : 550.f;
	if (!HasAuthority()) ServerSprint(bWant);
}

void ACalyxCharacter::ServerSprint_Implementation(bool bRequested)
{
	SetSprinting(bRequested);
}

void ACalyxCharacter::Dodge(const FVector& Wish)
{
	KeptDodgeUntil = -100.f;
	if (!bPracticePilot && CanAct() && !IsDodging() && Combat->Action() != ECalAction::None && !Combat->CanDodge())
	{
		// A skill has to land first. Go the moment it has.
		KeptDodge = Wish;
		KeptDodgeUntil = GetWorld()->GetTimeSeconds() + CalyxPacing::Get().KeptPressSec;
		return;
	}
	if (!CanAct() || !GetCharacterMovement()->IsMovingOnGround() ||
		(!bPracticePilot && !Combat->CanDodge()) || GetWorld()->GetTimeSeconds() - DodgeStart < 1.05f) return;
	const FVector Direction = Wish.IsNearlyZero() ? GetActorForwardVector() : Wish.GetSafeNormal2D();
	if (!HasAuthority()) ServerDodge(Direction);
	BeginDodge(Direction);
}

void ACalyxCharacter::ServerDodge_Implementation(FVector_NetQuantizeNormal Direction)
{
	if (!CanAct() || !GetCharacterMovement()->IsMovingOnGround() ||
		(!bPracticePilot && !Combat->CanDodge()) || GetWorld()->GetTimeSeconds() - DodgeStart < 1.f || Direction.ContainsNaN()) return;
	const FVector Heading = Direction.GetSafeNormal2D();
	if (!Heading.IsNearlyZero()) BeginDodge(Heading);
}

bool ACalyxCharacter::CanJumpInternal_Implementation() const
{
	return Super::CanJumpInternal_Implementation() && (bPracticePilot || !Combat || Combat->CanJump());
}

/** The engine asks this first in every move, on the owner's machine, on the server and when moves are made again. */
void ACalyxCharacter::CheckJumpInput(float DeltaTime)
{
	// Every change of movement lets go of the jump key, and standing up is one.
	if (bPressedJump && Move()->IsSliding()) bPressedJump = Move()->RiseFromSlide();
	if (bPressedJump && Move()->StartVault()) { bPressedJump = true; return; } // the server has to hear of the key
	Super::CheckJumpInput(DeltaTime);
}

void ACalyxCharacter::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();
	if (HasAuthority() && !bPracticePilot && Combat) Combat->OnJump();
}

/** Holding the button repeats, so letting go must never be missed: not behind a panel, not while typing. */
void ACalyxCharacter::FollowAttackKey()
{
	if (!bAttackKey) return;
	const ACalyxController* PC = Cast<ACalyxController>(GetController());
	if (!PC || PC->IsSocialOpen() || PC->IsProfileOpen() || PC->IsJobsOpen() || PC->IsDesktopOpen())
	{
		bAttackKey = false;
		Combat->CancelInput();
	}
	else if (!PC->ActionDown(ECalBind::Primary))
	{
		bAttackKey = false;
		Combat->PrimaryReleased();
	}
}

void ACalyxCharacter::BeginDodge(const FVector& Direction)
{
	if (HasAuthority() && !bPracticePilot) Combat->OnDodge();
	Move()->DropSlide();
	DodgeStart = GetWorld()->GetTimeSeconds();
	if (HasAuthority())
	{
		++DodgeSerial;
		FCalyxTelemetry::Event(GetWorld(), TEXT("dodge"), FString::Printf(TEXT("\"who\":\"%s\""), *SeatName()));
	}
	// Use CharacterMovement to sweep the path and reconcile the local prediction.
	TSharedPtr<FRootMotionSource_ConstantForce> Step = MakeShared<FRootMotionSource_ConstantForce>();
	Step->InstanceName = TEXT("HunterSidestep");
	Step->AccumulateMode = ERootMotionAccumulateMode::Override;
	Step->Priority = 400;
	Step->Force = Direction * 780.f;
	Step->Duration = 0.38f;
	Step->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
	Step->FinishVelocityParams.ClampVelocity = 290.f;
	GetCharacterMovement()->ApplyRootMotionSource(Step);
}

void ACalyxCharacter::OnRep_Dodge()
{
	DodgeStart = GetWorld()->GetTimeSeconds();
}

void ACalyxCharacter::SetAiming(bool bInAiming)
{
	if (bAiming == bInAiming) return;
	bAiming = bInAiming;
	UpdateFacing();
	ServerSetAiming(bInAiming);
}

void ACalyxCharacter::ServerSetAiming_Implementation(bool bInAiming) { bAiming = bInAiming; UpdateFacing(); }

void ACalyxCharacter::CommitSwap(ECalyxWeapon NewWeapon)
{
	if (!HasAuthority() || NewWeapon == Weapon) return;
	Weapon = NewWeapon;
	BeginSwapPose();
	FCalyxTelemetry::Event(GetWorld(), TEXT("swap"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":%d"), *SeatName(), (int32)Weapon));
}

void ACalyxCharacter::SwapWeapon()
{
	if (!bPracticePilot) { Combat->RequestSwap(); return; }
	const float Now = GetWorld()->GetTimeSeconds();
	if (!CanAct() || IsDodging() || Now - AttackStart < 0.6f || Now - SwapStart < 0.4f) return;
	Weapon = Weapon == ECalyxWeapon::Spear ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;
	BeginSwapPose();
	ServerSetWeapon(Weapon);
}

void ACalyxCharacter::ServerSetWeapon_Implementation(ECalyxWeapon InWeapon)
{
	if (!bPracticePilot) return;
	const float Now = GetWorld()->GetTimeSeconds();
	if (!CanAct() || IsDodging() || InWeapon > ECalyxWeapon::Bow || Now - LastServerAttack < 0.5f) return;
	Weapon = InWeapon;
	FCalyxTelemetry::Event(GetWorld(), TEXT("swap"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":%d"), *SeatName(), (int32)Weapon));
}

void ACalyxCharacter::OnRep_Weapon()
{
	if (!bPracticePilot || !IsLocallyControlled()) BeginSwapPose();
	FCalyxTelemetry::Event(GetWorld(), TEXT("saw_swap"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":%d"), *SeatName(), (int32)Weapon));
}

void ACalyxCharacter::BeginSwapPose() { SwapStart = GetWorld()->GetTimeSeconds(); }

void ACalyxCharacter::CombatPose(ECalAction Action)
{
	if (Action == ECalAction::None) return;
	++LastAttack.Serial;
	LastAttack.Weapon = CalyxWeapons::WeaponFor(Action);
	BeginAttackPose(LastAttack.Weapon);
	FCalyxTelemetry::Event(GetWorld(), HasAuthority() ? TEXT("attack_accepted") : TEXT("saw_attack"),
		FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":%d,\"action\":%d"), *SeatName(), (int32)LastAttack.Weapon, (int32)Action));
}

void ACalyxCharacter::Attack()
{
	if (!bPracticePilot)
	{
		const ACalyxController* PC = Cast<ACalyxController>(GetController());
		bAttackKey = PC && PC->ActionDown(ECalBind::Primary);
		Move()->DropSlide();
		Combat->PrimaryPressed();
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (!CanAct() || IsDodging() || Now - LastLocalAttack < Cooldown() || Now - SwapStart < 0.4f) return;
	LastLocalAttack = Now;
	if (!HasAuthority()) { ++LastAttack.Serial; LastAttack.Weapon = Weapon; }
	BeginAttackPose(Weapon); // pose only, damage waits for the server
	ServerAttack();
}

void ACalyxCharacter::BeginAttackPose(ECalyxWeapon InWeapon)
{
	AttackStart = GetWorld()->GetTimeSeconds();
	AttackWeapon = InWeapon;
	UpdateFacing();
}

void ACalyxCharacter::OnRep_Attack()
{
	BeginAttackPose(LastAttack.Weapon);
	FCalyxTelemetry::Event(GetWorld(), TEXT("saw_attack"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":%d"), *SeatName(), (int32)LastAttack.Weapon));
}

void ACalyxCharacter::ServerAttack_Implementation()
{
	if (!bPracticePilot) return;
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bReady = CanAct() && !IsDodging() && Now - LastServerAttack >= Cooldown() - 0.06f; // one network jitter's worth of grace
	FCalyxTelemetry::Event(GetWorld(), bReady ? TEXT("attack_accepted") : TEXT("attack_rejected"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":%d"), *SeatName(), (int32)Weapon));
	if (!bReady) return;
	LastServerAttack = Now;
	BeginAttackPose(Weapon);
	++LastAttack.Serial;
	LastAttack.Weapon = Weapon;
	const ECalyxWeapon Used = Weapon;
	GetWorldTimerManager().SetTimer(ImpactTimer, FTimerDelegate::CreateWeakLambda(this, [this, Used] { ServerResolveAttack(Used); }), Used == ECalyxWeapon::Spear ? 0.2f : 0.28f, false);
}

void ACalyxCharacter::ServerResolveAttack(ECalyxWeapon Used)
{
	if (!CanAct() || IsDodging()) return;
	const FRotator Aim = GetControlRotation();
	const FVector Dir = Aim.Vector();
	const FVector Chest = GetActorLocation() + FVector(0, 0, 48);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(CalyxAttack), false, this);
	FHitResult Hit;
	if (Used == ECalyxWeapon::Spear)
	{
		GetWorld()->SweepSingleByChannel(Hit, Chest, Chest + Dir * 235.f, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(28.f), Q);
		if (AScrapHound* Hound = Cast<AScrapHound>(Hit.GetActor()))
		{
			Hound->ServerHit(this, 18, Hound->IsJawHit(Hit));
			return;
		}
		ACalyxPost* Post = Cast<ACalyxPost>(Hit.GetActor());
		FCalyxTelemetry::Event(GetWorld(), TEXT("resolved"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":0,\"hit\":%d"), *SeatName(), Post ? 1 : 0));
		if (Post) Post->ServerHit(18, Dir, this);
		return;
	}
	// The camera looks past the shoulder, so first find what the crosshair covers, then fly the arrow there from the bow.
	const FRotationMatrix AimM(Aim);
	const FVector Eye = GetActorLocation() + FVector(0, 0, 55) + AimM.GetUnitAxis(EAxis::Y) * 48.f + AimM.GetUnitAxis(EAxis::Z) * 22.f;
	FVector Target = Eye + Dir * 6000.f;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Target, ECC_Visibility, Q)) Target = Hit.ImpactPoint;
	const FVector Shaft = (Target - Chest).GetSafeNormal();
	FVector End = Chest + Shaft * 6000.f;
	Hit = FHitResult();
	if (GetWorld()->LineTraceSingleByChannel(Hit, Chest, End, ECC_Visibility, Q)) End = Hit.ImpactPoint;
	const float Flight = FVector::Dist(Chest, End) / 5200.f;
	MulticastArrow(Chest + Shaft * 60.f, End, Flight, ECalAction::Arrow);
	if (AScrapHound* Hound = Cast<AScrapHound>(Hit.GetActor()))
	{
		const bool bJaw = Hound->IsJawHit(Hit);
		const TWeakObjectPtr<AScrapHound> TargetHound(Hound);
		FTimerHandle Arrival;
		GetWorldTimerManager().SetTimer(Arrival, FTimerDelegate::CreateWeakLambda(this, [this, TargetHound, bJaw]()
		{
			if (TargetHound.IsValid()) TargetHound->ServerHit(this, 12, bJaw);
		}), FMath::Max(Flight, 0.01f), false);
		return;
	}
	TWeakObjectPtr<ACalyxPost> Post = Cast<ACalyxPost>(Hit.GetActor());
	FCalyxTelemetry::Event(GetWorld(), TEXT("resolved"), FString::Printf(TEXT("\"who\":\"%s\",\"weapon\":1,\"hit\":%d"), *SeatName(), Post.IsValid() ? 1 : 0));
	if (!Post.IsValid()) return;
	FTimerHandle Land;
	GetWorldTimerManager().SetTimer(Land, FTimerDelegate::CreateWeakLambda(this, [this, Post, Shaft] { if (Post.IsValid()) Post->ServerHit(12, Shaft, this); }), FMath::Max(Flight, 0.01f), false);
}

void ACalyxCharacter::MulticastArrow_Implementation(FVector_NetQuantize Start, FVector_NetQuantize End, float Flight, ECalAction Action)
{
	if (IsNetMode(NM_DedicatedServer)) return;
	if (CalyxWeapons::IsBow(Action))
	{
		ACalyxArrow* A = GetWorld()->SpawnActor<ACalyxArrow>(Start, (End - Start).Rotation());
		if (A) A->Fly(Start, End, Flight);
	}
	BattleFx->Arrow(Action, Start, End, Flight);
}

// ---------------------------------------------------------------- the view during Nell's offer

namespace CalyxTalkView // named, since a unity build shares short names between files
{
constexpr double Fov = 72;             // across a 16:9 screen, a little longer than the 82 of normal play
constexpr double Pitch = -9;
constexpr double FocusUp = 108;        // above their feet
constexpr double Middle = -0.34;       // where the two centre, -1 left edge to 1 right edge. The offer starts at 0.15 or further right
constexpr double Apart = 115;          // how far apart they should look, cm across the view. Less than this and one hides the other
constexpr double Narrowest = 30, Widest = 75; // degrees between the view and the line from one to the other
constexpr double Aways[] = { 360, 300 };
constexpr double Favour = 12;          // degrees. Near a tie, Nell goes on the left. From the camp that keeps the lit forge behind them
constexpr double Probe = 12;           // the boom's own
constexpr double LensRoom = 40;        // nothing solid this near the lens, so no wall or trunk fills the screen
constexpr double Lost = 1500;          // a respawn or a passage. Never fly across the map

/** Scenery only. A friend or a machine walking past must not push the camera about. */
FCollisionResponseParams Scenery()
{
	FCollisionResponseParams Out;
	Out.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
	return Out;
}
}

/** Both people seen along LookYaw. The camera slides sideways instead of turning, so the middle of the two lands at Middle on the lens. */
FCalyxTalkCamera::FShot FCalyxTalkCamera::Frame(const FVector& Mine, double LookYaw, double Away) const
{
	using namespace CalyxTalkView;
	FShot Out;
	Out.Look = FRotator(Pitch, LookYaw, 0);
	Out.Focus = (Mine + Theirs) * 0.5 + FVector(0, 0, FocusUp);
	const FVector Ahead = Out.Look.Vector(), Right = FRotationMatrix(Out.Look).GetUnitAxis(EAxis::Y);
	const FVector Half = (Mine - Theirs) * 0.5;
	const double Across = Half | Right, Deep = Half | Ahead;
	const double MyDepth = FMath::Max(Away + Deep, 120.), TheirDepth = FMath::Max(Away - Deep, 120.);
	const double Lens = FMath::Tan(FMath::DegreesToRadians(Fov * 0.5));
	const double Aside = (Across / MyDepth - Across / TheirDepth - 2 * Middle * Lens) / (1 / MyDepth + 1 / TheirDepth);
	Out.Spot = Out.Focus - Ahead * Away + Right * Aside;
	return Out;
}

/** Room for the camera, and an open line to both heads and both chests. */
bool FCalyxTalkCamera::IsClear(const ACalyxCharacter& Me, const FVector& Mine, double LookYaw, double Away) const
{
	using namespace CalyxTalkView;
	const UWorld* World = Me.GetWorld();
	const FShot Shot = Frame(Mine, LookYaw, Away);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxTalkSight), false, &Me);
	const FCollisionResponseParams Solid = Scenery();
	if (World->SweepTestByChannel(Shot.Focus, Shot.Spot, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(Probe), Params, Solid)) return false;
	// Slim posts and trunks let the camera pass but still hide people. Hanging cloth stops only the camera. So ask for both.
	for (const ECollisionChannel Channel : { ECC_Camera, ECC_Visibility })
	{
		if (World->OverlapBlockingTestByChannel(Shot.Spot, FQuat::Identity, Channel, FCollisionShape::MakeSphere(LensRoom), Params, Solid)) return false;
		for (const FVector& Feet : { Mine, Theirs })
			for (const double Up : { 112., 156. })
				if (World->SweepTestByChannel(Feet + FVector(0, 0, Up), Shot.Spot, FQuat::Identity, Channel, FCollisionShape::MakeSphere(5.f), Params, Solid)) return false;
	}
	return true;
}

/** The clear angle that turns the player's own view least. False leaves that view alone. */
bool FCalyxTalkCamera::Choose(const ACalyxCharacter& Me, const FVector& Mine, double ViewYaw)
{
	using namespace CalyxTalkView;
	const FVector Line = Theirs - Mine;
	const double Gap = Line.Size2D();
	if (Gap < 20) return false;
	const double Along = Line.Rotation().Yaw, Now = FRotator::NormalizeAxis(ViewYaw - Along);
	const double Least = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Min(1., Apart / Gap))), Narrowest, Widest);
	for (const double Away : Aways)
	{
		double Best = UE_BIG_NUMBER;
		for (const double Side : { 1., -1. }) // 1 puts Nell on the left
		{
			// A view that already shows both keeps its angle. Otherwise the smallest turn comes first.
			for (const double Off : { FMath::Clamp(Side * Now, Least, Widest), Least, (Least + Widest) * 0.5, Widest })
			{
				const double Turn = FMath::Abs(FRotator::NormalizeAxis(Side * Off - Now)), Cost = Turn + (Side < 0 ? Favour : 0);
				if (Cost >= Best || !IsClear(Me, Mine, Along + Side * Off, Away)) continue;
				Best = Cost;
				Yaw = FRotator::NormalizeAxis(Along + Side * Off);
				Swing = float(Turn);
				Distance = Away;
			}
		}
		if (Best < UE_BIG_NUMBER) return true;
	}
	return false;
}

void FCalyxTalkCamera::Present(const ACalyxCharacter& Me, float Dt, bool bTalking, bool bHurry, FMinimalViewInfo& View)
{
	using namespace CalyxTalkView;
	const UWorld* World = Me.GetWorld();
	if (!World) return;
	const FVector Mine = Me.GetActorLocation() - FVector(0, 0, Me.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (!bTalking) bHeld = bRefused = false;
	else if (!bHeld && !bRefused)
	{
		if (Blend > 0.f) bHeld = IsClear(Me, Mine, Yaw, Distance); // opened again on the way back: same angle, so nothing jumps
		else
		{
			Theirs = SunreachMechanicStand();
			bHeld = Choose(Me, Mine, View.Rotation.Yaw);
			bRefused = !bHeld;
		}
	}
	if (!bHeld && Blend <= 0.f && Reach >= 1.f) return;

	// A critically damped spring, solved exactly: it starts and ends at rest, turns back without a jerk and ignores the frame rate.
	const float Goal = bHeld ? 1.f : 0.f;
	const float Rate = bHeld ? FMath::GetMappedRangeValueClamped(FVector2f(40.f, 140.f), FVector2f(8.f, 5.5f), Swing) : bHurry ? 22.f : 10.f;
	if (Dt > 0.f)
	{
		const float Off = Blend - Goal, Push = Speed + Rate * Off, Keep = FMath::Exp(-Rate * Dt);
		Blend = FMath::Clamp(Goal + (Off + Push * Dt) * Keep, 0.f, 1.f);
		Speed = (Speed - Rate * Push * Dt) * Keep;
		if (FMath::Abs(Blend - Goal) < 5e-4f && FMath::Abs(Speed) < 0.01f) { Blend = Goal; Speed = 0.f; }
	}

	const FShot Shot = Frame(Mine, Yaw, Distance);
	if (FVector::DistSquared(View.Location, Shot.Focus) > FMath::Square(Lost) || FVector::DistSquared2D(Mine, Theirs) > FMath::Square(Lost))
	{
		Reset();
		return;
	}
	// Both views as an angle and an offset round the same point between the two. The camera then swings about them and never cuts through.
	const FVector From = View.Rotation.UnrotateVector(View.Location - Shot.Focus), To = Shot.Look.UnrotateVector(Shot.Spot - Shot.Focus);
	const FRotator Look = View.Rotation + (Shot.Look - View.Rotation).GetNormalized() * Blend;
	const FVector Spot = Shot.Focus + Look.RotateVector(FMath::Lerp(From, To, double(Blend)));

	// The boom has cleared its own end and Choose the other. This covers the way between, in at once and out gently.
	const FVector Root = FMath::Lerp(Me.Boom->GetComponentLocation(), Shot.Focus, double(Blend));
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxTalkCamera), false, &Me);
	FHitResult Hit;
	const bool bHit = World->SweepSingleByChannel(Hit, Root, Spot, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(Probe), Params, Scenery());
	const float Room = bHit && !Hit.bStartPenetrating ? Hit.Time : 1.f;
	Reach = Room < Reach ? Room : FMath::Lerp(Room, Reach, FMath::Exp(-7.f * Dt));
	View.Location = FMath::Lerp(Root, Spot, double(Reach));
	View.Rotation = Look;
	View.FOV = FMath::Lerp(View.FOV, float(Fov), Blend);
	if (!bHeld && Blend <= 0.f && Room - Reach < 2e-3f) Reset();
}

void ACalyxCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	if (!IsLocallyControlled()) return;
	const ACalyxController* PC = Cast<ACalyxController>(GetController());
	const bool bStaged = (PC && PC->PreviewProfile(OutResult)) || (Fitting && Fitting->PreviewCamera(OutResult));
	if (bStaged) TalkCamera.Reset();
	else
	{
		const bool bTalking = PC && PC->Jobs && PC->Jobs->Current() == ECalJobView::Giver && PC->Jobs->Giver() == ECalJobSite::Mechanic;
		TalkCamera.Present(*this, DeltaTime, bTalking, bAiming || Combat->IsDrawing() || Combat->IsSecondaryCharging(), OutResult);
	}
	ImpactCamera.Present(*this, DeltaTime, bStaged, OutResult);
}

void ACalyxCharacter::UpdateFacing()
{
	const bool bFaceView = bAiming || Combat->IsDrawing() || Combat->IsSecondaryCharging()
		|| Combat->Action() != ECalAction::None || (bPracticePilot && GetWorld()->GetTimeSeconds() - AttackStart < 0.6f)
#if !UE_BUILD_SHIPPING
		|| CalyxTrial::Now.bUp
#endif
		;
	GetCharacterMovement()->bOrientRotationToMovement = !bFaceView;
	GetCharacterMovement()->bUseControllerDesiredRotation = bFaceView;
}

void ACalyxCharacter::Tick(float Dt)
{
	Super::Tick(Dt);
	UpdateFacing();
	if (IsLocallyControlled())
	{
		FollowAttackKey();
		if (GetWorld()->GetTimeSeconds() < KeptDodgeUntil && Combat->CanDodge()) Dodge(KeptDodge);
	}
	const FVector Accel = GetCharacterMovement()->GetCurrentAcceleration();
	if (HasAuthority())
		WishHeading = Accel.SizeSquared2D() < 1.f ? 0 : 1 + FMath::RoundToInt(FRotator::ClampAxis(Accel.Rotation().Yaw) / 360.f * 254.f) % 254;
	if (IsNetMode(NM_DedicatedServer)) return;

	const float Now = GetWorld()->GetTimeSeconds();
	FCalyxPoseInput& P = PoseInput;
	P.MeshToWorld = GetMesh()->GetComponentTransform();
	P.Velocity = GetVelocity();
	P.ActorYaw = GetActorRotation().Yaw;
	if (IsLocallyControlled()) { P.bWish = Accel.SizeSquared2D() > 1.f; if (P.bWish) P.WishYaw = Accel.Rotation().Yaw; }
	else { P.bWish = WishHeading > 0; if (P.bWish) P.WishYaw = (WishHeading - 1) * 360.f / 254.f; }
	const FRotator View = IsLocallyControlled() ? GetControlRotation() : GetBaseAimRotation();
	P.ViewYaw = IsLocallyControlled() ? View.Yaw : P.ActorYaw;
	P.ViewPitch = FRotator::NormalizeAxis(View.Pitch);
	P.Held = Weapon;
	ECalyxWeapon Back = Combat->StowedWeapon();
	// The preview changes only how this Seeker looks on the owner's screen.
	// Match the confirmed active slot even if a draft swaps the two weapons.
	if (IsLocallyControlled() && Profile && Profile->Playing())
	{
		if (const FCalOutfit* Draft = Profile->PreviewForDisplay())
		{
			const bool bSecond = Profile->Worn().Secondary == Weapon;
			P.Held = bSecond ? Draft->Secondary : Draft->Primary;
			Back = bSecond ? Draft->Primary : Draft->Secondary;
		}
	}
	P.DodgeTime = IsDodging() ? Now - DodgeStart : -1.f;
	P.bSprinting = bSprinting;
	P.Move = Move()->Special();
	P.MoveTime = P.Move == ECalyxMove::None ? -1.f : float(GetWorld()->GetTimeSeconds() - Move()->SpecialSince());
	P.bLow = IsCrouched();
	P.Vault = GetLocalRole() == ROLE_SimulatedProxy ? SeenVault : Move()->CurrentVault();
	P.Climb = P.bLow ? Move()->ClimbAlong(GetActorForwardVector(), 45, 45) : 0.f;
	P.AttackTime = Now - AttackStart < 0.9f ? Now - AttackStart : -1.f;
	P.SwapTime = Now - SwapStart < CalyxWeapons::Timing().SwapDurationSec ? Now - SwapStart : -1.f;
	P.Action = Combat->Action();
	P.ActionAge = Combat->ActionAge();
	P.Stowed = Back;
	P.bCharging = Combat->IsSecondaryCharging();
	P.Charge = Combat->SecondaryCharge01();
	const float Lasts = Combat->ActionDuration();
	P.ActionPace = Lasts > 0.f && P.Action != ECalAction::None && P.Action != ECalAction::HealBeam
		? CalyxWeapons::Get(P.Action).DurationSec / Lasts : 1.f;
	P.Guard = FMath::FInterpTo(P.Guard, Combat->GuardRaise01(), Dt, 20.f);
	P.bDrawing = Combat->IsDrawing();
	// The weapon stays up for as long as the attack lasts, and comes down at once when a dodge or a block cuts it short.
	if (!bPracticePilot) P.AttackTime = P.Action != ECalAction::None ? P.ActionAge : -1.f;
	const bool bUp = (bAiming || P.bDrawing || P.bCharging || P.Action != ECalAction::None || (P.AttackTime >= 0 && P.AttackTime < 0.62f)) && P.SwapTime < 0;
	P.Aim = FMath::FInterpTo(P.Aim, bUp ? 1.f : 0.f, Dt, bUp ? 16.f : 9.f);
	const bool bBowAttack = P.AttackTime >= 0 && AttackWeapon == ECalyxWeapon::Bow;
	if (!bPracticePilot)
	{
		const bool bPulling = P.bDrawing || Combat->IsSkillDrawing();
		const float Hold = bPulling ? FMath::Max(0.14f, Combat->Draw01()) : (bAiming && !bBowAttack && Weapon == ECalyxWeapon::Bow ? 0.12f : 0.f);
		P.Draw = FMath::FInterpTo(P.Draw, Hold, Dt, bBowAttack && !bPulling ? 55.f : 24.f);
	}
	else if (bBowAttack && P.AttackTime >= 0.28f && P.AttackTime < 0.5f) P.Draw = 0.f;
	else P.Draw = FMath::FInterpTo(P.Draw, bBowAttack && P.AttackTime < 0.28f ? 1.f : (bUp && Weapon == ECalyxWeapon::Bow ? 0.6f : 0.f), Dt, 14.f);

	if (IsLocallyControlled())
	{
		const bool bZoom = bAiming && (bPracticePilot || Weapon == ECalyxWeapon::Bow);
		Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, bZoom ? 60.f : 82.f, Dt, 11.f));
		Boom->TargetArmLength = FMath::FInterpTo(Boom->TargetArmLength, bZoom ? 235.f : 378.f, Dt, 11.f);
	}
	UpdateGear(Dt);
	BattleFx->Present(Dt, P.Action, P.ActionAge * P.ActionPace, Combat->DomeTimeLeft(), Combat->DomeCenter(), Combat->ShieldTimeLeft());
	FVector Tip;
	const bool bTip = Implements && Implements->GlowPoint(Tip);
	BattleFx->PresentKits(Dt, *this, bTip ? &Tip : nullptr);
	// The shield also opens for the short beats in which the spear kit uses it.
	const bool bShowShield = Combat->IsGuarding() || P.Action == ECalAction::Taunt ||
		P.Action == ECalAction::Lunge || P.Action == ECalAction::Dome
#if !UE_BUILD_SHIPPING
		|| CalyxTrial::Now.bShield
#endif
		;
	Armory->Present(Dt, P.Held != ECalyxWeapon::Spear, bShowShield, Combat->Charge01(),
		Combat->ShieldTimeLeft() / CalyxWeapons::Get(ECalAction::Taunt).ShieldSec, P.SwapTime);
}

void ACalyxCharacter::UpdateGear(float Dt)
{
	if (!Spear || !Bow) return;
	const ECalyxWeapon Held = PoseInput.Held;
	const ECalyxWeapon Back = PoseInput.Stowed;
	// Change the rig when the reaching hand passes the shoulder, including
	// a camp edit that replaces just the weapon on the back.
	if ((!bPlacedGear || Shown != Held || ShownBack != Back)
		&& (!bPlacedGear || PoseInput.SwapTime < 0 || PoseInput.SwapTime > 0.17f))
	{
		const bool bSpear = Held == ECalyxWeapon::Spear || Back == ECalyxWeapon::Spear;
		const bool bCarriesBow = Held == ECalyxWeapon::Bow || Back == ECalyxWeapon::Bow;
		if (Held == ECalyxWeapon::Spear)
		{
			Spear->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, TEXT("ik_hand_r"));
			Spear->SetRelativeTransform(FTransform::Identity);
		}
		else if (bSpear)
			AttachInMeshSpace(Spear, TEXT("spine_05"), Facing(FVector(16, -19, 92), FVector(-0.42, 0, 0.9), FVector(0, -1, 0)));
		if (Held == ECalyxWeapon::Bow)
		{
			Bow->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, TEXT("ik_hand_l"));
			Bow->SetRelativeTransform(FTransform::Identity);
		}
		else if (bCarriesBow)
			AttachInMeshSpace(Bow, TEXT("spine_05"), Facing(FVector(-2, -22, 122), FVector(0, -1, 0), FVector(0.5, 0, 0.86)));

		Spear->SetHiddenInGame(!bSpear);
		Bow->SetHiddenInGame(!bCarriesBow, true);
		Armory->SetCarried(bSpear, bCarriesBow);
		Shown = Held;
		ShownBack = Back;
		bPlacedGear = true;
	}

	const ECalAction Doing = PoseInput.Action;
	const bool bNewKit = Doing != ECalAction::None && CalyxWeapons::WeaponFor(Doing) == Shown
		&& USeekerImplementsComponent::Draws(Shown);
	const float Lands = bNewKit ? CalyxWeapons::Get(Doing).WindupSec / FMath::Max(PoseInput.ActionPace, 0.25f) : 0.f;
	if (bNewKit && PoseInput.ActionAge >= Lands && (LastBlowAge < Lands || LastBlowAge > PoseInput.ActionAge))
		Implements->Strike();
	LastBlowAge = bNewKit ? PoseInput.ActionAge : -1.f;
	const float Charge = Combat->IsOverdriveActive() || Combat->IsChanneling() ? 1.f : PoseInput.Charge;
	Implements->Present(Dt, Shown, ShownBack, Shown == ECalyxWeapon::Bow || ShownBack == ECalyxWeapon::Bow,
		Charge, bNewKit ? 1.f : 0.f);

	// Bow space: +X towards the target, +Z up the limbs. The string meets the drawing hand.
	const bool bBow = Shown == ECalyxWeapon::Bow;
	const float Pull = bBow ? 16.f + 46.f * PoseInput.Draw : 16.f;
	const FVector Nock(-Pull, 0, 0);
	auto Lay = [](UStaticMeshComponent* S, const FVector& A, const FVector& B) { S->SetRelativeTransform(FTransform((B - A).ToOrientationQuat(), A, FVector((B - A).Size(), 1, 1))); };
	const float Bend = bBow ? PoseInput.Draw * 5.f : 0.f;
	Lay(StringTop, FVector(-15.5f - Bend, 0, 66 - Bend * 0.5f), Nock);
	Lay(StringBottom, FVector(-15.5f - Bend, 0, -66 + Bend * 0.5f), Nock);
	const bool bArrow = bBow && PoseInput.Aim > 0.45f && PoseInput.Draw > 0.05f;
	Arrow->SetVisibility(bArrow);
	if (bArrow) { if (Arrow->GetAttachParent() != Bow) Arrow->AttachToComponent(Bow, FAttachmentTransformRules::KeepRelativeTransform); Arrow->SetRelativeLocation(Nock); }
}
