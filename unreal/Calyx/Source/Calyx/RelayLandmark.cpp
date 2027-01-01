// The web client's relay, exported as it was built there. See design/relay.md, assets/relay/export_relay.ts and scripts/relay_import.py.
#include "RelayLandmark.h"
#include "ReachTraversal.h"
#include "Calyx.h"
#include "CollisionQueryParams.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "RelayTrail.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace RelayLandmark
{
// ---- placement, in world centimetres. Everything faces along its own +X.
/** Centre of the plinth's top. The ring's centre is RingCentre above it, so 720 here. */
const FVector Site(3900, 430, 120);
constexpr float SiteYaw = 198.f;
constexpr float RingCentre = 600.f; // authored; only changes with the exported mesh

/** On the plinth, At is measured from Site before SiteYaw and moves with the relay. In the meadow, Z settles on the ground. */
struct FPlace { const TCHAR* Mesh; bool bPlinth; FVector At; float Yaw, Scale; };
/** The one pennant, on the plinth. More of them out in the meadow read from Sunreach as stray flags that marked nothing. */
const FPlace Pennant = { TEXT("PennantB"), true, FVector(215, -355, 18), 0.f, 1.f };
/** The trail, in the order most people will meet it. Any order works. */
const FPlace Beacons[] = {
	{ TEXT("BeaconA"), false, FVector(1790, -1050, 0), 157.f, 1.25f }, // past the low wall, on the way to the creek
	{ TEXT("BeaconB"), false, FVector(2700, -190, 0), 177.f, 1.25f },  // on the near bank, in front of the ring's left foot
	{ TEXT("BeaconC"), true, FVector(358, 140, 18), 0.f, 1.f },        // the plinth's edge, beside the way up from the front
};
const TCHAR* const BeaconNames[] = { TEXT("Meadow"), TEXT("Creek bend"), TEXT("High terrace") };

/** Resting brightness of every inlay, seed and shaft. The trail multiplies it. */
constexpr float Glow = 3.5f;
/** A beacon's shaft is drawn only this near its stone. From further off, the town included, the shafts read as loose columns of light. */
constexpr float ShaftSeen = 1500.f;

FTransform Stand(const UWorld* World, const FPlace& P)
{
	FTransform Where(FRotator(0, P.Yaw, 0), P.At, FVector(P.Scale));
	if (P.bPlinth) return Where * FTransform(FRotator(0, SiteYaw, 0), Site);
	// A vertical trace here would hit the already-registered beacon's own collision.
	Where.SetLocation(FVector(P.At.X, P.At.Y, ReachTraversal::SurfaceZ(FVector2D(P.At))));
	return Where;
}
}

TArray<FVector> CalyxTrailBeacons(const UWorld* World)
{
	TArray<FVector> Out;
	for (const RelayLandmark::FPlace& P : RelayLandmark::Beacons) Out.Add(RelayLandmark::Stand(World, P).GetLocation());
	return Out;
}

bool GetCalyxTrailView(const APlayerController* PC, FCalyxTrailView& Out)
{
	const URelayTrailComponent* Trail = PC ? URelayTrailComponent::Find(PC->GetWorld()) : nullptr;
	return Trail && Trail->View(PC, Out);
}

void ResetCalyxTrail(const APlayerController* PC)
{
	if (URelayTrailComponent* Trail = PC ? URelayTrailComponent::Find(PC->GetWorld()) : nullptr) Trail->Restart(PC);
}

void BuildRelayLandmark(AActor* Owner)
{
	using namespace RelayLandmark;
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || !Owner->GetRootComponent())
	{
		UE_LOG(LogCalyx, Warning, TEXT("Relay: not built. %s has no root component or world."), *GetNameSafe(Owner));
		return;
	}

	// Keep the travel objectives available on headless clients. They use the
	// same beacon positions and visit rules without allocating any visuals.
	URelayTrailComponent* Trail = NewObject<URelayTrailComponent>(Owner);
	const FTransform Relay(FRotator(0, SiteYaw, 0), Site);
	TArray<URelayTrailComponent::FBeacon> Trailside;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Beacons); ++I)
	{
		const FTransform Where = Stand(World, Beacons[I]);
		Trailside.Add({ Where.GetLocation(), Where.TransformPosition(FVector(0, 0, 152)), BeaconNames[I], Beacons[I].Scale });
	}
	const bool bRender = !FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
	int32 Missing = 0;
	if (bRender)
	{
		auto Load = [&Missing](const TCHAR* Name)
		{
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Relay/Meshes/SM_Relay%s.SM_Relay%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Mesh) ++Missing;
			return Mesh;
		};
		Trail->Take(ERelayPiece::Plinth, 0, URelayTrailComponent::AddMesh(Owner, Load(TEXT("Plinth")), Relay, true, false));
		Trail->Take(ERelayPiece::Ring, 0, URelayTrailComponent::AddMesh(Owner, Load(TEXT("Ring")), Relay, true, false));
		URelayTrailComponent::AddMesh(Owner, Load(TEXT("Vines")), Relay, false, false);
		// The slender inner armature still turns. It casts no shadow, so the ring's shadow maps stay cached.
		Trail->Take(ERelayPiece::Armature, 0, URelayTrailComponent::AddMesh(Owner, Load(TEXT("Armature")), FTransform(FVector(0, 0, RingCentre)) * Relay, false, true));
		URelayTrailComponent::AddMesh(Owner, Load(Pennant.Mesh), Stand(World, Pennant), true, false);

		UStaticMesh* Beam = Load(TEXT("Beam"));
		for (int32 I = 0; I < UE_ARRAY_COUNT(Beacons); ++I)
		{
			const FTransform Where = Stand(World, Beacons[I]);
			UStaticMesh* Mesh = Load(Beacons[I].Mesh);
			Trail->Take(ERelayPiece::Beacon, I, URelayTrailComponent::AddMesh(Owner, Mesh, Where, true, false));
			Trail->Take(ERelayPiece::Amber, I, URelayTrailComponent::AddMesh(Owner, Mesh, Where, true, false, true));
			UStaticMeshComponent* Shaft = URelayTrailComponent::AddMesh(Owner, Beam, Where, false, false);
			if (Shaft) Shaft->SetCullDistance(ShaftSeen);
			Trail->Take(ERelayPiece::Shaft, I, Shaft);
		}
	}
	Trail->RegisterComponent();
	Trail->Setup(Relay, RingCentre, Glow, MoveTemp(Trailside), bRender);

	if (Missing)
	{
		UE_LOG(LogCalyx, Warning, TEXT("Relay: %d meshes missing. Run scripts/relay_import.py in the editor."), Missing);
	}
	else
	{
		UE_LOG(LogCalyx, Display, TEXT("Relay: standing at %s, beacons at %s"), *Site.ToCompactString(), *FString::JoinBy(CalyxTrailBeacons(World), TEXT(", "), [](const FVector& V) { return V.ToCompactString(); }));
	}
}
