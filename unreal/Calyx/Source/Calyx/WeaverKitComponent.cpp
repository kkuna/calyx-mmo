#include "WeaverKitComponent.h"
#include "Calyx.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "UObject/ConstructorHelpers.h"

static const TCHAR* ReedCrownPath = TEXT("/Game/Hunt/Fitting/SKM_ReedCrown.SKM_ReedCrown");
static const TCHAR* SpoolGuardsPath = TEXT("/Game/Hunt/Fitting/SKM_SpoolGuards.SKM_SpoolGuards");

UWeaverKitComponent::UWeaverKitComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // only a worn crown needs it
	// Hard references, so a packaged build carries the meshes.
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> CrownAsset(ReedCrownPath, LOAD_Quiet | LOAD_NoWarn);
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> GuardsAsset(SpoolGuardsPath, LOAD_Quiet | LOAD_NoWarn);
	CrownMesh = CrownAsset.Get();
	GuardsMesh = GuardsAsset.Get();
}

void UWeaverKitComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner() || IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return;
	// A character wears the kit on its own mesh, which keeps posing even while the Seeker hides it. A model stand may be any actor with one.
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	Driver = Character ? Character->GetMesh() : GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
	// A follower has no pose of its own to copy, so take the mesh it follows.
	if (USkeletalMeshComponent* Leader = Driver ? Cast<USkeletalMeshComponent>(Driver->LeaderPoseComponent.Get()) : nullptr) Driver = Leader;
	Refresh();
}

void UWeaverKitComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	SetComponentTickEnabled(false);
	if (Crown) Crown->DestroyComponent();
	if (Guards) Guards->DestroyComponent();
	Crown = Guards = Driver = nullptr;
	Reeds = nullptr;
	Super::EndPlay(Reason);
}

void UWeaverKitComponent::SetFitting(bool bCrown, bool bGuards)
{
	if (bCrownWorn == bCrown && bGuardsWorn == bGuards) return;
	bCrownWorn = bCrown;
	bGuardsWorn = bGuards;
	Refresh();
}

void UWeaverKitComponent::Refresh()
{
	if (!Driver) return; // BeginPlay calls this again once there is a body to wear the kit
	const bool bHadCrown = Crown != nullptr;
	Fit(Crown, CrownMesh, ReedCrownPath, TEXT("WeaverCrown"), bCrownWorn);
	Fit(Guards, GuardsMesh, SpoolGuardsPath, TEXT("WeaverGuards"), bGuardsWorn);
	if (bHadCrown != (Crown != nullptr))
	{
		Reeds = Crown ? Crown->CreateDynamicMaterialInstance(0) : nullptr;
		Swing = SwingSpeed = FVector::ZeroVector;
		SetComponentTickEnabled(Reeds != nullptr);
	}
}

void UWeaverKitComponent::Fit(TObjectPtr<USkeletalMeshComponent>& Piece, TObjectPtr<USkeletalMesh>& Mesh, const TCHAR* Path, const TCHAR* Name, bool bWorn)
{
	if (bWorn == (Piece != nullptr)) return;
	if (!bWorn)
	{
		Piece->DestroyComponent();
		Piece = nullptr;
		return;
	}
	// Assets imported after this editor session started are missing from the class defaults.
	if (!Mesh) Mesh = LoadObject<USkeletalMesh>(nullptr, Path, nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Mesh)
	{
		UE_LOG(LogCalyx, Warning, TEXT("%s is missing. Run scripts/fitting_import.py. The Seeker goes without it."), Path);
		return;
	}
	// A removed piece keeps its name until it is collected, so each new one takes a fresh name.
	Piece = NewObject<USkeletalMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), USkeletalMeshComponent::StaticClass(), FName(Name)), RF_Transient);
	Piece->SetSkeletalMeshAsset(Mesh);
	Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Piece->SetGenerateOverlapEvents(false);
	Piece->SetCanEverAffectNavigation(false);
	Piece->bIgnoreLeaderPoseComponentLOD = true; // the driver may be pinned to its best level, this piece drops detail with distance
	Piece->SetBoundsScale(1.25f); // the crown stands above the body that gives these bounds
	Piece->SetupAttachment(Driver);
	Piece->RegisterComponent();
	Piece->SetLeaderPoseComponent(Driver);
}

void UWeaverKitComponent::TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function)
{
	Super::TickComponent(Dt, Type, Function);
	if (!Crown || !Reeds) return;
	if (!Crown->WasRecentlyRendered(0.5f)) { Swing = SwingSpeed = FVector::ZeroVector; return; }

	// Streamers trail the run on a damped spring, reed tips by a third as much. The woven band stays still.
	const FVector Ahead = GetOwner()->GetActorForwardVector();
	FVector Goal = (-0.0032f * GetOwner()->GetVelocity()).GetClampedToMaxSize(2.f);
	Goal.Z = FMath::Clamp(Goal.Z, -0.3f, 0.8f) + 0.15f * Goal.Size2D();
	Goal -= Ahead * FMath::Max(0.f, float(Goal | Ahead) - 0.3f); // backing away must not push them through her neck
	const float Step = FMath::Min(Dt, 1.f / 30.f);
	SwingSpeed += ((Goal - Swing) * 80.f - SwingSpeed * 9.f) * Step;
	Swing = (Swing + SwingSpeed * Step).GetClampedToMaxSize(2.4f);
	Reeds->SetVectorParameterValue(TEXT("Swing"), FLinearColor(Swing));
}
