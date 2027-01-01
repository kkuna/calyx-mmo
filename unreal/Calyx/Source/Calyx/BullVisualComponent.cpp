// The Alpha Bellow-Bull's body. See design/bull.md, assets/bull and scripts/bull_build.py, bull_import.py and bull_check.py.
#include "BullVisualComponent.h"
#include "Calyx.h"
#include "Algo/Sort.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace BullBody
{
const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector(0.001));

FVector Ue(const Bull::V3& V) { return FVector(V.X, V.Y, V.Z); }
Bull::V3 Plain(const FVector& V) { return { V.X, V.Y, V.Z }; }
FTransform Ue(const Bull::Frame& F)
{
	FTransform Out(FMatrix(Ue(F.X), Ue(F.Y), Ue(F.Z), Ue(F.P)));
	Out.NormalizeRotation();
	return Out;
}
Bull::Frame Plain(const FTransform& T)
{
	Bull::Frame F;
	F.X = Plain(T.GetUnitAxis(EAxis::X)); F.Y = Plain(T.GetUnitAxis(EAxis::Y)); F.Z = Plain(T.GetUnitAxis(EAxis::Z)); F.P = Plain(T.GetLocation());
	return F;
}
template<typename T> T* Find(const TCHAR* Name) { return LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Bull/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet); }
void Dress(UPrimitiveComponent* C, bool bShadow)
{
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->CanCharacterStepUpOn = ECB_No;
	C->SetCastShadow(bShadow);
}
}

UBullVisualComponent::UBullVisualComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UBullVisualComponent::Build()
{
	using namespace BullBody;
	if (Animal) return true;
	AActor* Owner = GetOwner();
	if (bTried || !Owner || !Owner->GetRootComponent() || !GetWorld() || !IsRegistered()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return false;

	USkeletalMesh* Mesh = Find<USkeletalMesh>(TEXT("SKM_Bull"));
	if (!Mesh)
	{
		UE_LOG(LogCalyx, Warning, TEXT("Bull: not shown. SKM_Bull is missing: run scripts/bull_import.py."));
		return false;
	}
	const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
	const TArray<FTransform>& Rest = Bones.GetRefBonePose();
	Bull::FRig Neutral;
	Neutral.Rest();
	for (int32 I = 0; I < Bull::NumBones; ++I)
	{
		BoneOf[I] = Bones.FindBoneIndex(*FString::Printf(TEXT("bu%02d"), I));
		if (BoneOf[I] == INDEX_NONE || Bones.GetParentIndex(BoneOf[I]) != 0)
		{
			UE_LOG(LogCalyx, Warning, TEXT("Bull: SKM_Bull has no bone bu%02d under its root. Run bull_build.py and bull_import.py again."), I);
			return false;
		}
		RestOf[I] = Rest[BoneOf[I]] * Rest[0];
		Undo[I] = Neutral.Bones[I].Inverse();
	}
	RootRest = Rest[0];

	USceneComponent* Root = Owner->GetRootComponent();
	Animal = NewObject<UPoseableMeshComponent>(Owner, NAME_None, RF_Transient);
	Animal->SetSkinnedAssetAndUpdate(Mesh);
	Animal->SetupAttachment(Root);
	Animal->SetRelativeLocation(FVector(0, 0, -PivotHeight));
	Dress(Animal, true);
	Animal->SetBoundsScale(1.6f); // a valve that comes off lands beside the animal and is part of the same mesh
	Animal->RegisterComponent();
	Paint = Animal->CreateDynamicMaterialInstance(0);

	const auto Instanced = [&](const TCHAR* Name, int32 Count, int32 Floats, TArray<FTransform>& At) -> UInstancedStaticMeshComponent*
	{
		UStaticMesh* Piece = Find<UStaticMesh>(Name);
		At.Init(Hidden, Count);
		if (!Piece) return nullptr;
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		C->SetStaticMesh(Piece);
		C->SetUsingAbsoluteLocation(true); C->SetUsingAbsoluteRotation(true); C->SetUsingAbsoluteScale(true);
		C->SetupAttachment(Root);
		Dress(C, false);
		C->SetAffectDistanceFieldLighting(false);
		C->SetNumCustomDataFloats(Floats);
		C->RegisterComponent();
		C->AddInstances(At, false, true);
		C->SetVisibility(false);
		return C;
	};
	Sparks = Instanced(TEXT("SM_BullSpark"), Bull::FMotion::NumSparks, 0, SparkAt);
	Puffs = Instanced(TEXT("SM_BullPuff"), Bull::FMotion::NumPuffs, 4, PuffAt);

	Glow = NewObject<UPointLightComponent>(Owner, NAME_None, RF_Transient);
	Glow->SetupAttachment(Animal);
	Glow->SetMobility(EComponentMobility::Movable);
	Glow->SetCastShadows(false);
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetAttenuationRadius(650.f);
	Glow->SetLightColor(FLinearColor(1.f, 0.34f, 0.07f));
	Glow->RegisterComponent();
	return true;
}

double UBullVisualComponent::Ground(void* Component, double X, double Y)
{
	const UBullVisualComponent* Me = static_cast<const UBullVisualComponent*>(Component);
	const AActor* Owner = Me ? Me->GetOwner() : nullptr;
	if (!Owner || !Me->GetWorld()) return 0;
	const FVector At = Owner->GetActorTransform().TransformPositionNoScale(FVector(X, Y, -Me->PivotHeight));
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(BullHoof), false, Owner);
	// By object type: a trace on the channel would also stop at players, whose capsules block it.
	return Me->GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 110), At - FVector(0, 0, 130), FCollisionObjectQueryParams(ECC_WorldStatic), Query) ? Hit.ImpactPoint.Z - At.Z : 0;
}

void UBullVisualComponent::Present(float Dt, const Bull::FInput& In)
{
	using namespace BullBody;
	if (!Build()) return;
	// Runs on its own smooth clock, which leans towards the server's. A jump means this machine has just arrived.
	const double Off = In.Time - (Clock + Dt);
	if (Clock < 0 || FMath::Abs(Off) > 1) Clock = In.Time; else Clock += Dt + FMath::Clamp(Off * Dt, -0.3 * Dt, 0.3 * Dt);
	Bull::FInput Mine = In;
	Mine.Time = Clock;
	FTransform Where = GetOwner()->GetActorTransform();
	Where.SetLocation(Where.TransformPositionNoScale(FVector(0, 0, -PivotHeight)));
	Motion.Update(Plain(Where), Dt, Mine, &UBullVisualComponent::Ground, this);
	// It lives its life unseen. Bones only go to the GPU for someone looking this way.
	if (Animal->WasRecentlyRendered(0.3f)) DrawBody();
	DrawSparks();
	DrawPuffs();
	DrawGlow();
}

void UBullVisualComponent::ResetPose()
{
	Motion.Reset();
	Clock = -1;
}

void UBullVisualComponent::DrawBody()
{
	using namespace BullBody;
	TArray<FTransform>& Local = Animal->BoneSpaceTransforms;
	const FTransform Gone(FQuat::Identity, FVector::ZeroVector, FVector(0.0001));
	for (int32 I = 0; I < Bull::NumBones; ++I)
	{
		if (!Local.IsValidIndex(BoneOf[I])) continue;
		const int32 Flank = I - Bull::Flank, Which = Flank >= 0 ? Flank / Bull::FlankBones : 0, Part = Flank >= 0 ? Flank % Bull::FlankBones : -1;
		const bool bHide = (Part == Bull::FlankStub && !Motion.bStub[Which]) || (Part == Bull::FlankValve && !Motion.bValveShown[Which]);
		// What has happened to the part since it was modelled, applied to wherever the asset rests its bone.
		const FTransform Moved = bHide ? Ue(Undo[I]) * Gone * Ue(Motion.Rig.Bones[I]) : Ue(Motion.Rig.Bones[I] * Undo[I]);
		Local[BoneOf[I]] = (RestOf[I] * Moved).GetRelativeTransform(RootRest);
	}
	Animal->MarkRefreshTransformDirty();
	if (!Paint) return;
	static const FName EyeName(TEXT("Eye")), WarningName(TEXT("Warning")), HeatName(TEXT("Heat")), EmbersName(TEXT("Embers")), LeftName(TEXT("LampLeft")), RightName(TEXT("LampRight"));
	Paint->SetScalarParameterValue(EyeName, float(Motion.Eye));
	Paint->SetScalarParameterValue(WarningName, float(Motion.Warning));
	Paint->SetScalarParameterValue(HeatName, float(Motion.Heat));
	Paint->SetScalarParameterValue(EmbersName, float(Motion.Embers));
	Paint->SetScalarParameterValue(LeftName, float(Motion.Lamp[0]));
	Paint->SetScalarParameterValue(RightName, float(Motion.Lamp[1]));
}

void UBullVisualComponent::DrawSparks()
{
	using namespace BullBody;
	if (!Sparks || (!Motion.bSparks && !bSparksShown)) return;
	for (int32 I = 0; I < Bull::FMotion::NumSparks; ++I)
	{
		const Bull::FMotion::FSpark& B = Motion.Sparks[I];
		if (B.Life <= 0) { SparkAt[I] = Hidden; continue; }
		const FVector Going = Ue(B.V);
		const double K = FMath::Min(B.Life / B.Full * 1.6, 1.0);
		SparkAt[I] = FTransform(FRotationMatrix::MakeFromX(Going.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector)).ToQuat(), Ue(B.P), FVector(FMath::Clamp(Going.Size() * 0.03, 2.0, 16.0) * K, 0.9 * K, 0.9 * K));
	}
	Sparks->BatchUpdateInstancesTransforms(0, SparkAt, true, true, true);
	if (bSparksShown != Motion.bSparks) { bSparksShown = Motion.bSparks; Sparks->SetVisibility(bSparksShown); }
}

/** Vapor and dust: upright cards that face the camera, laid from back to front because instances are drawn in order. */
void UBullVisualComponent::DrawPuffs()
{
	using namespace BullBody;
	if (!Puffs || (!Motion.bPuffs && !bPuffsShown)) return;
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : GetOwner()->GetActorLocation() + FVector(-900, 0, 400);
	int32 Order[Bull::FMotion::NumPuffs]; double Far[Bull::FMotion::NumPuffs]; int32 Count = 0;
	for (int32 I = 0; I < Bull::FMotion::NumPuffs; ++I) if (Motion.Puffs[I].Life > 0) { Far[I] = FVector::DistSquared(Ue(Motion.Puffs[I].P), Eye); Order[Count++] = I; }
	Algo::Sort(MakeArrayView(Order, Count), [&Far](int32 A, int32 B) { return Far[A] > Far[B]; });
	for (int32 N = 0; N < Bull::FMotion::NumPuffs; ++N)
	{
		if (N >= Count) { PuffAt[N] = Hidden; continue; }
		const Bull::FMotion::FPuff& P = Motion.Puffs[Order[N]];
		const Bull::FMotion::FLook Look = Bull::FMotion::LookOf(P);
		const FVector At = Ue(P.P);
		PuffAt[N] = FTransform(FRotationMatrix::MakeFromXZ((Eye - At).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector), FVector::UpVector).ToQuat(), At, FVector(1, Look.Size * 0.02, Look.Size * 0.02)); // the card is 1 m across
		const float Data[4] = { float(Look.Alpha), float(P.Heat), P.Kind ? 1.f : Motion.bCold ? 2.f : 0.f, float(P.Seed) };
		for (int32 K = 0; K < 4; ++K) Puffs->SetCustomDataValue(N, K, Data[K]);
	}
	Puffs->BatchUpdateInstancesTransforms(0, PuffAt, true, true, true);
	if (bPuffsShown != Motion.bPuffs) { bPuffsShown = Motion.bPuffs; Puffs->SetVisibility(bPuffsShown); }
}

/** One lamp for the throat, which moves to the nozzle while it blows. */
void UBullVisualComponent::DrawGlow()
{
	using namespace BullBody;
	if (!Glow) return;
	const Bull::FVolumes V = Motion.Poser.Volumes();
	Glow->SetRelativeLocation(FMath::Lerp(Ue(V.ThroatAt) - FVector(0, 0, 45), Ue(V.NozzleAt.Point({ 45, 0, -12 })), FMath::Clamp(Motion.Blast, 0.0, 1.0)));
	Glow->SetIntensity(float(FMath::Square(Motion.Heat) * 90 * (0.9 + 0.1 * FMath::Sin(Clock * 23))));
}

void UBullVisualComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	if (IsValid(Glow)) Glow->DestroyComponent();
	if (IsValid(Puffs)) Puffs->DestroyComponent();
	if (IsValid(Sparks)) Sparks->DestroyComponent();
	if (IsValid(Animal)) Animal->DestroyComponent();
	Glow = nullptr; Puffs = nullptr; Sparks = nullptr; Paint = nullptr; Animal = nullptr;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
