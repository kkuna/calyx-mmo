#include "HuntTelegraph.h"
#include "Calyx.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"

namespace HuntTells
{
constexpr double MarginCm = 30;  // room outside the edge for the dark line round it
constexpr double HighCm = 40;    // room above the floor for the low light on the edge
constexpr float SmallestCm = 5;  // anything less is a mistake in the numbers, not a warning
}

UHuntTelegraph::UHuntTelegraph() { PrimaryComponentTick.bCanEverTick = false; } // the owner calls Show or Hide

bool UHuntTelegraph::Build()
{
	if (Piece) return true;
	AActor* Owner = GetOwner();
	if (bTried || !Owner || !GetWorld()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return false;
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Hunt/Tells/SM_Tell.SM_Tell"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mesh || !Mesh->GetMaterial(0))
	{
		static bool bSaid = false;
		if (!bSaid) UE_LOG(LogCalyx, Warning, TEXT("Ground warnings: nothing to draw under /Game/Hunt/Tells. Run scripts/tells_import.py."));
		bSaid = true;
		return false;
	}
	Piece = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
	Piece->SetMobility(EComponentMobility::Movable);
	Piece->SetStaticMesh(Mesh);
	Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Piece->SetGenerateOverlapEvents(false);
	Piece->SetCanEverAffectNavigation(false);
	Piece->CanCharacterStepUpOn = ECB_No;
	Piece->SetCastShadow(false);
	Piece->SetAffectDistanceFieldLighting(false);
	Piece->bAffectDynamicIndirectLighting = false;
	Piece->SetReceivesDecals(false);
	Piece->SetTranslucentSortPriority(-1); // under the players' own effects
	Piece->SetVisibility(false);
	Piece->RegisterComponent(); // not attached: a warning stays where it was given
	return true;
}

void UHuntTelegraph::Show(const FForm& Form, float Progress)
{
	if (!FMath::IsFinite(Progress) || Form.Origin.ContainsNaN() || !FMath::IsFinite(Form.Yaw) || !FMath::IsFinite(Form.Turn) || !(Form.Reach >= HuntTells::SmallestCm && Form.Reach < 1e5f) || !(Form.Half > 0 && Form.Half < 1e5f)) { Hide(); return; }
	if (!Build()) return;
	if (!bSent || !(Form == Shown))
	{
		const FVector2D Middle = (Form.Low + Form.High) / 2, Half = (Form.High - Form.Low) / 2 + FVector2D(HuntTells::MarginCm);
		const FRotator Facing(0, Form.Yaw, 0);
		Piece->SetWorldTransform(FTransform(Facing, Form.Origin + Facing.RotateVector(FVector(Middle, 0)), FVector(Half / 100, HuntTells::HighCm / 100)));
		// The same pattern on every client, and another one at the next place.
		const double Seed = FMath::Frac(FMath::Abs(Form.Origin.X * 0.0137 + Form.Origin.Y * 0.0219));
		Piece->SetCustomPrimitiveDataVector4(1, FVector4((double)Form.Shape, Seed, Half.X, Half.Y));
		Piece->SetCustomPrimitiveDataVector4(5, FVector4(Middle.X, Middle.Y, Form.Reach, Form.Turn));
		Piece->SetCustomPrimitiveDataFloat(9, Form.Half);
		Shown = Form;
		bSent = true;
	}
	Piece->SetCustomPrimitiveDataFloat(0, FMath::Clamp(Progress, 0.f, 1.f)); // all that is sent from frame to frame
	if (bShown) return;
	bShown = true;
	Piece->SetVisibility(true);
}

void UHuntTelegraph::Hide()
{
	Build();
	if (!bShown) return;
	bShown = false;
	if (Piece) Piece->SetVisibility(false);
}

void UHuntTelegraph::ShowCircle(const FVector& Origin, float RadiusCm, float Progress)
{
	FForm Form;
	Form.Origin = Origin;
	Form.High = FVector2D(RadiusCm);
	Form.Low = -Form.High;
	Form.Reach = Form.Half = RadiusCm;
	Show(Form, Progress);
}

void UHuntTelegraph::ShowShared(const FVector& Origin, float RadiusCm, float Progress)
{
	FForm Form;
	Form.Shape = EShape::Shared;
	Form.Origin = Origin;
	Form.High = FVector2D(RadiusCm);
	Form.Low = -Form.High;
	Form.Reach = Form.Half = RadiusCm;
	Show(Form, Progress);
}

void UHuntTelegraph::ShowLane(const FVector& Origin, float Yaw, float LengthCm, float HalfWidthCm, float Progress)
{
	FForm Form;
	Form.Shape = EShape::Lane;
	Form.Origin = Origin;
	Form.Yaw = Yaw;
	Form.Low = FVector2D(0, -HalfWidthCm);
	Form.High = FVector2D(LengthCm, HalfWidthCm);
	Form.Reach = LengthCm;
	Form.Half = HalfWidthCm;
	Show(Form, Progress);
}

void UHuntTelegraph::ShowSector(const FVector& Origin, float Yaw, float MinYaw, float MaxYaw, float LengthCm, float Progress)
{
	FForm Form;
	Form.Shape = EShape::Sector;
	Form.Origin = Origin;
	Form.Yaw = Yaw;
	Form.Reach = LengthCm;
	Form.Turn = FMath::DegreesToRadians((MinYaw + MaxYaw) / 2);
	Form.Half = FMath::DegreesToRadians(FMath::Min((MaxYaw - MinYaw) / 2, 180.f)); // none or less hides it
	// The box round it: the point, both corners, and wherever the arc crosses an axis.
	const auto Take = [&Form](double Degrees)
	{
		const double A = FMath::DegreesToRadians(Degrees);
		const FVector2D At(FMath::Cos(A) * Form.Reach, FMath::Sin(A) * Form.Reach);
		Form.Low = FVector2D::Min(Form.Low, At);
		Form.High = FVector2D::Max(Form.High, At);
	};
	Take(MinYaw);
	Take(MaxYaw);
	for (double Axis = -360; Axis <= 360; Axis += 90) if (Axis > MinYaw && Axis < MaxYaw) Take(Axis);
	Show(Form, Progress);
}

void UHuntTelegraph::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	if (IsValid(Piece)) Piece->DestroyComponent();
	Piece = nullptr;
	bTried = true;
	bShown = false;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
