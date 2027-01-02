#include "SeekerArmoryComponent.h"
#include "Calyx.h"
#include "CalyxTrial.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Character.h"
#include "Misc/App.h"
#include "UObject/ConstructorHelpers.h"
#include "WeaverKitComponent.h"

// Shapes, hinges and the bracket's seat come from scripts/armory_build.py. scripts/armory_check.py reads the numbers below and compares them
// with assets/armory/mesh/armory.json, then repeats PlaceShield to measure clearances. Change them together.
namespace SeekerArmory // named fully, since a unity build shares short names between files
{
	enum EPiece : int32 { Plate, LeafL, LeafR, TipL, TipR, Bracket, Strut, Grip, Quiver, Num };
	static const TCHAR* Names[Num] = { TEXT("Plate"), TEXT("LeafL"), TEXT("LeafR"), TEXT("TipL"), TEXT("TipR"), TEXT("Bracket"), TEXT("Strut"), TEXT("Grip"), TEXT("Quiver") };
	static const TCHAR* Root = TEXT("/Game/Hunt/Armory/Meshes/SM_Armory_");

	/** Parent, place on it, degrees from folded to open, and how late it starts. The elbow's side opens flatter, to clear a bulky guard. */
	struct FHinge { const TCHAR* Name; EPiece Parent; FVector At; float Swing, Delay; };
	static const FHinge Hinges[4] = {
		{ TEXT("LeafL"), Plate, FVector(-0.989, 5.676, 0), 198.f, 0.06f },
		{ TEXT("LeafR"), Plate, FVector(-0.774, -5.676, 0), -183.f, 0.f },
		{ TEXT("TipL"), LeafL, FVector(-0.387, -9.632, 0), -164.f, 0.3f },
		{ TEXT("TipR"), LeafR, FVector(-0.387, 9.632, 0), 178.f, 0.24f },
	};

	// Mesh space in the bind pose: +X is her left, +Y ahead. The bracket faces out of the back of the forearm, its up is towards the elbow.
	static const FVector MountAt(42.968, 9.076, 110.645), MountOut(0.8836, -0.3424, 0.3195), MountUp(-0.4683, -0.6461, 0.6027);
	static const FVector StowAt(6.5, -24.6, 110), StowUp(-0.42, 0, 0.9); // over the slung spear, beside the quiver
	static const FVector StowArc(9, -10, 2); // round her side, not through it
	static const FName ArmBone(TEXT("lowerarm_twist_01_l")), HandBone(TEXT("hand_l")), BackBone(TEXT("spine_05")), QuiverBone(TEXT("spine_03"));

	constexpr float Clear = 8.4f;        // from the bone to the middle plate. The folded leaves take 2 of it
	constexpr float ClearGuards = 1.6f;  // more over the weavers' spool guards
	constexpr float RideLean = 0.1f;     // folded, its elbow end stands off a little, clear of the short cape
	constexpr float RideSlide = 2.f, RaisedSlide = 11.f; // towards the fist, carried and guarding
	constexpr float ReachHand = 17.f, ReachElbow = 17.f; // how far the arm runs either way from the bracket
	constexpr float SocketOut = 6.8f, HubDepth = 0.75f, StrutLength = 3.f, LongestStrut = 23.f, GripLength = 12.f;
	constexpr float Kick = 2.5f;         // the plate is thrust out while the leaves swing past the arm

	static FTransform Posed(const FVector& At, const FVector& X, const FVector& Z) { return FTransform(FRotationMatrix::MakeFromXZ(X, Z).ToQuat(), At); }
	static FVector Flat(const FVector& V, const FVector& N, const FVector& Else) { const FVector F = V - N * (V | N); return F.SizeSquared() > 0.01 ? F.GetSafeNormal() : Else; }
}

USeekerArmoryComponent::USeekerArmoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	// Hard references, so a packaged build carries the meshes. Missing ones leave the trial quiver on screen.
	for (const TCHAR* Name : SeekerArmory::Names)
	{
		const FString Path = FString::Printf(TEXT("%s%s.SM_Armory_%s"), SeekerArmory::Root, Name, Name); // the finder keeps only a pointer to it
		ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Found(*Path, LOAD_Quiet | LOAD_NoWarn);
		Meshes.Add(Found.Get());
	}
}

void USeekerArmoryComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	// Leaves go before the plate that carries them.
	for (int32 I = Parts.Num() - 1; I >= 0; --I) if (Parts[I]) Parts[I]->DestroyComponent();
	Parts.Reset();
	if (OldQuiver) OldQuiver->SetVisibility(true);
	OldQuiver = nullptr;
	Driver = nullptr;
	Kit = nullptr;
	bPlaced = false;
	bTried = true;
	Super::EndPlay(Reason);
}

void USeekerArmoryComponent::FSway::Step(float Goal, float Speed, float Damping, float Dt)
{
	const float F = 1 + 2 * Dt * Speed * Damping, H = Dt * Speed * Speed, D = 1 / (F + Dt * H);
	const float N = (F * X + Dt * V + Dt * H * Goal) * D;
	V = (V + H * (Goal - X)) * D;
	X = N;
	if (FMath::Abs(X - Goal) < 0.0015f && FMath::Abs(V) < 0.03f) Snap(Goal);
}

/** A bone's place in mesh space in the bind pose. */
FTransform USeekerArmoryComponent::Bind(FName Bone) const
{
	const FReferenceSkeleton& Ref = Driver->GetSkeletalMeshAsset()->GetRefSkeleton();
	FTransform Out = FTransform::Identity;
	for (int32 I = Ref.FindBoneIndex(Bone); I != INDEX_NONE; I = Ref.GetParentIndex(I)) Out = Out * Ref.GetRefBonePose()[I];
	return Out;
}

UStaticMeshComponent* USeekerArmoryComponent::Hang(int32 Piece, USceneComponent* Parent, FName Bone)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), UStaticMeshComponent::StaticClass(), FName(*FString::Printf(TEXT("Armory%s"), SeekerArmory::Names[Piece]))), RF_Transient);
	C->SetStaticMesh(Meshes[Piece]);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->bAffectDistanceFieldLighting = false; // small and always moving: not worth a place in the distance fields of twenty players
	C->SetCastShadow(Piece != SeekerArmory::Strut && Piece != SeekerArmory::Grip); // both stand in the plate's own shadow
	C->SetupAttachment(Parent, Bone);
	C->RegisterComponent();
	Parts[Piece] = C;
	return C;
}

/** Puts everything on, the first time a client presents it. By then the character has hung its trial gear. */
void USeekerArmoryComponent::SetCarried(bool bSpear, bool bBow)
{
	bShieldCarried = bSpear;
	bQuiverCarried = bBow;
	if (!Driver) return;
	using namespace SeekerArmory;
	if (Parts[Plate]) Parts[Plate]->SetHiddenInGame(!bSpear, true);
	if (Parts[Bracket]) Parts[Bracket]->SetHiddenInGame(!bSpear);
	if (Parts[Quiver]) Parts[Quiver]->SetHiddenInGame(!bBow);
}

bool USeekerArmoryComponent::Dress()
{
	using namespace SeekerArmory;
	if (bTried) return Driver != nullptr;
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || !HasBegunPlay()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return false;
	USkeletalMeshComponent* Body = Character->GetMesh();
	if (!Body || !Body->GetSkeletalMeshAsset()) return false;
	for (int32 I = 0; I < Num; ++I)
	{
		// Assets imported after this editor session started are missing from the class defaults.
		if (!Meshes.IsValidIndex(I)) Meshes.SetNum(Num);
		if (!Meshes[I]) Meshes[I] = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s%s.SM_Armory_%s"), Root, Names[I], Names[I]), nullptr, LOAD_Quiet | LOAD_NoWarn);
		if (!Meshes[I])
		{
			UE_LOG(LogCalyx, Warning, TEXT("SM_Armory_%s is missing. Run scripts/armory_import.py. The Seeker goes without shield and quiver."), Names[I]);
			return false;
		}
	}
	for (const FName Bone : { ArmBone, HandBone, BackBone, QuiverBone })
		if (Body->GetBoneIndex(Bone) == INDEX_NONE)
		{
			UE_LOG(LogCalyx, Warning, TEXT("The armory needs Manny's bone %s."), *Bone.ToString());
			return false;
		}
	Driver = Body;
	Kit = GetOwner()->FindComponentByClass<UWeaverKitComponent>();
	Parts.SetNum(Num);
	MountOnArm = Posed(MountAt, MountOut, MountUp).GetRelativeTransform(Bind(ArmBone));
	StowOnBack = Posed(StowAt, FVector(0, -1, 0), StowUp).GetRelativeTransform(Bind(BackBone));

	Hang(Bracket, Driver, ArmBone)->SetRelativeTransform(MountOnArm);
	Hang(Plate, Driver, ArmBone);
	for (const FHinge& H : Hinges) Hang(LeafL + int32(&H - Hinges), Parts[H.Parent])->SetRelativeLocation(H.At);
	Hang(Strut, Parts[Plate])->SetVisibility(false);
	Hang(Grip, Parts[Plate])->SetVisibility(false);

	// The new quiver takes the trial one's place exactly. Her enamel trim was made to lie on it.
	TInlineComponentArray<UStaticMeshComponent*> Gear(GetOwner());
	for (UStaticMeshComponent* Piece : Gear) if (Piece->GetFName() == FName(TEXT("Quiver"))) OldQuiver = Piece;
	if (OldQuiver)
	{
		Hang(Quiver, OldQuiver->GetAttachParent(), OldQuiver->GetAttachSocketName())->SetRelativeTransform(OldQuiver->GetRelativeTransform());
		OldQuiver->SetVisibility(false);
	}
	else Hang(Quiver, Driver, QuiverBone)->SetRelativeTransform(Posed(FVector(-7, -15, 112), FVector(0, -1, 0), FVector(-0.45, 0, 0.9)).GetRelativeTransform(Bind(QuiverBone)));
	SetCarried(bShieldCarried, bQuiverCarried);
	return true;
}

void USeekerArmoryComponent::Present(float DeltaSeconds, bool bBow, bool bGuarding, float Charge01, float Shield01, float SwapTime)
{
	using namespace SeekerArmory;
	if (!Dress()) return;
	bGuarding &= !bBow;
	bool bWorn = false; // open along the forearm while she does not guard
#if !UE_BUILD_SHIPPING
	bWorn = CalyxTrial::Now.bWorn && !bBow;
#endif
	const bool bGuards = Kit && Kit->AreGuardsWorn(), bSeen = Parts[Plate]->WasRecentlyRendered(0.25f) || Parts[Quiver]->WasRecentlyRendered(0.25f);
	const uint8 Asked = uint8(bBow) | uint8(bGuarding) << 1 | uint8(bGuards) << 2 | uint8(bWorn) << 3;
	Charge01 = FMath::Clamp(Charge01, 0.f, 1.f);
	// Out of sight the shield goes straight to where it belongs, once.
	const bool bSnap = !bPlaced || !bSeen;
	if (bSnap && bPlaced && Asked == Settled) { Charge = Charge01; Pulse = 0; return; }

	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f), Back = bBow ? 1.f : 0.f;
	if (bSnap)
	{
		Stow = Back;
		Raise.Snap(bGuarding);
		Open.Snap(bGuarding || bWorn);
		Charge = Charge01;
		Pulse = 0;
	}
	else
	{
		// Folded before it leaves the arm, home before it opens: swivel, then unfold, and the same in reverse.
		if (Open.X < 0.3f && !(SwapTime >= 0 && SwapTime < 0.04f)) Stow = FMath::FInterpConstantTo(Stow, Back, Dt, 1 / 0.3f);
		const bool bUp = bGuarding && Stow <= 0;
		Raise.Step(bUp || (Open.X > 0.45f && !bWorn) ? 1.f : 0.f, 38.f, 1.f, Dt);
		Open.Step((bUp && Raise.X > 0.3f) || (bWorn && Stow <= 0) ? 1.f : 0.f, 34.f, 0.6f, Dt);
		if (Charge01 > Charge + 0.05f && Pulse < 0.5f) Pulse = 1; // a caught blow runs out through the plates
		Charge = FMath::FInterpTo(Charge, Charge01, Dt, 12.f);
		Pulse = FMath::FInterpConstantTo(Pulse, 0.f, Dt, 2.4f);
	}
	Light(0, Charge);
	Light(1, FMath::Clamp(Shield01, 0.f, 1.f));
	Light(2, FMath::Clamp(Open.X, 0.f, 1.f));
	Light(3, Pulse);

	// Folded on the arm or the back it simply rides its bone. Only a raised or moving shield follows the hand.
	const bool bRest = Stow == Back && !bGuarding && Raise.X == 0 && Open.X == (bWorn ? 1.f : 0.f);
	if (bRest && Settled == Asked) return;
	TurnLeaves();
	PlaceShield(Clear + (bGuards ? ClearGuards : 0.f) + Kick * 4 * FMath::Clamp(Open.X, 0.f, 1.f) * (1 - FMath::Clamp(Open.X, 0.f, 1.f)));
	bPlaced = true;
	Settled = bRest || bSnap ? Asked : 0xFF;
}

/** Everything here is in the mesh's own space, from the last finished pose. Attached to the nearer bone, the shield still moves with this frame's. */
void USeekerArmoryComponent::PlaceShield(float Clearance)
{
	using namespace SeekerArmory;
	const FTransform ArmAt = Driver->GetSocketTransform(ArmBone, RTS_Component), BackAt = Driver->GetSocketTransform(BackBone, RTS_Component), Hand = Driver->GetSocketTransform(HandBone, RTS_Component);
	const FTransform Mount = MountOnArm * ArmAt;
	const FVector Out = Mount.GetUnitAxis(EAxis::X), Along = -Mount.GetUnitAxis(EAxis::Z), Seat = Mount.GetLocation();

	// A guarding fist closes on an upright bar: the back of the hand is the shield's face and the thumb its top.
	const float Up01 = FMath::Clamp(Raise.X, 0.f, 1.f);
	FVector FaceTo = Hand.GetUnitAxis(EAxis::Y), Thumb = -Hand.GetUnitAxis(EAxis::Z);
#if !UE_BUILD_SHIPPING
	if (!CalyxTrial::Now.Face.IsZero()) { FaceTo = Hand.TransformVectorNoScale(CalyxTrial::Now.Face); Thumb = Hand.TransformVectorNoScale(CalyxTrial::Now.Top); } // a clip on trial: as it was recorded
#endif
	const FVector Ride = (Out + Along * RideLean).GetSafeNormal();
	const FVector Face = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Ride, FaceTo), Up01).RotateVector(Ride);
	// Far enough out that the plate clears elbow and fist, whichever way it faces.
	const double Slide = FMath::Lerp(RideSlide, RaisedSlide, Up01), Lean = Along | Face, Stand = FMath::Max(ReachHand * Lean, -ReachElbow * Lean) - Slide * Lean + Clearance;
	const FVector Top = Flat(Thumb, Face, Flat(FVector::UpVector, Face, Out)), Rest = Flat(-Along, Face, Top);
	const double Swivel = FMath::Atan2((Rest ^ Top) | Face, Rest | Top);
	FTransform OnArm = Posed(Seat + Along * Slide + Face * Stand, Face, FQuat(Face, Swivel * Up01).RotateVector(Rest));

#if !UE_BUILD_SHIPPING
	OnArm.SetScale3D(CalyxTrial::Now.ShieldSize);
#endif
	FTransform At = OnArm;
	if (Stow > 0)
	{
		const float K = FMath::SmoothStep(0.f, 1.f, Stow);
		const FTransform OnBack = StowOnBack * BackAt;
		At.SetRotation(FQuat::Slerp(OnArm.GetRotation(), OnBack.GetRotation(), K));
		At.SetLocation(FMath::Lerp(OnArm.GetLocation(), OnBack.GetLocation(), K) + StowArc * FMath::Sin(K * UE_PI));
	}
	const FName Bone = Stow < 0.5f ? ArmBone : BackBone;
	UStaticMeshComponent* Shield = Parts[Plate];
	if (Shield->GetAttachSocketName() != Bone) Shield->AttachToComponent(Driver, FAttachmentTransformRules::KeepRelativeTransform, Bone);
	Shield->SetRelativeTransform(At.GetRelativeTransform(Stow < 0.5f ? ArmAt : BackAt));

	// The sprung post from the bracket, and the bar that runs back to the fist.
	const FVector Socket = Seat + Out * SocketOut, Gap = At.TransformPosition(FVector(-HubDepth, 0, 0)) - Socket;
	const double Length = Gap.Size();
	const bool bStrut = Stow <= 0 && Length > 0.5 && Length < LongestStrut;
	if (Parts[Strut]->IsVisible() != bStrut) Parts[Strut]->SetVisibility(bStrut);
	if (bStrut)
	{
		FTransform Post = Posed(Socket, Gap / Length, At.GetUnitAxis(EAxis::Z));
		Post.SetScale3D(FVector(Length / StrutLength, 1, 1));
		Post = Post.GetRelativeTransform(At);
		Parts[Strut]->SetRelativeTransform(Post);
	}
	const bool bGrip = Stow <= 0 && Up01 > 0.5f;
	if (Parts[Grip]->IsVisible() != bGrip) Parts[Grip]->SetVisibility(bGrip);
	if (bGrip)
	{
		const FVector Fist = At.InverseTransformPosition(Hand.TransformPosition(FVector(8.5, -3, 0))); // the middle of a closed left hand
		Parts[Grip]->SetRelativeTransform(FTransform(FQuat::Identity, Fist, FVector(FMath::Clamp((-Fist.X - 0.4) / GripLength, 0.5, 1.8), 1, 1)));
	}
}

void USeekerArmoryComponent::TurnLeaves()
{
	using namespace SeekerArmory;
	if (LeavesAt == Open.X) return;
	LeavesAt = Open.X;
	for (const FHinge& H : Hinges)
	{
		// Past the stop a leaf gives a little, then settles.
		const float T = (Open.X - H.Delay) / 0.7f, S = T > 1 ? 1 + (T - 1) * 0.35f : FMath::SmoothStep(0.f, 1.f, T);
		Parts[LeafL + int32(&H - Hinges)]->SetRelativeRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(H.Swing * S)));
	}
}

/** Sent as custom primitive data, so every shield shares one material and the renderer can draw them together. */
void USeekerArmoryComponent::Light(int32 Slot, float Value)
{
	if (FMath::Abs(Lit[Slot] - Value) < 0.004f && (Value > 0) == (Lit[Slot] > 0)) return;
	Lit[Slot] = Value;
	for (int32 I = SeekerArmory::Plate; I <= SeekerArmory::TipR; ++I) Parts[I]->SetCustomPrimitiveDataFloat(Slot, Value);
}
