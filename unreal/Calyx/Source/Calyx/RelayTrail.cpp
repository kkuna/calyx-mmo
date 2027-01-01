// The browser game's relay trail (relay.ts buildRelay and buildBeacons) on the meshes exported from it.
#include "RelayTrail.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxProfileComponent.h"
#include "RelayLandmark.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/ColorVertexBuffer.h"
#include "StaticMeshComponentLODInfo.h"
#include "StaticMeshResources.h"

namespace RelayTrailDetail
{
TArray<TWeakObjectPtr<URelayTrailComponent>> Live;

float Ease(float From, float To, float Rate, float Dt) { return FMath::Lerp(From, To, 1 - FMath::Exp(-Rate * Dt)); }

/** Gives one unregistered component its own vertex colours. False if the mesh's own cannot be read here and Pick needs them. */
bool Paint(UStaticMeshComponent* C, const UStaticMesh* Mesh, int32 Slot, bool bReads, TFunctionRef<FColor(const FColor&)> Pick)
{
	const FStaticMeshRenderData* Data = Mesh->GetRenderData();
	const int32 Levels = Data ? Data->LODResources.Num() : 0;
	if (Levels == 0) return false;
	for (int32 L = 0; bReads && L < Levels; ++L)
	{
		const FColorVertexBuffer& Source = Data->LODResources[L].VertexBuffers.ColorVertexBuffer;
		if (!Source.GetVertexData() || (int32)Source.GetNumVertices() != Data->LODResources[L].GetNumVertices()) return false;
	}
	C->SetLODDataCount(Levels, Levels);
	for (int32 L = 0; L < Levels; ++L)
	{
		const FStaticMeshLODResources& Level = Data->LODResources[L];
		const int32 Count = Level.GetNumVertices();
		TArray<FColor> Colors;
		Colors.Init(FColor::White, Count);
		if (bReads) for (int32 V = 0; V < Count; ++V) Colors[V] = Level.VertexBuffers.ColorVertexBuffer.VertexColor(V);
		for (const FStaticMeshSection& Section : Level.Sections)
		{
			if (Slot != INDEX_NONE && Section.MaterialIndex != Slot) continue;
			for (int32 V = (int32)Section.MinVertexIndex; V <= (int32)Section.MaxVertexIndex && V < Count; ++V) Colors[V] = Pick(Colors[V]);
		}
		FColorVertexBuffer* Buffer = new FColorVertexBuffer; // the component's LOD entry owns and releases it
		Buffer->InitFromColorArray(Colors);
		C->LODData[L].OverrideVertexColors = Buffer;
		BeginInitResource(Buffer);
	}
	return true;
}
/** M_RelayGlow reads light from vertex colour over 2.4. */
FColor Stored(float R, float G, float B) { return FLinearColor(R / 2.4f, G / 2.4f, B / 2.4f).ToFColor(true); }
}

URelayTrailComponent::URelayTrailComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics; // after everyone has moved
	Meshes.SetNum(PieceCount);
	Lights.SetNum(PieceCount);
}

void URelayTrailComponent::OnRegister() { Super::OnRegister(); RelayTrailDetail::Live.AddUnique(this); }
void URelayTrailComponent::OnUnregister() { RelayTrailDetail::Live.Remove(this); Super::OnUnregister(); }

URelayTrailComponent* URelayTrailComponent::Find(const UWorld* World)
{
	for (const TWeakObjectPtr<URelayTrailComponent>& Trail : RelayTrailDetail::Live) if (Trail.IsValid() && World && Trail->GetWorld() == World) return Trail.Get();
	return nullptr;
}

// ---------------------------------------------------------------- building

UStaticMeshComponent* URelayTrailComponent::AddMesh(AActor* Owner, UStaticMesh* Mesh, const FTransform& Where, bool bShadow, bool bMoves, bool bAmber)
{
	if (!Mesh) return nullptr;
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
	C->SetStaticMesh(Mesh);
	// Woken beacons turn amber. The seed is the brighter of the two turquoises and keeps its lead.
	if (bAmber && !RelayTrailDetail::Paint(C, Mesh, Mesh->GetMaterialIndex(TEXT("glow")), true, [](const FColor& Was) { return Was.R > 100 ? RelayTrailDetail::Stored(2.3f, 1.f, 0.17f) : RelayTrailDetail::Stored(1.6f, 0.46f, 0.035f); }))
	{
		C->DestroyComponent();
		return nullptr;
	}
	C->SetupAttachment(Owner->GetRootComponent());
	C->SetUsingAbsoluteLocation(true);
	C->SetUsingAbsoluteRotation(true);
	C->SetUsingAbsoluteScale(true);
	C->SetMobility(bMoves ? EComponentMobility::Movable : EComponentMobility::Static);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	if (!bShadow) C->SetAffectDistanceFieldLighting(false);
	C->SetWorldPositionOffsetDisableDistance(6500); // cloth and creepers hold still beyond this
	C->SetRelativeTransform(Where);
	if (bAmber) C->SetVisibility(false);
	C->RegisterComponent();
	return C;
}

void URelayTrailComponent::Take(ERelayPiece Piece, int32 Offset, UStaticMeshComponent* Mesh)
{
	if (!Mesh || !Mesh->GetStaticMesh()) return;
	const int32 Index = (int32)Piece + Offset;
	Meshes[Index] = Mesh;
	for (const TCHAR* Slot : { TEXT("glow"), TEXT("beam") })
	{
		const int32 Material = Mesh->GetStaticMesh()->GetMaterialIndex(Slot);
		UMaterialInterface* Source = Material == INDEX_NONE ? nullptr : Mesh->GetStaticMesh()->GetMaterial(Material);
		if (!Source) continue;
		Lights[Index] = UMaterialInstanceDynamic::Create(Source, this);
		Mesh->SetMaterial(Material, Lights[Index]);
	}
}

FVector URelayTrailComponent::OnRing(float Degrees, float Radius, float Front) const
{
	const float A = FMath::DegreesToRadians(Degrees); // 0 is the viewer's right, 90 the crown
	return Relay.TransformPosition(FVector(Front, -FMath::Cos(A) * Radius, RingHeight + FMath::Sin(A) * Radius));
}

void URelayTrailComponent::Setup(const FTransform& InRelay, float RingCentre, float InGlow, TArray<FBeacon> InBeacons, bool bRender)
{
	AActor* Owner = GetOwner();
	Relay = InRelay;
	RingHeight = RingCentre;
	Glow = InGlow;
	Beacons = MoveTemp(InBeacons);
	check(Beacons.Num() == 3);
	for (const FBeacon& B : Beacons) Feet.Add(B.Foot);
	if (!bRender) return;

	auto Load = [](const TCHAR* Path) { return LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet); };
	if (UStaticMesh* Beam = Load(TEXT("/Game/Hunt/Relay/Meshes/SM_RelayBeam.SM_RelayBeam")))
	{
		// The beacons' shaft drawn out to 36 m, rising from the seed. Its foot ripple lands underground.
		FTransform Tower = FTransform(FRotator::ZeroRotator, FVector(0, 0, 255 - 152 * 7.8), FVector(2.6, 2.6, 7.8)) * Relay;
		Take(ERelayPiece::Tower, 0, AddMesh(Owner, Beam, Tower, false, false));
		// Shockwaves are the same mesh pressed flat, so only the ripple shows.
		Take(ERelayPiece::BeaconWave, 0, AddMesh(Owner, Beam, FTransform(Feet[0]), false, true));
		Take(ERelayPiece::RelayWave, 0, AddMesh(Owner, Beam, FTransform(Relay.GetLocation()), false, true));
		for (ERelayPiece Piece : { ERelayPiece::Tower, ERelayPiece::BeaconWave, ERelayPiece::RelayWave }) Show(Part(Piece), false);
	}

	FRandomStream Random(616);
	for (int32 I = 0; I < RelaySparks + BeaconSparks + Glints; ++I)
	{
		const float X = Random.FRand(), Y = Random.FRand(), Z = Random.FRand();
		Seeds.Add(FVector(X, Y, Z));
	}
	SparkAt.Init(FTransform(FQuat::Identity, Relay.GetLocation(), FVector(0.001)), RelaySparks + BeaconSparks);
	if (UStaticMesh* Chip = Load(TEXT("/Game/Hunt/Hound/Meshes/SM_Hound_Spark.SM_Hound_Spark")))
	{
		// Amber sparks are the hound's, drawn together.
		Sparks = NewObject<UInstancedStaticMeshComponent>(Owner);
		Sparks->SetupAttachment(Owner->GetRootComponent());
		Sparks->SetMobility(EComponentMobility::Movable);
		Sparks->SetStaticMesh(Chip);
		Sparks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Sparks->SetCanEverAffectNavigation(false);
		Sparks->SetCastShadow(false);
		Sparks->SetAffectDistanceFieldLighting(false);
		Sparks->SetVisibility(false);
		Sparks->RegisterComponent();
		Sparks->AddInstances(SparkAt, false, true);
		// Turquoise glints use the same chip under the relay's own light, which was not built for instancing.
		if (UMaterialInterface* Light = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			GlintLight = UMaterialInstanceDynamic::Create(Light, this);
			GlintLight->SetScalarParameterValue(TEXT("Glow"), Glow * 1.6f);
			for (int32 I = 0; I < Glints; ++I)
			{
				UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
				C->SetStaticMesh(Chip);
				RelayTrailDetail::Paint(C, Chip, INDEX_NONE, false, [](const FColor&) { return RelayTrailDetail::Stored(0.4f, 1.7f, 1.9f); });
				C->SetupAttachment(Owner->GetRootComponent());
				C->SetMobility(EComponentMobility::Movable);
				C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				C->SetCanEverAffectNavigation(false);
				C->SetCastShadow(false);
				C->SetAffectDistanceFieldLighting(false);
				C->SetMaterial(0, GlintLight);
				C->SetVisibility(false);
				C->RegisterComponent();
				GlintMeshes.Add(C);
			}
		}
	}

	auto Lamp = [Owner](const FVector& At, float Radius)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
		L->SetupAttachment(Owner->GetRootComponent());
		L->SetMobility(EComponentMobility::Movable);
		L->IntensityUnits = ELightUnits::Candelas;
		L->SetIntensity(40.f);
		L->SetLightColor(FLinearColor(0.12f, 0.85f, 1.f));
		L->SetAttenuationRadius(Radius);
		L->SetCastShadows(false);
		L->RegisterComponent();
		L->SetWorldLocation(At);
		return L;
	};
	Well = Lamp(Relay.TransformPosition(FVector(60, 0, 255)), 950.f);
	Crest = Lamp(OnRing(215, 620, 150), 700.f);
	Crest->SetVisibility(false);
	Animate(0, FRelayTrailRun());
}

// ---------------------------------------------------------------- players

void URelayTrailComponent::TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function)
{
	Super::TickComponent(Dt, Type, Function);
	Players.RemoveAll([](const FPlayer& P) { return !P.Who.IsValid(); });
	const APlayerController* First = nullptr;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!PC || !PC->IsLocalController()) continue;
		const APawn* Pawn = PC->GetPawn();
		const ACalyxCharacter* Seeker = Cast<ACalyxCharacter>(Pawn);
		const UCalyxProfileComponent* Profile = Seeker ? Seeker->Profile.Get() : nullptr;
		// The controller survives a return to the character list. A preview never visits a beacon.
		if (Profile && !Profile->AllowsPlay())
		{
			Players.RemoveAll([PC](const FPlayer& P) { return P.Who == PC; });
			continue;
		}
		if (!Pawn) continue;
		if (!First) First = PC;
		const int32 Slot = Profile && Profile->Playing() ? Profile->LocalSlot() : INDEX_NONE;
		FPlayer* Player = Players.FindByPredicate([PC](const FPlayer& P) { return P.Who == PC; });
		if (!Player) { Player = &Players.AddDefaulted_GetRef(); Player->Who = PC; }
		if (Player->Slot != Slot) { Player->Run.Reset(); Player->Slot = Slot; }
		Player->Run.Advance(Dt);
		const int32 Woken = Player->Run.Visit(Feet, Pawn->GetActorLocation() - FVector(0, 0, Pawn->GetSimpleCollisionHalfHeight()));
		for (int32 I = 0; I < Beacons.Num(); ++I)
			if (Woken & (1 << I)) UE_LOG(LogCalyx, Display, TEXT("Relay trail: %s awake, %d of %d"), *Beacons[I].Name, Player->Run.Awakened, Beacons.Num());
	}
	if (!Well) return;
	// The world is drawn once, so it answers the first local player.
	const FPlayer* Lead = Players.FindByPredicate([First](const FPlayer& P) { return First && P.Who == First; });
	Animate(Dt, Lead ? Lead->Run : FRelayTrailRun());
}

bool URelayTrailComponent::View(const APlayerController* PC, FCalyxTrailView& Out) const
{
	const FPlayer* Player = Players.FindByPredicate([PC](const FPlayer& P) { return P.Who == PC; });
	if (!Player) return false;
	const FRelayTrailRun& Run = Player->Run;
	const bool bWhole = Run.Awakened == Beacons.Num();
	if (!bWhole && !Beacons.IsValidIndex(Run.Target)) return false; // the frame after a restart
	Out.Awakened = Run.Awakened;
	Out.Goal = bWhole ? Relay.TransformPosition(FVector(0, 0, RingHeight)) : Beacons[Run.Target].Eye;
	Out.GoalName = bWhole ? FString(TEXT("Free roam")) : Beacons[Run.Target].Name;
	Out.Pulse = Run.Pulse();
	return true;
}

void URelayTrailComponent::Restart(const APlayerController* PC)
{
	if (FPlayer* Player = Players.FindByPredicate([PC](const FPlayer& P) { return P.Who == PC; })) Player->Run.Reset();
}

// ---------------------------------------------------------------- light

void URelayTrailComponent::Dial(ERelayPiece Piece, int32 Offset, float Value)
{
	if (UMaterialInstanceDynamic* Light = Lights[(int32)Piece + Offset]) Light->SetScalarParameterValue(TEXT("Glow"), Value);
}
void URelayTrailComponent::Show(USceneComponent* What, bool bShow)
{
	if (What && What->GetVisibleFlag() != bShow) What->SetVisibility(bShow);
}

void URelayTrailComponent::Animate(float Dt, const FRelayTrailRun& Run)
{
	const float Time = GetWorld()->GetTimeSeconds();
	const bool bWhole = Run.Awakened == 3;
	SinceStep = FMath::Min(SinceStep + Dt, 1000.f);
	SinceWhole = bWhole ? FMath::Min(SinceWhole + Dt, 1000.f) : 1000.f;
	for (float& B : Burst) B = FMath::Min(B + Dt, 1000.f);
	for (int32 I = 0; I < 3; ++I)
	{
		const int32 Bit = 1 << I;
		if (!(Run.Mask & Bit)) { Burst[I] = 1000; continue; }
		if (Shown & Bit) continue;
		Burst[I] = SinceStep = 0;
		Last = I;
		if (bWhole) SinceWhole = 0;
	}
	if (!Run.Mask) SinceStep = 1000;
	Shown = Run.Mask;

	// Each beacon wakes one more part of the relay, and the ring answers from across the creek. The third wakes it all.
	Level = RelayTrailDetail::Ease(Level, Run.Awakened / 3.f, 1.6f, Dt);
	PlinthLevel = RelayTrailDetail::Ease(PlinthLevel, Run.Awakened >= 1, 1.8f, Dt);
	ArmatureLevel = RelayTrailDetail::Ease(ArmatureLevel, Run.Awakened >= 2, 1.8f, Dt);
	Lit = RelayTrailDetail::Ease(Lit, bWhole, bWhole ? 1.1f : 3.5f, Dt);
	const float Breath = 0.5f + 0.5f * FMath::Sin(Time * 1.15f), Surge = FMath::Exp(-SinceWhole * 1.1f), Answer = FMath::Exp(-SinceStep * 1.8f);
	Dial(ERelayPiece::Ring, 0, Glow * (0.97f + 0.06f * Breath + 0.85f * Level + 0.5f * Answer + 1.6f * Surge));
	Dial(ERelayPiece::Plinth, 0, Glow * (1.f + 0.9f * PlinthLevel + 0.5f * Answer + 1.6f * Surge));
	Dial(ERelayPiece::Armature, 0, Glow * (0.9f + 0.2f * Breath + 0.9f * ArmatureLevel + 0.5f * Answer + 1.6f * Surge));
	if (UStaticMeshComponent* Arms = Part(ERelayPiece::Armature))
		Arms->AddLocalRotation(FRotator(0, 0, FMath::RadiansToDegrees(0.05f + 0.3f * Level + 1.6f * Surge) * Dt)); // about the ring's axis
	if (Well) Well->SetIntensity(40.f * (1 + 0.8f * Level + 0.8f * Answer + 5.f * Surge));

	// A light runs up the sound half of the ring and over the crown to the break.
	const float Run01 = SinceWhole / 1.9f;
	Show(Crest, Run01 < 1);
	if (Crest && Run01 < 1)
	{
		Crest->SetWorldLocation(OnRing(FMath::Lerp(215.f, 79.f, FMath::InterpEaseInOut(0.f, 1.f, Run01, 1.6f)), 620, 150));
		Crest->SetIntensity(260.f * FMath::Sin(PI * Run01));
	}

	for (int32 I = 0; I < 3; ++I)
	{
		const bool bOn = (Run.Mask & (1 << I)) != 0;
		Warm[I] = RelayTrailDetail::Ease(Warm[I], bOn, 5.f, Dt);
		const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * 2.2f + I * 1.9f), Flash = FMath::Exp(-Burst[I] * 3.2f);
		// Turquoise dims, amber takes over at the darkest moment and the flash carries it up. A reset runs this backwards.
		const bool bAmber = Warm[I] > 0.5f && Part(ERelayPiece::Amber, I);
		const float Dip = Part(ERelayPiece::Amber, I) ? FMath::Abs(2 * Warm[I] - 1) : 1.f;
		Show(Part(ERelayPiece::Amber, I), bAmber);
		Show(Part(ERelayPiece::Beacon, I), !bAmber);
		Dial(bAmber ? ERelayPiece::Amber : ERelayPiece::Beacon, I, Glow * ((0.9f + 0.35f * Pulse) * Dip + 1.8f * Flash * Warm[I]));
		// The shaft marks a sleeping beacon. It swells once, then thins away.
		const float Shaft = (1 - Warm[I]) * (0.85f + 0.3f * Pulse) + 1.4f * Flash * (1 - Flash);
		Show(Part(ERelayPiece::Shaft, I), Shaft > 0.01f);
		Dial(ERelayPiece::Shaft, I, Glow * Shaft);
	}
	const float TowerLight = 1.1f * Lit + 1.3f * Surge * FMath::Min(1.f, SinceWhole * 3);
	Show(Part(ERelayPiece::Tower), TowerLight > 0.01f);
	Dial(ERelayPiece::Tower, 0, Glow * TowerLight);

	auto Wave = [this](ERelayPiece Piece, float T, const FVector& At, float Metres, float Strength)
	{
		UStaticMeshComponent* Ripple = Part(Piece);
		Show(Ripple, T < 1);
		if (!Ripple || T >= 1) return;
		Ripple->SetWorldTransform(FTransform(FQuat::Identity, At, FVector(Metres / 1.26, Metres / 1.26, 0.02)));
		Dial(Piece, 0, Glow * Strength);
	};
	const float B = FMath::Min(1.f, Burst[Last] / 0.9f), R = FMath::Min(1.f, SinceWhole / 1.9f);
	Wave(ERelayPiece::BeaconWave, B, Feet[Last] + FVector(0, 0, 25), 0.6f + 5.2f * (1 - FMath::Pow(1 - B, 3.f)), 3.6f * (1 - B));
	Wave(ERelayPiece::RelayWave, R, Relay.TransformPosition(FVector(0, 0, 75)), 1.6f + 17.f * (1 - FMath::Pow(1 - R, 2.4f)), 3.4f * FMath::Pow(1 - R, 1.4f));
	AnimateSparks(Time, Surge);
}

/** Embers spiral out of the dais and through the ring while it is awake. A few lift off each beacon as it wakes. */
void URelayTrailComponent::AnimateSparks(float Time, float Surge)
{
	const bool bRelay = Lit > 0.01f, bBeacon = Burst[Last] < 1.5f;
	Show(Sparks, bRelay || bBeacon);
	auto Spiral = [this, Time](const FVector& Seed, FVector& At, float& Size)
	{
		const float Life = FMath::Frac(Seed.X + Time * (0.045f + 0.05f * Seed.Z)), Turn = Seed.Y * 2 * PI + Life * (2.2f + 2 * Seed.Z) + Time * 0.12f;
		const float Out = 100 * (FMath::Lerp(3.7f, 1.1f, FMath::SmoothStep(0.f, 0.45f, Life)) + 3.1f * Seed.Z * FMath::SmoothStep(0.35f, 1.f, Life));
		At = Relay.TransformPosition(FVector(FMath::Sin(Turn) * Out * 0.55f, -FMath::Cos(Turn) * Out, 60 + 1550 * Life));
		Size = Lit * FMath::SmoothStep(0.f, 0.08f, Life) * (1 - FMath::SmoothStep(0.6f, 1.f, Life)) * (0.65f + 0.35f * FMath::Sin(Time * 4 + Seed.Y * 40));
	};
	if (Sparks && (bRelay || bBeacon))
	{
		for (int32 I = 0; I < SparkAt.Num(); ++I)
		{
			const FVector& Seed = Seeds[I];
			FVector At;
			float Size = 0;
			if (I < RelaySparks) { Spiral(Seed, At, Size); Size *= 7; }
			else
			{
				const float T = Burst[Last] / (0.9f + 0.6f * Seed.Z), A = 2 * PI * Seed.Y, Scale = Beacons[Last].Scale;
				At = Beacons[Last].Foot + FVector(FMath::Cos(A), FMath::Sin(A), 0) * (45 + 70 * T) * Scale + FVector(0, 0, (40 + 260 * Seed.X * T * (2 - T)) * Scale);
				if (T < 1) Size = 5 * FMath::Sin(PI * FMath::Sqrt(T));
			}
			SparkAt[I].SetLocation(At);
			SparkAt[I].SetScale3D(FVector(FMath::Max(Size, 0.001f)));
		}
		Sparks->BatchUpdateInstancesTransforms(0, SparkAt, true, true, true);
	}
	// Glints race up both halves with the surge, then join the spiral.
	const float Race = SinceWhole / 1.7f, Join = FMath::SmoothStep(0.75f, 1.5f, Race);
	for (int32 I = 0; I < GlintMeshes.Num(); ++I)
	{
		UStaticMeshComponent* C = GlintMeshes[I];
		Show(C, bRelay);
		if (!bRelay) continue;
		const FVector& Seed = Seeds[RelaySparks + BeaconSparks + I];
		FVector At;
		float Size = 0;
		Spiral(Seed, At, Size);
		if (Join < 1)
		{
			const float Along = FMath::Clamp(Race - 0.25f * Seed.X, 0.f, 1.f);
			const bool bLeft = I % 2 == 0;
			At = FMath::Lerp(OnRing(FMath::Lerp(bLeft ? 222.f : -42.f, bLeft ? 80.f : 59.f, Along), 560 + 210 * Seed.Y, 125 + 40 * Seed.Z), At, Join);
			Size = FMath::Lerp(1.2f * FMath::Min(1.f, Along * 6), Size, Join);
		}
		C->SetWorldLocation(At);
		C->SetWorldScale3D(FVector(FMath::Max(Size * 9 * (1 + 0.4f * Surge), 0.001f)));
	}
}
