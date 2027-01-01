#include "CalyxFitting.h"
#include "CalyxCharacter.h"
#include "CalyxWorld.h"
#include "CalyxPreferences.h"
#include "CalyxProfileComponent.h"
#include "CalyxCombatComponent.h"
#include "WeaverKitComponent.h"
#include "WeaverWorkshop.h"
#include "Camera/CameraTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Net/UnrealNetwork.h"

UCalyxFittingComponent::UCalyxFittingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCalyxFittingComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCalyxFittingComponent, Worn);
}

void UCalyxFittingComponent::BeginPlay()
{
	Super::BeginPlay();
	Apply();
}

void UCalyxFittingComponent::EndPlay(const EEndPlayReason::Type Why)
{
	if (bPreview) Close(false);
	Super::EndPlay(Why);
}

bool UCalyxFittingComponent::InRange() const
{
	const ACalyxCharacter* C = Cast<ACalyxCharacter>(GetOwner());
	if (!C || !C->CanAct() || C->IsDodging() || !C->GetCharacterMovement()->IsMovingOnGround()) return false;
	const FVector Offset = C->GetActorLocation() - WeaverLoomPosition();
	const double Feet = Offset.Z - C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return FMath::Abs(Feet) <= 42.0 && Offset.SizeSquared2D() < 170.0 * 170.0;
}

void UCalyxFittingComponent::Apply() const
{
	if (UWeaverKitComponent* Kit = GetOwner()->FindComponentByClass<UWeaverKitComponent>())
		Kit->SetFitting(ShowsCrown(), ShowsGuards());
}

bool UCalyxFittingComponent::Open()
{
	ACalyxCharacter* C = Cast<ACalyxCharacter>(GetOwner());
	if (!C || !C->IsLocallyControlled() || bPreview || bPending || !InRange()) return false;
	C->SetSprinting(false);
	C->SetAiming(false);
	C->StopJumping();
	C->Combat->CancelInput();
	Draft = Worn;
	MeshRest = C->GetMesh()->GetRelativeRotation();
	Yaw = 12.f;
	View = 0;
	bPreview = true;
	TurnPreview();
	Apply();
	return true;
}

void UCalyxFittingComponent::Toggle(uint8 Piece)
{
	if (!bPreview || bPending || (Piece != Crown && Piece != Guards)) return;
	Draft ^= Piece;
	Apply();
}

void UCalyxFittingComponent::TurnPreview() const
{
	// Only the local visual rig turns. Collision, server facing and the other players' poses stay fixed.
	if (ACalyxCharacter* C = Cast<ACalyxCharacter>(GetOwner()))
		C->GetMesh()->SetRelativeRotation(MeshRest + FRotator(0, 90.0 - C->GetActorRotation().Yaw + Yaw, 0));
}

bool UCalyxFittingComponent::PreviewCamera(FMinimalViewInfo& Camera) const
{
	if (!bPreview) return false;
	const ACalyxCharacter* C = CastChecked<ACalyxCharacter>(GetOwner());
	const FVector Feet = C->GetActorLocation() - FVector(0, 0, C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	// Look up the open stair aisle. Turning the local model keeps the camera clear of the canopy and posts.
	const double Height = View == 1 ? 159.0 : View == 2 ? 103.0 : 94.0;
	const double Distance = View == 1 ? 101.0 : View == 2 ? 176.0 : 339.0;
	const FVector Focus = Feet + FVector(0, 0, Height);
	Camera.Location = Focus + FVector(0, Distance, View == 0 ? 30.0 : 6.0);
	Camera.Rotation = (Focus - Camera.Location).Rotation();
	Camera.FOV = View == 1 ? 49.f : 59.f;
	Camera.bConstrainAspectRatio = false;
	return true;
}

bool UCalyxFittingComponent::HandleInput(APlayerController& PC, float Dt)
{
	auto Hit = [&PC](const FKey Key) { return PC.WasInputKeyJustPressed(Key); };
	const ACalyxController* Controller = Cast<ACalyxController>(&PC);
	const bool bToggle = Controller ? Controller->ActionPressed(ECalBind::Character) : Hit(EKeys::C);
	if (!bPreview) return !PC.bShowMouseCursor && bToggle && Open();
	if (bPending) return true;
	if (!InRange() || Hit(EKeys::Escape) || Hit(EKeys::Tab) || bToggle)
	{
		Close(false);
		return true;
	}
	if (Hit(EKeys::One)) Toggle(Crown);
	if (Hit(EKeys::Two)) Toggle(Guards);
	if (Hit(EKeys::V)) View = (View + 1) % 3;
	float Dx = 0.f, Dy = 0.f;
	PC.GetInputMouseDelta(Dx, Dy);
	const int32 Direction = int32(PC.IsInputKeyDown(EKeys::D)) - int32(PC.IsInputKeyDown(EKeys::A));
	Yaw = FRotator::NormalizeAxis(Yaw + Dx * 0.33f + Direction * 110.f * Dt);
	TurnPreview();
	if (Hit(EKeys::Enter)) Close(true);
	return true;
}

void UCalyxFittingComponent::Close(bool bCommit)
{
	if (!bPreview) return;
	if (bCommit && InRange() && Draft != Worn)
	{
		if (!bPending)
		{
			bPending = true;
			ServerWear(Draft);
		}
		return;
	}
	bPreview = false;
	if (ACalyxCharacter* C = Cast<ACalyxCharacter>(GetOwner()))
		if (USkeletalMeshComponent* Mesh = C->GetMesh()) Mesh->SetRelativeRotation(MeshRest);
	Apply();
}

void UCalyxFittingComponent::ServerWear_Implementation(uint8 Pieces)
{
	const ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	if (Player && Player->Profile && Player->Profile->Enabled()) return;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Pieces <= (Crown | Guards) && Now >= LastChange + 0.2 && InRange())
	{
		LastChange = Now;
		Worn = Pieces;
		OnRep_Worn();
		GetOwner()->ForceNetUpdate();
	}
	ClientFitted(Worn);
}

void UCalyxFittingComponent::ClientFitted_Implementation(uint8 Confirmed)
{
	Worn = Confirmed;
	bPending = false;
	if (bPreview) Close(false);
	else Apply();
}

void UCalyxFittingComponent::OnRep_Worn()
{
	if (!bPreview) Apply();
}

void UCalyxFittingComponent::ResetForTrail()
{
	if (!GetOwner()->HasAuthority()) return;
	Worn = 0;
	OnRep_Worn();
	GetOwner()->ForceNetUpdate();
}
