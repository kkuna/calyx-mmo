// The Fanear's body. See design/fanear.md, assets/fanear and scripts/fanear_build.py, fanear_import.py and fanear_check.py.
#include "FanearVisualComponent.h"
#include "Calyx.h"
#include "CollisionQueryParams.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace FanearBody
{
constexpr int32 NumWaves = 5;
constexpr double WaveLife = 0.42;
const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector(0.001));

FVector Ue(const Fanear::V3& V) { return FVector(V.X, V.Y, V.Z); }
Fanear::V3 Plain(const FVector& V) { return { V.X, V.Y, V.Z }; }
FTransform Ue(const Fanear::Frame& F)
{
	FTransform Out(FMatrix(Ue(F.X), Ue(F.Y), Ue(F.Z), Ue(F.P)));
	Out.NormalizeRotation();
	return Out;
}
Fanear::Frame Plain(const FTransform& T)
{
	Fanear::Frame F;
	F.X = Plain(T.GetUnitAxis(EAxis::X)); F.Y = Plain(T.GetUnitAxis(EAxis::Y)); F.Z = Plain(T.GetUnitAxis(EAxis::Z)); F.P = Plain(T.GetLocation());
	return F;
}
template<typename T> T* Find(const TCHAR* Name) { return LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Fanear/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet); }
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

UFanearVisualComponent::UFanearVisualComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UFanearVisualComponent::Build()
{
	using namespace FanearBody;
	if (Animal) return true;
	AActor* Owner = GetOwner();
	if (bTried || !Owner || !Owner->GetRootComponent() || !GetWorld() || !IsRegistered()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return false;

	USkeletalMesh* Mesh = Find<USkeletalMesh>(TEXT("SKM_Fanear"));
	if (!Mesh)
	{
		UE_LOG(LogCalyx, Warning, TEXT("Fanear: not shown. SKM_Fanear is missing: run scripts/fanear_import.py."));
		return false;
	}
	const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
	const TArray<FTransform>& Rest = Bones.GetRefBonePose();
	Fanear::FRig Neutral;
	Neutral.Rest();
	for (int32 I = 0; I < Fanear::NumBones; ++I)
	{
		BoneOf[I] = Bones.FindBoneIndex(*FString::Printf(TEXT("fb%02d"), I));
		if (BoneOf[I] == INDEX_NONE || Bones.GetParentIndex(BoneOf[I]) != 0)
		{
			UE_LOG(LogCalyx, Warning, TEXT("Fanear: SKM_Fanear has no bone fb%02d under its root. Run fanear_build.py and fanear_import.py again."), I);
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
	Animal->SetBoundsScale(1.8f); // a fan that comes off lands beside the animal and is part of the same mesh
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
	Sparks = Instanced(TEXT("SM_FanearSpark"), Fanear::FMotion::NumSparks, 0, SparkAt);
	Waves = Instanced(TEXT("SM_FanearWave"), NumWaves, 1, WaveAt);

	Glow = NewObject<UPointLightComponent>(Owner, NAME_None, RF_Transient);
	Glow->SetupAttachment(Animal);
	Glow->SetMobility(EComponentMobility::Movable);
	Glow->SetCastShadows(false);
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetAttenuationRadius(420.f);
	Glow->RegisterComponent();
	return true;
}

double UFanearVisualComponent::GroundUnder(void* Self, double X, double Y, double Z)
{
	const UFanearVisualComponent* Me = static_cast<const UFanearVisualComponent*>(Self);
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(FanearFoot), false, Me->GetOwner());
	return Me->GetWorld()->LineTraceSingleByChannel(Hit, FVector(X, Y, Z + 70), FVector(X, Y, Z - 90), ECC_WorldStatic, Query) ? Hit.ImpactPoint.Z : Z;
}

void UFanearVisualComponent::Present(float Dt, float Speed, float Alert, float Focus01, float Lunge01, float Hurt01, float Down01, uint8 BrokenMask, float Turn, float ServerTime)
{
	using namespace FanearBody;
	if (!Build()) return;
	// Runs on its own smooth clock, which leans towards the server's. A jump means this machine has just arrived.
	const double Off = double(ServerTime) - (Clock + Dt);
	if (Clock < 0 || FMath::Abs(Off) > 1) Clock = ServerTime; else Clock += Dt + FMath::Clamp(Off * Dt, -0.3 * Dt, 0.3 * Dt);

	Fanear::FInput In;
	In.Alert = Alert; In.Focus = Focus01; In.Lunge = Lunge01; In.Hurt = Hurt01; In.Down = Down01; In.Turn = Turn; In.Time = Clock; In.Broken = BrokenMask & 3;
	FTransform Where = GetOwner()->GetActorTransform();
	Where.SetLocation(Where.TransformPosition(FVector(0, 0, -PivotHeight)));
	const bool bPulsing = Motion.PulseAge >= 0;
	Motion.Update(Plain(Where), Dt, In, Speed, &UFanearVisualComponent::GroundUnder, this);
	if (!bPulsing && Motion.PulseAge >= 0) PulseFrom = Where;
	// It lives its life unseen. Bones only go to the GPU for someone looking this way.
	if (Animal->WasRecentlyRendered(0.3f)) DrawBody();
	DrawEffects(Where, Dt);
}

void UFanearVisualComponent::DrawBody()
{
	using namespace FanearBody;
	TArray<FTransform>& Local = Animal->BoneSpaceTransforms;
	const FTransform Gone(FQuat::Identity, FVector::ZeroVector, FVector(0.0001));
	for (int32 I = 0; I < Fanear::NumBones; ++I)
	{
		if (!Local.IsValidIndex(BoneOf[I])) continue;
		const int32 Fan = I - Fanear::Fan, Which = Fan >= 0 ? Fan / Fanear::FanBones : 0, Part = Fan >= 0 ? Fan % Fanear::FanBones : -1;
		const bool bHide = (Part == 2 && !Motion.bStub[Which]) || (Part >= Fanear::FanPanel && !Motion.bFanShown[Which]);
		// What has happened to the part since it was modelled, applied to wherever the asset rests its bone.
		const FTransform Moved = bHide ? Ue(Undo[I]) * Gone * Ue(Motion.Rig.Bones[I]) : Ue(Motion.Rig.Bones[I] * Undo[I]);
		Local[BoneOf[I]] = (RestOf[I] * Moved).GetRelativeTransform(RootRest);
	}
	Animal->MarkRefreshTransformDirty();
	if (!Paint) return;
	static const FName EyeName(TEXT("Eye")), WarningName(TEXT("Warning")), ChargeName(TEXT("Charge")), FrontName(TEXT("Front")), LeftName(TEXT("LampLeft")), RightName(TEXT("LampRight"));
	Paint->SetScalarParameterValue(EyeName, float(Motion.Eye));
	Paint->SetScalarParameterValue(WarningName, float(Motion.Warning));
	Paint->SetScalarParameterValue(ChargeName, float(Motion.Charge));
	Paint->SetScalarParameterValue(FrontName, Motion.PulseAge >= 0 ? float(Motion.PulseAge * 9) : 9.f);
	Paint->SetScalarParameterValue(LeftName, Motion.bStub[0] ? 0.f : float(Motion.Eye));
	Paint->SetScalarParameterValue(RightName, Motion.bStub[1] ? 0.f : float(Motion.Eye));
}

void UFanearVisualComponent::DrawEffects(const FTransform& Where, float Dt)
{
	using namespace FanearBody;
	if (Sparks && (Motion.bSparks || bSparksShown))
	{
		for (int32 I = 0; I < Fanear::FMotion::NumSparks; ++I)
		{
			const Fanear::FMotion::FSpark& B = Motion.Sparks[I];
			if (B.Life <= 0) { SparkAt[I] = Hidden; continue; }
			const FVector Going = Ue(B.V);
			const double K = FMath::Min(B.Life / B.Full * 1.6, 1.0);
			SparkAt[I] = FTransform(FRotationMatrix::MakeFromX(Going.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector)).ToQuat(), Ue(B.P), FVector(FMath::Clamp(Going.Size() * 0.028, 1.5, 13.0) * K, 0.7 * K, 0.7 * K));
		}
		Sparks->BatchUpdateInstancesTransforms(0, SparkAt, true, true, true);
		if (bSparksShown != Motion.bSparks) { bSparksShown = Motion.bSparks; Sparks->SetVisibility(bSparksShown); }
	}
	const bool bWaves = Motion.PulseAge >= 0 && Motion.PulseAge < WaveLife;
	if (Waves && (bWaves || bWavesShown))
	{
		// Rings leave the two fans together and close on the line it aimed down.
		for (int32 I = 0; I < NumWaves; ++I)
		{
			const double Age = Motion.PulseAge - I * 0.035, K = Age / (WaveLife - NumWaves * 0.035);
			const bool bOut = bWaves && Age > 0 && K < 1;
			const double Size = FMath::Lerp(2.6, 0.9, FMath::Sqrt(FMath::Clamp(K, 0.0, 1.0)));
			WaveAt[I] = bOut ? FTransform(FQuat::Identity, FVector(70 + 900 * K, 0, 84), FVector(1, Size, Size)) * PulseFrom : Hidden;
			Waves->SetCustomDataValue(I, 0, bOut ? float((1 - K) * (1 - K)) : 0.f);
		}
		Waves->BatchUpdateInstancesTransforms(0, WaveAt, true, true, true);
		if (bWavesShown != bWaves) { bWavesShown = bWaves; Waves->SetVisibility(bWaves); }
	}
	if (Glow)
	{
		const double Flash = Motion.PulseAge >= 0 ? FMath::Exp(-Motion.PulseAge * 14) : 0;
		const Fanear::Frame& Head = Motion.Rig.Bones[Fanear::Head];
		Glow->SetRelativeLocation(FMath::Lerp(Ue(Head.Point({ 44, 0, -2 })), FVector(95, 0, 95), FMath::Max(Motion.Charge * 0.7, Flash)));
		Glow->SetLightColor(FMath::Lerp(FLinearColor(0.05f, 0.9f, 0.75f), FLinearColor(1.f, 0.5f, 0.14f), float(FMath::Max(Motion.Warning, Flash))));
		Glow->SetIntensity(float(Motion.Eye * 3 + Motion.Charge * 26 + Flash * 320));
	}
}

void UFanearVisualComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	if (IsValid(Glow)) Glow->DestroyComponent();
	if (IsValid(Waves)) Waves->DestroyComponent();
	if (IsValid(Sparks)) Sparks->DestroyComponent();
	if (IsValid(Animal)) Animal->DestroyComponent();
	Glow = nullptr; Waves = nullptr; Sparks = nullptr; Paint = nullptr; Animal = nullptr;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
