#include "SeekerImplementsComponent.h"
#include "Calyx.h"
#include "CalyxGear.h"
#include "CalyxGearLooks.h"
#include "SeekerAppearanceComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Character.h"
#include "Misc/App.h"

// Shapes, joints and mounts come from scripts/implements_build.py. scripts/implements_check.py compares the rows below with assets/implements/mesh/implements.json. Change them together.
namespace SeekerImplements // named fully, since a unity build shares short names between files
{
	// Name. On her back: place, along the shaft, up. The same beside the quiver. Foot of the shaft. Left fist: nearest, usual, furthest. Striking face. Light.
	static const USeekerImplementsComponent::FFacts Table[] = {
		{ TEXT("Maul"), FVector(34.241, -25.5, 60.34), FVector(-0.4229, 0, 0.9062), FVector(0.9062, 0, 0.4229), FVector(25.354, -37.414, 55.318), FVector(-0.3892, 0.0748, 0.9181), FVector(0.9207, 0, 0.3903), -36.3f, 14.f, 35.f, 46.f, FVector(85.7, 0, -23.2), FVector(85.7, 0, 0) },
		{ TEXT("Sling"), FVector(19.407, -27.27, 83.783), FVector(-0.6941, 0.0499, 0.7181), FVector(-0.0347, -0.9988, 0.0359), FVector(19.407, -27.27, 83.783), FVector(-0.6941, 0.0499, 0.7181), FVector(-0.0347, -0.9988, 0.0359), -78.f, 29.f, 35.f, 41.f, FVector(75.5, 0, 0), FVector(75.5, 0, 0) },
		{ TEXT("Mender"), FVector(10.218, -22.781, 94.605), FVector(-0.3745, 0.0529, 0.9257), FVector(-0.0198, -0.9986, 0.0491), FVector(10.218, -22.781, 94.605), FVector(-0.3745, 0.0529, 0.9257), FVector(-0.0198, -0.9986, 0.0491), -78.1f, 27.f, 34.f, 40.f, FVector(62, 0, 0), FVector(62, 0, 0) },
	};
	enum EIndex : int32 { Maul, Sling, Mender };
	static const FName HandBone(TEXT("ik_hand_r")), BackBone(TEXT("spine_05"));

	constexpr float RamRest = 0.35f, RamHit = 1.1f; // cm the block is drawn in by a full charge, and driven in by a blow
	constexpr float RamPull = 26.f;                 // how fast it springs home
	constexpr float SpinIdle = 0.1f, SpinWork = 1.7f; // turns a second
	constexpr float FanPull = 15.f, FanGive = 0.62f;  // the leaves' spring
	constexpr float PulseTime = 0.45f;
}

const USeekerImplementsComponent::FFacts* USeekerImplementsComponent::Facts(ECalyxWeapon Weapon)
{
	const int32 Index = int32(Weapon) - First;
	static_assert(UE_ARRAY_COUNT(SeekerImplements::Table) == Num);
	static_assert(int32(ECalyxWeapon::Pulse) == First + SeekerImplements::Sling && int32(ECalyxWeapon::Mender) == First + SeekerImplements::Mender);
	return Index >= 0 && Index < Num ? &SeekerImplements::Table[Index] : nullptr;
}

USeekerImplementsComponent::USeekerImplementsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void USeekerImplementsComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	for (int32 I = 0; I < Meshes.Num(); ++I) Drop(I);
	Driver = nullptr;
	Held = INDEX_NONE;
	bTried = true;
	Super::EndPlay(Reason);
}

bool USeekerImplementsComponent::Ready()
{
	if (bTried) return Driver != nullptr;
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || !HasBegunPlay()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return false;
	USkeletalMeshComponent* Body = Character->GetMesh();
	if (!Body || !Body->GetSkeletalMeshAsset()) return false;
	for (const FName Bone : { SeekerImplements::HandBone, SeekerImplements::BackBone })
		if (Body->GetBoneIndex(Bone) == INDEX_NONE)
		{
			UE_LOG(LogCalyx, Warning, TEXT("The maul, sling and staff need Manny's bone %s."), *Bone.ToString());
			return false;
		}
	Meshes.SetNum(Num);
	Driver = Body;
	Outfit = GetOwner()->FindComponentByClass<USeekerAppearanceComponent>();
	return true;
}

void USeekerImplementsComponent::Drop(int32 Index)
{
	if (Meshes[Index]) Meshes[Index]->DestroyComponent();
	Meshes[Index] = nullptr;
	if (Parts[Index].Load.IsValid()) Parts[Index].Load->CancelHandle(); // lets go of the mesh as well, once nobody else draws it
	const bool bMissing = Parts[Index].bMissing;
	Parts[Index] = FPart();
	Parts[Index].bMissing = bMissing;
}

/** Fetches the weapon if it is new and hangs it where it belongs. True once it is on screen. */
bool USeekerImplementsComponent::Carry(int32 Index, uint8 Place)
{
	using namespace SeekerImplements;
	FPart& Part = Parts[Index];
	const FFacts& Fact = Table[Index];
	const ECalyxWeapon Weapon = ECalyxWeapon(First + Index);
	if (const ECalRarity Quality = Outfit ? CalyxGearLooks::QualityOf(Outfit->AppliedProfile(), Weapon) : ECalRarity::Common; Part.Quality != Quality)
	{
		const CalyxGearLooks::FLook Look = CalyxGearLooks::Of(CalyxGear::WeaponKind(Weapon), Quality);
		if (Part.Mesh != Look.Mesh || Part.Material != Look.Material) Drop(Index); // another copy of the same weapon, with a look of its own
		Part.bMissing = false;
		Part.Quality = Quality;
		Part.Mesh = Look.Mesh;
		Part.Material = Look.Material;
	}
	if (Part.bMissing) return false;
	if (!Meshes[Index])
	{
		if (!Part.Load.IsValid())
		{
			TArray<FSoftObjectPath> Needed{ Part.Mesh };
			if (!Part.Material.IsNull()) Needed.Add(Part.Material);
			Part.Load = UAssetManager::GetStreamableManager().RequestAsyncLoad(Needed);
		}
		if (Part.Load.IsValid() && !Part.Load->HasLoadCompleted() && !Part.Load->WasCanceled()) return false;
		UStaticMesh* Mesh = Part.Load.IsValid() ? Cast<UStaticMesh>(Part.Mesh.ResolveObject()) : nullptr;
		if (!Mesh)
		{
			Part.bMissing = true;
			UE_LOG(LogCalyx, Warning, TEXT("%s is missing. Run its import script. The weapon stays invisible."), *Part.Mesh.ToString());
			return false;
		}
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), UStaticMeshComponent::StaticClass(), FName(*FString::Printf(TEXT("Implement%s"), Fact.Name))), RF_Transient);
		C->SetStaticMesh(Mesh);
		if (UMaterialInterface* Finish = Cast<UMaterialInterface>(Part.Material.ResolveObject())) C->SetMaterial(0, Finish);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->bAffectDistanceFieldLighting = false; // small and always moving
		C->SetBoundsScale(1.05f);                // the leaves swing a little outside the open fan
		C->SetUsingAbsoluteScale(true);          // a broader back or a longer arm must not stretch it
		C->SetupAttachment(Driver, HandBone);
		C->RegisterComponent();
		Meshes[Index] = C;
		for (float& Value : Part.Sent) Value = -1000;
		Part.Place = 0;
	}
	if (Part.Place == Place) return true;
	FTransform At = FTransform::Identity;
	if (Place != 1)
	{
		// The mounts were measured in the bind pose, in mesh space.
		const FReferenceSkeleton& Ref = Driver->GetSkeletalMeshAsset()->GetRefSkeleton();
		FTransform Bind = FTransform::Identity;
		for (int32 I = Ref.FindBoneIndex(BackBone); I != INDEX_NONE; I = Ref.GetParentIndex(I)) Bind = Bind * Ref.GetRefBonePose()[I];
		const bool bQuiver = Place == 3;
		At = FTransform(FRotationMatrix::MakeFromXZ(bQuiver ? Fact.QuiverX : Fact.BackX, bQuiver ? Fact.QuiverZ : Fact.BackZ).ToQuat(), bQuiver ? Fact.QuiverAt : Fact.BackAt).GetRelativeTransform(Bind);
	}
	Meshes[Index]->AttachToComponent(Driver, FAttachmentTransformRules::KeepRelativeTransform, Place == 1 ? HandBone : BackBone);
	Meshes[Index]->SetRelativeLocationAndRotation(At.GetLocation(), At.GetRotation());
	Part.Place = Place;
	return true;
}

void USeekerImplementsComponent::Present(float DeltaSeconds, ECalyxWeapon InHand, ECalyxWeapon OnBack, bool bQuiver, float Charge01, float Work01)
{
	if (!Ready()) return;
	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	const int32 Hand = Draws(InHand) ? int32(InHand) - First : INDEX_NONE, Back = Draws(OnBack) && OnBack != InHand ? int32(OnBack) - First : INDEX_NONE;
	if (Hand != Held)
	{
		// The charge belongs to the weapon it was built with.
		Held = Hand;
		Charge = Pulse = Work = 0;
	}
	Charge = FMath::FInterpTo(Charge, FMath::Clamp(Charge01, 0.f, 1.f), Dt, 12.f);
	Work = FMath::FInterpTo(Work, FMath::Clamp(Work01, 0.f, 1.f), Dt, 5.f);
	Pulse = FMath::FInterpConstantTo(Pulse, 0.f, Dt, 1 / SeekerImplements::PulseTime);
	for (int32 I = 0; I < Num; ++I)
	{
		const bool bHeld = I == Hand;
		if (!bHeld && I != Back)
		{
			if (Meshes[I] || Parts[I].Load.IsValid()) Drop(I);
			continue;
		}
		const bool bNew = !Meshes[I];
		if (!Carry(I, bHeld ? 1 : bQuiver ? 3 : 2)) continue;
		const bool bSeen = Meshes[I]->WasRecentlyRendered(0.25f);
		Turn(I, Dt, bHeld, bNew || !bSeen);
		if (!bNew && !bSeen) continue; // everything is sent again as soon as she is in view
		Send(I, SlotCharge, bHeld ? Charge : 0);
		Send(I, SlotPulse, bHeld ? Pulse : 0);
		Send(I, SlotLive, bHeld ? 1 : 0);
	}
}

/** Moves the weapon's joint. Each frame also carries the last one's place, for motion blur and temporal upscaling. */
void USeekerImplementsComponent::Turn(int32 Index, float Dt, bool bHeld, bool bSnap)
{
	using namespace SeekerImplements;
	FPart& Part = Parts[Index];
	float Was = Part.Move;
	if (Index == Sling)
	{
		Part.Speed = FMath::FInterpTo(Part.Speed, bHeld ? FMath::Lerp(SpinIdle, SpinWork, FMath::Max(Work, Pulse)) : 0.f, Dt, 4.f);
		if (Part.Speed < 0.002f) Part.Speed = 0;
		if (bSnap && Part.Sent[SlotMove] > -1000) return; // nobody sees where the cage stands
		Part.Move += Part.Speed * Dt;
		if (Part.Move >= 1) { Part.Move -= 1; Was -= 1; } // a whole turn looks the same
	}
	else
	{
		const bool bFan = Index == Mender;
		const float Goal = !bHeld ? 0.f : bFan ? 1.f : RamRest * Charge, Pull = bFan ? FanPull : RamPull, Give = bFan ? FanGive : 0.55f;
		// A damped spring that stays stable through long frames.
		const float F = 1 + 2 * Dt * Pull * Give, H = Dt * Pull * Pull, D = 1 / (F + Dt * H);
		Part.Move = (F * Part.Move + Dt * Part.Speed + Dt * H * Goal) * D;
		Part.Speed = (Part.Speed + H * (Goal - Part.Move)) * D;
		// At the end of its way the joint stops. The ram may fly out as far as it was driven in.
		const float Least = bFan ? 0.f : -0.3f, Most = bFan ? 1.f : RamHit;
		if (Part.Move < Least || Part.Move > Most) { Part.Move = FMath::Clamp(Part.Move, Least, Most); Part.Speed *= bFan ? -0.35f : 0.f; }
		if (bSnap || (FMath::Abs(Part.Move - Goal) < 0.002f && FMath::Abs(Part.Speed) < 0.03f)) { Part.Move = Goal; Part.Speed = 0; }
	}
	if (bSnap) Was = Part.Move;
	Send(Index, SlotMove, Part.Move);
	Send(Index, SlotMovePrev, Was);
}

void USeekerImplementsComponent::Strike(float Strength01)
{
	if (Held == INDEX_NONE || !Driver) return;
	const float Strength = FMath::Clamp(Strength01, 0.f, 1.f);
	Pulse = FMath::Max(Pulse, Strength);
	if (Held == SeekerImplements::Maul) { Parts[Held].Move = FMath::Max(Parts[Held].Move, SeekerImplements::RamHit * Strength); Parts[Held].Speed = 0; }
}

bool USeekerImplementsComponent::GlowPoint(FVector& Out) const
{
	if (Held == INDEX_NONE || !Meshes.IsValidIndex(Held) || !Meshes[Held]) return false;
	Out = Meshes[Held]->GetComponentTransform().TransformPosition(SeekerImplements::Table[Held].Glow);
	return true;
}

/** Sent as custom primitive data, so every weapon of a kind shares one material and the renderer can draw them together. */
void USeekerImplementsComponent::Send(int32 Index, ESlot Slot, float Value)
{
	float& Sent = Parts[Index].Sent[Slot];
	const float Least = Slot == SlotMove || Slot == SlotMovePrev ? 0.0002f : 0.004f;
	if (FMath::Abs(Sent - Value) < Least && (Value > 0) == (Sent > 0)) return;
	Sent = Value;
	Meshes[Index]->SetCustomPrimitiveDataFloat(Slot, Value);
}
