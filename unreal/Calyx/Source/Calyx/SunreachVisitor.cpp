// The two people of Sunreach as actors. See people.md.
#include "SunreachVisitor.h"
#include "SunreachMotion.h"
#include "SunreachPeople.h"
#include "SunreachProps.h"
#include "Calyx.h"
#include "CalyxProfileTypes.h"
#include "ReachTraversal.h"
#include "RoadCart.h"
#include "SeekerAppearanceComponent.h"
#include "SunreachCamp.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace SunreachPlace // named, since a unity build shares short names between files
{
constexpr double HalfHeight = 92;
constexpr double SmithSize = 0.97, GuardSize = 1.04;
constexpr double FarShown = 11500, FarHidden = 12500; // about 16 pixels tall at 1080p

/** From the forge's own frame to the ground in the world. Follows SunreachForgePosition(), so the two move together. */
FVector AtForge(const double X, const double Y)
{
	using namespace SunreachMotion;
	const FVector Known = SunreachForgePosition();
	const FVector2D P = FVector2D(Known) + FVector2D(X - ForgeStandX, Y - ForgeStandY).GetRotated(ForgeYaw);
	return FVector(P, ReachTraversal::SurfaceZ(P));
}

/** The top of the horn where the collar hangs, and which way the horn points. */
FVector Horn(FVector& OutAlong)
{
	using namespace SunreachMotion;
	const FVector2D Off = FVector2D(0, HornAlong).GetRotated(AnvilYaw);
	OutAlong = FRotator(HornRise, ForgeYaw + AnvilYaw + 90, 0).Vector();
	FVector P = AtForge(AnvilX + Off.X, AnvilY + Off.Y);
	P.Z = AtForge(AnvilX, AnvilY).Z + HornTop; // the anvil stands on its own ground
	return P;
}
}

FVector SunreachMechanicStand()
{
	return SunreachPlace::AtForge(SunreachMotion::StandX, SunreachMotion::StandY);
}

ASunreachVisitor::ASunreachVisitor(const FObjectInitializer& Init) : Super(Init)
{
	PrimaryActorTick.bCanEverTick = true;
	// Nobody else ever hears of it.
	bReplicates = false;
	SetReplicatingMovement(false);
	bNetLoadOnClient = false;
	SetCanBeDamaged(false);
	AutoPossessAI = EAutoPossessAI::Disabled;
	AIControllerClass = nullptr;
	bUseControllerRotationYaw = false;

	GetCapsuleComponent()->InitCapsuleSize(30.f, float(SunreachPlace::HalfHeight));
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetCapsuleComponent()->SetCollisionResponseToAllChannels(ECR_Ignore);
	GetCapsuleComponent()->SetGenerateOverlapEvents(false);
	GetCapsuleComponent()->SetCanEverAffectNavigation(false);

	UCharacterMovementComponent* Legs = GetCharacterMovement(); // only holds the velocity, for hems and streamers
	Legs->PrimaryComponentTick.bStartWithTickEnabled = false;
	Legs->SetAutoActivate(false);
	Legs->bAutoUpdateTickRegistration = false; // it would switch its tick back on
	Legs->bRunPhysicsWithNoController = false;
	Legs->DefaultLandMovementMode = MOVE_None;
	Legs->GravityScale = 0;

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Body(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"));
	USkeletalMeshComponent* M = GetMesh();
	M->SetSkeletalMesh(Body.Object);
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetGenerateOverlapEvents(false);
	M->SetCanEverAffectNavigation(false);
	M->SetRelativeLocationAndRotation(FVector(0, 0, -SunreachPlace::HalfHeight), FRotator(0, -90, 0));
	M->SetAnimInstanceClass(USunreachAnimInstance::StaticClass());
	Outfit = CreateDefaultSubobject<USeekerAppearanceComponent>(TEXT("Outfit"));
}

void ASunreachVisitor::Become(bool bInSmith, URoadCartComponent* InCart)
{
	Told.bSmith = bInSmith;
	EscortCart = InCart;
}

void ASunreachVisitor::BeginPlay()
{
	using namespace SunreachMotion;
	SetActorEnableCollision(false);
	if (URoadCartComponent* Cart = EscortCart.Get()) AddTickPrerequisiteComponent(Cart);
	GetMesh()->AddTickPrerequisiteActor(this); // posed after it has been moved
	GetMesh()->SetRelativeScale3D(FVector(Told.bSmith ? SunreachPlace::SmithSize : SunreachPlace::GuardSize));
	if (Told.bSmith)
	{
		Feet = SunreachMechanicStand();
		FVector Along;
		Told.Work = SunreachPlace::Horn(Along);
		CollarAxis = FRotationMatrix::MakeFromZX(Along, FVector::UpVector).ToQuat(); // the collar is turned round its own Z
		CollarAt = Told.Work - FVector(0, 0, CollarIn);
		Told.Work.Z += CollarOut - CollarIn; // the hammer meets the metal, not the horn
	}
	Dress(); // before Super, so that the outfit comes up with the right person at once
	Super::BeginPlay();
	Colour();

	if (Told.bSmith)
	{
		Hang(SunreachProps::Hammer(this), TEXT("ik_hand_r"), true);
		Hang(SunreachProps::Tongs(this), TEXT("ik_hand_l"), true);
		Hang(SunreachProps::ToolBelt(this, Into(TEXT("pelvis"))), TEXT("pelvis"), false);
		Hang(SunreachProps::ApronLeaf(this, true, Into(TEXT("thigh_l"))), TEXT("thigh_l"), false);
		Hang(SunreachProps::ApronLeaf(this, false, Into(TEXT("thigh_r"))), TEXT("thigh_r"), false);
		if (UStaticMesh* Ring = SunreachProps::Collar(this))
		{
			Collar = Hang(Ring, NAME_None, true);
			Collar->SetUsingAbsoluteLocation(true);
			Collar->SetUsingAbsoluteRotation(true);
			Collar->SetUsingAbsoluteScale(true);
			Collar->SetWorldLocationAndRotation(CollarAt, CollarAxis);
		}
	}
	else
	{
		Hang(SunreachProps::Staff(this), TEXT("ik_hand_r"), true);
		Hang(SunreachProps::SignalHorn(this, Into(TEXT("pelvis"))), TEXT("pelvis"), false);
		Hang(SunreachProps::Bedroll(this, Into(TEXT("spine_03"))), TEXT("spine_03"), false);
	}
	Tick(0); // in place before the first frame is drawn
}

/** Both wear what a Seeker can, chosen so that nobody mistakes one for the other at thirty metres. */
void ASunreachVisitor::Dress()
{
	FCalOutfit Wear;
	Wear.bActive = true;
	FCalLook& L = Wear.Look;
	if (Told.bSmith)
	{
		// Broad, grey cropped hair under a tipped-up smith's mask, heavy cuffs.
		L.Build = 2; L.Face = 2; L.Tone = 1; L.Style = 1; L.Hair = 8; L.Iris = 5; L.Freckles = 0; L.Mark = 4; L.Pigment = 0; L.Dye = 4;
		Wear.Head = 2;
		Wear.Gloves = 2;
	}
	else
	{
		// Tall and narrow in a long indigo coat, bare-headed, dark hair tied back in a puff, bone strokes on the cheeks.
		L.Build = 0; L.Face = 1; L.Tone = 5; L.Style = 2; L.Hair = 0; L.Iris = 2; L.Freckles = 0; L.Mark = 3; L.Pigment = 0; L.Dye = 1;
		Wear.Chest = 1;
		Wear.Legs = 1;
	}
	Told.Build = L.Build;
	Outfit->ApplyProfile(Wear);
}

void ASunreachVisitor::Colour()
{
	if (!Told.bSmith) return;
	TInlineComponentArray<USkeletalMeshComponent*> Parts(this);
	for (USkeletalMeshComponent* Part : Parts)
	{
		const FString Name = Part->GetName();
		if (Name == TEXT("SeekerDrape")) Part->SetVisibility(false); // no cape near a fire
		if (!Name.StartsWith(TEXT("KinHead"))) continue;
		// These belong to this head alone. A saved look has no beard to choose.
		if (UMaterialInstanceDynamic* Skin = Part->CreateDynamicMaterialInstance(0)) Skin->SetScalarParameterValue(TEXT("Beard"), 0.95f);
	}
}

/** From the standing body to one of its bones. */
FTransform ASunreachVisitor::Into(const FName Bone) const
{
	const FReferenceSkeleton& Ref = GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
	FTransform At = FTransform::Identity;
	for (int32 I = Ref.FindBoneIndex(Bone); I != INDEX_NONE; I = Ref.GetParentIndex(I)) At = At * Ref.GetRefBonePose()[I];
	return At.Inverse();
}

/** In a hand, or worn. Either way the mesh is already in the space of its bone. */
UStaticMeshComponent* ASunreachVisitor::Hang(UStaticMesh* Shape, const FName Bone, const bool bInHand)
{
	if (!Shape) return nullptr;
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	C->SetStaticMesh(Shape);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetAffectDistanceFieldLighting(false); // small and always moving
	C->SetBoundsScale(1.2f);
	if (!bInHand) C->SetCullDistance(6000.f);
	C->SetupAttachment(GetMesh(), Bone);
	C->RegisterComponent();
	return C;
}

/** The server's clock. Small corrections become a slightly faster or slower minute, as with the Reedbinder. */
void ASunreachVisitor::KeepTime(const float Dt)
{
	// The escort keeps step with the drawn cart even as the client corrects its clock.
	if (const URoadCartComponent* Cart = EscortCart.Get(); Cart && Cart->ShownSeconds() >= 0)
	{
		Told.Clock = Cart->ShownSeconds();
		return;
	}
	const AGameStateBase* State = GetWorld()->GetGameState();
	const double Server = State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds(), Off = Server - (Told.Clock + Dt);
	if (Told.Clock <= 0 || FMath::Abs(Off) > 0.75) Told.Clock = Server;
	else Told.Clock += Dt + FMath::Clamp(Off * 2 * Dt, -0.5 * Dt, 0.5 * Dt);
}

bool ASunreachVisitor::InRange()
{
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (!Viewer || !Viewer->PlayerCameraManager) return bShown;
	const double Far = FVector::Dist(Viewer->PlayerCameraManager->GetCameraLocation(), GetActorLocation());
	const bool bShow = Far < (bShown ? SunreachPlace::FarHidden : SunreachPlace::FarShown);
	if (bShow != bShown)
	{
		bShown = bShow;
		SetActorHiddenInGame(!bShow);
		GetMesh()->SetComponentTickEnabled(bShow); // everything worn copies these bones
	}
	return bShown;
}

bool ASunreachVisitor::Notice(const double Range, const double Widest, float& OutYaw) const
{
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	const APawn* Near = Viewer ? Viewer->GetPawn() : nullptr;
	if (!Near || Near->IsHidden()) return false;
	const FVector To = Near->GetActorLocation() - GetActorLocation();
	if (To.SizeSquared2D() > Range * Range || To.SizeSquared2D() < 900. || FMath::Abs(To.Z) > 250) return false;
	const double Yaw = FRotator::NormalizeAxis(To.Rotation().Yaw - GetActorRotation().Yaw);
	if (FMath::Abs(Yaw) > Widest) return false;
	OutYaw = float(Yaw);
	return true;
}

void ASunreachVisitor::Tick(const float Dt)
{
	Super::Tick(Dt);
	KeepTime(Dt);
	Step = FMath::Min(Dt, 0.1f);
	if (Told.bSmith) Work();
	else Patrol();
	InRange();
}

void ASunreachVisitor::Work()
{
	using namespace SunreachMotion;
	const FSmith Now = SmithAt(Told.Clock);
	const double Bench = (Told.Work - Feet).Rotation().Yaw;
	const FVector Arrival = SunreachCampSpawn(0).GetLocation();
	const double Camp = FRotator::NormalizeAxis((Arrival - Feet).Rotation().Yaw - Bench);
	Told.Yaw = float(FRotator::NormalizeAxis(Bench + FMath::Clamp(Camp, -18., 18.) * Now.Facing)); // the feet stay, the body turns over them
	SetActorLocationAndRotation(Feet + FVector(0, 0, SunreachPlace::HalfHeight), FRotator(0, Told.Yaw, 0));

	// Out to where travellers arrive, or to whoever has come up to the anvil.
	float At = float(FRotator::NormalizeAxis(Bench + Camp - Told.Yaw) + 9 * FMath::Sin(Told.Clock * 0.9));
	Notice(520., 95., At);
	Told.LookYaw = Step > 0 ? FMath::FInterpTo(Told.LookYaw, At, Step, 4.f) : At;
	if (Collar) Collar->SetWorldRotation(CollarAxis * FQuat(FVector::UpVector, FMath::DegreesToRadians(Now.Collar)));
}

void ASunreachVisitor::Patrol()
{
	using namespace SunreachMotion;
	// The same timetable as the cart. Speed comes from the timetable too, so the stride never sees a frame's jitter.
	constexpr double Half = 0.05;
	const FRoadCartPose Now = SampleRoadCart(Told.Clock), Was = SampleRoadCart(Told.Clock - Half), Next = SampleRoadCart(Told.Clock + Half), Soon = SampleRoadCart(Told.Clock + 0.3);
	FVector Velocity = (Next.Escort.GetLocation() - Was.Escort.GetLocation()) / (2 * Half);
	if (Velocity.SizeSquared() > FMath::Square(450.)) Velocity = FVector::ZeroVector; // the round began again somewhere else
	Feet = Now.Escort.GetLocation();
	Told.Yaw = float(Now.Escort.Rotator().Yaw);
	Told.Velocity = Velocity;
	// About to stop is the moment to let the feet settle one after the other.
	Told.bGo = Velocity.Size2D() > 14 && FVector::Dist2D(Soon.Escort.GetLocation(), Now.Escort.GetLocation()) > 4.5;
	SetActorLocationAndRotation(Feet + FVector(0, 0, SunreachPlace::HalfHeight), FRotator(0, Told.Yaw, 0));
	GetCharacterMovement()->Velocity = Velocity;

	// Eyes on the verge, on the load now and then, and on somebody who walks up.
	const FVector Load = Now.Cart.GetLocation() - Feet;
	const double ToLoad = FMath::Clamp(FRotator::NormalizeAxis(Load.Rotation().Yaw - Told.Yaw), -85., 85.);
	const double Look = FMath::Lerp(Scan(Told.Clock), ToLoad, Glance(Told.Clock));
	float At = RegardYaw;
	const bool bSomebody = Notice(430., 78., At);
	RegardYaw = At;
	Regard = FMath::FInterpTo(Regard, bSomebody ? 1.f : 0.f, Step, 4.f);
	Told.LookYaw = float(FMath::Lerp(Look, (double)RegardYaw, (double)Regard));
}
