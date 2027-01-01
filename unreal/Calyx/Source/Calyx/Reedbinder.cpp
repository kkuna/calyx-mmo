// The web client's Reedbinder, exported as it was built there. See design/reedbinder.md, assets/reedbinder/export_reedbinder.ts
// and scripts/reedbinder_build.py, reedbinder_import.py and reedbinder_check.py.
#include "Reedbinder.h"
#include "ReachNavigation.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxWorld.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace ReedbinderSite
{
// ---- placement, in world centimetres. reedbinder_check.py reads these lines and checks them against the creek.
const FVector2D Site(3330, -1100);
constexpr float SiteYaw = 195.f;      // faces the relay path, turned a little so its worked flank and the charm show
constexpr float MachineScale = 1.45f; // on the web client's model. Its feet reach the bed 95 cm down at this size only
constexpr float WaterZ = -95.f;       // the creek's surface, as in EmeraldReach.cpp

/** Body, spool and legs in the rig's metres. The boom, mat and reeds stay open: they move, and hang over water. */
const FVector SolidMin(-1.39, Reedbinder::Bed, -0.62), SolidMax(1.05, 2.25, 0.62);

/** Reedmace around it, rooted below the water. Bed 0 is the tall clump, 1 the low one. */
struct FClump { float X, Y, Yaw, Scale; int32 Bed; };
const FClump Clumps[] = {
	// a screen behind it, so its outline reads against reeds and not against the far bank
	{ 3690, -1380, 40, 1.15f, 0 }, { 3650, -1210, 205, 1.05f, 1 }, { 3650, -980, 110, 1.1f, 0 },
	{ 3720, -780, 290, 1.2f, 0 }, { 3760, -1560, 160, 1.25f, 0 }, { 3780, -560, 20, 1.0f, 1 },
	// the near bank, clear of the view from the path
	{ 3000, -1560, 75, 1.0f, 0 }, { 3060, -1640, 250, 1.1f, 1 }, { 3010, -620, 330, 1.05f, 0 },
	{ 2985, -700, 140, 0.95f, 1 }, { 3040, -480, 15, 1.1f, 0 },
};
/** Where it gathers, beside the three reeds it cuts. This one stands in deep water and is tall enough to. */
const FClump Gathered = {3000, -800, 60, 1.05f, 0};

/** The rig's metres to this component's centimetres. Left and right swap, which turns the detailed flank to the path. */
FVector Ue(const Reedbinder::V3& V) { return FVector(V.X, -V.Z, V.Y) * 100.0; }

/** The same change of axes for a motion, as what it does to each of Unreal's three. */
FTransform Ue(const Reedbinder::Frame& F)
{
	const auto Axis = [](const Reedbinder::V3& V, double Sign) { return FVector(V.X, -V.Z, V.Y) * Sign; };
	FTransform Out(FMatrix(Axis(F.X, 1), Axis(F.Z, -1), Axis(F.Y, 1), Ue(F.P)));
	Out.NormalizeRotation();
	return Out;
}

template<typename T> T* Find(const TCHAR* Name)
{
	return LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Reedbinder/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

/** A part that is only ever looked at. */
void Dress(UPrimitiveComponent* C, bool bShadow)
{
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
}

const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector(0.001));
}

UReedbinderComponent::UReedbinderComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics; // after everybody has moved
}

UInstancedStaticMeshComponent* UReedbinderComponent::AddInstanced(const TCHAR* Name, int32 Count, int32 Floats)
{
	UStaticMesh* Mesh = ReedbinderSite::Find<UStaticMesh>(Name);
	if (!Mesh) return nullptr;
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(GetOwner());
	C->SetStaticMesh(Mesh);
	C->SetupAttachment(this);
	C->SetMobility(EComponentMobility::Movable);
	ReedbinderSite::Dress(C, false);
	C->SetAffectDistanceFieldLighting(false);
	C->SetNumCustomDataFloats(Floats);
	C->RegisterComponent();
	TArray<FTransform> None;
	None.Init(ReedbinderSite::Hidden, Count);
	C->AddInstances(None, false);
	return C;
}

bool UReedbinderComponent::Setup()
{
	using namespace ReedbinderSite;
	USkeletalMesh* Mesh = Find<USkeletalMesh>(TEXT("SKM_Reedbinder"));
	if (!Mesh) return false;
	const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
	const TArray<FTransform>& Rest = Bones.GetRefBonePose();
	Reedbinder::FRig Neutral;
	Neutral.Solve(Reedbinder::FPose());
	for (int32 I = 0; I < Reedbinder::NumReeds; ++I) { Neutral.Bones[Reedbinder::Reed + I] = Reedbinder::Frame(); Neutral.Bones[Reedbinder::Reed + I].P = Reedbinder::ReedStand(I); }
	for (int32 I = 0; I < Reedbinder::NumBones; ++I)
	{
		BoneOf[I] = Bones.FindBoneIndex(*FString::Printf(TEXT("rb%02d"), I));
		if (BoneOf[I] == INDEX_NONE || Bones.GetParentIndex(BoneOf[I]) != 0)
		{
			UE_LOG(LogCalyx, Warning, TEXT("Reedbinder: SKM_Reedbinder has no bone rb%02d under its root. Run reedbinder_build.py and reedbinder_import.py again."), I);
			return false;
		}
		RestOf[I] = Rest[BoneOf[I]] * Rest[0];
		Undo[I] = Neutral.Bones[I].Inverse();
	}
	RootRest = Rest[0];

	Machine = NewObject<UPoseableMeshComponent>(GetOwner());
	Machine->SetSkinnedAssetAndUpdate(Mesh);
	Machine->SetupAttachment(this);
	Machine->SetMobility(EComponentMobility::Movable);
	Dress(Machine, true);
	Machine->SetBoundsScale(2.2f); // the head swings well beyond the box the mesh was modelled in
	Machine->RegisterComponent();
	Machine->AddTickPrerequisiteComponent(this);
	Paint = Machine->CreateDynamicMaterialInstance(0);
	if (Paint) Paint->SetScalarParameterValue(TEXT("WaterZ"), WaterZ);

	Rings = AddInstanced(TEXT("SM_ReedbinderRing"), Reedbinder::FCreek::NumRings, 4);
	Drops = AddInstanced(TEXT("SM_ReedbinderDrop"), Reedbinder::FCreek::NumDrops, 0);
	if (Rings) Rings->SetTranslucentSortPriority(1);
	RingAt.Init(Hidden, Reedbinder::FCreek::NumRings);
	DropAt.Init(Hidden, Reedbinder::FCreek::NumDrops);

	int32 Missing = !Rings + !Drops;
	for (int32 Bed = 0; Bed < 2; ++Bed)
	{
		UStaticMesh* Plant = Find<UStaticMesh>(Bed ? TEXT("SM_ReedbinderBedB") : TEXT("SM_ReedbinderBedA"));
		if (!Plant) { ++Missing; continue; }
		TArray<FTransform> At;
		const auto Put = [&At, Bed](const FClump& C) { if (C.Bed == Bed) At.Add(FTransform(FRotator(0, C.Yaw, 0), FVector(C.X, C.Y, WaterZ), FVector(C.Scale))); };
		for (const FClump& C : Clumps) Put(C);
		Put(Gathered);
		UInstancedStaticMeshComponent* Plants = NewObject<UInstancedStaticMeshComponent>(GetOwner());
		Plants->SetStaticMesh(Plant);
		Plants->SetupAttachment(GetOwner()->GetRootComponent());
		Plants->SetMobility(EComponentMobility::Static);
		Dress(Plants, true);
		Plants->SetAffectDistanceFieldLighting(false);
		Plants->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static; // swaying reeds keep a still shadow
		Plants->SetWorldPositionOffsetDisableDistance(6500);
		Plants->RegisterComponent();
		Plants->AddInstances(At, false, true);
	}
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Reedbinder: %d of its water and reed meshes are missing. Run scripts/reedbinder_import.py."), Missing);
	return true;
}

int32 UReedbinderComponent::FindVisitors(Reedbinder::FVisitor* Out) const
{
	constexpr double Far = Reedbinder::FMind::Regard + 2;
	int32 Count = 0;
	for (TActorIterator<ACalyxCharacter> It(GetWorld()); It && Count < Reedbinder::FMind::MaxVisitors; ++It)
	{
		const APlayerState* Player = It->GetPlayerState();
		if (!Player || It->IsHidden()) continue;
		const FVector At = GetComponentTransform().InverseTransformPosition(It->GetActorLocation()) / 100;
		if (At.SizeSquared2D() > Far * Far) continue;
		// Player ids are the same on every machine, which is what lets them agree on whose turn it is.
		Out[Count++] = { Player->GetPlayerId() + 1, At.X, -At.Y, At.Z + It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() / (100 * ReedbinderSite::MachineScale) };
	}
	return Count;
}

void UReedbinderComponent::Advance(double Dt)
{
	const AGameStateBase* State = GetWorld()->GetGameState();
	const double Server = State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds(), Off = Server - (Clock + Dt);
	if (Clock < 0 || FMath::Abs(Off) > 1.5)
	{
		// Just arrived, or the clock was corrected by more than can be hidden.
		Clock = Server;
		Mind.Settle(Clock);
		Rig.Solve(Mind.Pose);
		Mind.CarryReeds(Clock, Rig);
		for (int32 I = 0; I < Reedbinder::NumReeds; ++I) Rig.Bones[Reedbinder::Reed + I] = Mind.Reeds[I];
		return;
	}
	// Small corrections to the server's clock become a slightly faster or slower minute.
	const double Goal = Clock + Dt + FMath::Clamp(Off * Dt, -0.5 * Dt, 0.5 * Dt);
	Reedbinder::FVisitor Near[Reedbinder::FMind::MaxVisitors];
	const int32 Count = FindVisitors(Near);
	const int32 Steps = FMath::Clamp(FMath::CeilToInt32((Goal - Clock) * 30), 1, 12);
	const double Step = (Goal - Clock) / Steps;
	for (int32 K = 0; K < Steps; ++K)
	{
		Clock += Step;
		Mind.Update(Step, Clock, Near, Count);
		Rig.Solve(Mind.Pose);
		Mind.CarryReeds(Clock, Rig);
		for (int32 I = 0; I < Reedbinder::NumReeds; ++I) Rig.Bones[Reedbinder::Reed + I] = Mind.Reeds[I];
		Creek.Update(Step, Rig, Mind);
	}
}

void UReedbinderComponent::Pose()
{
	TArray<FTransform>& Local = Machine->BoneSpaceTransforms;
	for (int32 I = 0; I < Reedbinder::NumBones; ++I)
	{
		// What has happened to the part since it was modelled, applied to wherever the asset rests its bone.
		if (Local.IsValidIndex(BoneOf[I])) Local[BoneOf[I]] = (RestOf[I] * ReedbinderSite::Ue(Rig.Bones[I] * Undo[I])).GetRelativeTransform(RootRest);
	}
	Machine->MarkRefreshTransformDirty();
	if (Paint) Paint->SetScalarParameterValue(TEXT("Pulse"), float(0.85 + 0.4 * Mind.Attention + 0.15 * Mind.Effort));
}

void UReedbinderComponent::DrawCreek()
{
	using namespace ReedbinderSite;
	if (Rings)
	{
		// The quads keep the world's axes, so the material needs no turning to know which way a crest leans.
		const FQuat Level = GetComponentQuat().Inverse();
		for (int32 I = 0; I < Reedbinder::FCreek::NumRings; ++I)
		{
			Reedbinder::V3 At;
			double Front, Width, Height;
			RingAt[I] = Hidden;
			if (!Creek.Ring(I, At, Front, Width, Height)) continue;
			const double Edge = Front + Width; // the quad's half side. The mesh is a metre across
			RingAt[I] = FTransform(Level, Ue(At) + FVector(0, 0, 0.4), FVector(Edge * 2, Edge * 2, 1));
			const float Wave[4] = { float(Front / Edge), float(Width / Edge), float(Height / Width), float(FMath::Clamp(Height / 0.006, 0.0, 1.0)) };
			Rings->SetCustomData(I, MakeArrayView(Wave));
		}
		Rings->BatchUpdateInstancesTransforms(0, RingAt, false, true, true);
	}
	if (Drops)
	{
		for (int32 I = 0; I < Reedbinder::FCreek::NumDrops; ++I)
		{
			Reedbinder::V3 At;
			double Size, Drawn;
			DropAt[I] = Creek.DropAt(I, At, Size, Drawn) ? FTransform(FQuat::Identity, Ue(At), FVector(Size, Size, Size * Drawn) * 2) : Hidden;
		}
		Drops->BatchUpdateInstancesTransforms(0, DropAt, false, true, true);
	}
}

void UReedbinderComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	if (!Machine) return;
	Advance(Dt);
	// It keeps its place in the day unseen. Bones and water are only sent to the GPU for someone looking this way.
	if (Machine->WasRecentlyRendered() || (Rings && Rings->WasRecentlyRendered()))
	{
		Pose();
		DrawCreek();
	}
}

void BuildReedbinder(ACalyxClearing* Clearing)
{
	using namespace ReedbinderSite;
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	if (!Root || !Clearing->GetWorld()) return;
	const FTransform Where(FRotator(0, SiteYaw, 0), FVector(Site, WaterZ), FVector(MachineScale));

	// ---- solid on every machine, with one fixed name, so the server and the hunter who bumps into it agree
	const FVector Middle = (SolidMin + SolidMax) / 2, Half = (SolidMax - SolidMin) / 2 * 100 * MachineScale;
	UBoxComponent* Solid = NewObject<UBoxComponent>(Clearing, TEXT("ReedbinderSolid"));
	Solid->SetNetAddressable();
	Solid->InitBoxExtent(FVector(Half.X, Half.Z, Half.Y));
	Solid->SetMobility(EComponentMobility::Static);
	Solid->CanCharacterStepUpOn = ECB_No;
	// Only bodies stop here. Arrows, sight lines and the camera pass, as they do between its real legs.
	Solid->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Solid->SetCollisionObjectType(ECC_WorldStatic);
	Solid->SetCollisionResponseToAllChannels(ECR_Ignore);
	Solid->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Solid->SetGenerateOverlapEvents(false);
	Solid->SetCanEverAffectNavigation(ReachNavigation::IsAuthorityNavWorld(Clearing->GetWorld()));
	Solid->SetupAttachment(Root);
	Solid->SetRelativeLocationAndRotation(Where.TransformPosition(Ue(Reedbinder::V3{ Middle.X, Middle.Y, Middle.Z })), Where.GetRotation());
	Solid->RegisterComponent();

	// ---- what it looks like, only where someone is looking
	if (Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	UReedbinderComponent* Binder = NewObject<UReedbinderComponent>(Clearing, TEXT("Reedbinder"));
	Binder->SetupAttachment(Root);
	Binder->SetMobility(EComponentMobility::Movable);
	Binder->SetRelativeTransform(Where);
	Binder->RegisterComponent();
	if (Binder->Setup())
	{
		UE_LOG(LogCalyx, Display, TEXT("Reedbinder: at work at %s"), *Where.GetLocation().ToCompactString());
		return;
	}
	UE_LOG(LogCalyx, Warning, TEXT("Reedbinder: not shown. SKM_Reedbinder is missing or out of date: run scripts/reedbinder_import.py."));
	Binder->DestroyComponent();
}
