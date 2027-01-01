#include "ReachNavigation.h"
#include "Calyx.h"
#include "CalyxValley.h"
#include "ReachTraversal.h"
#include "WestReach.h"
#include "CollisionQueryParams.h"
#include "Components/BrushComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Misc/CommandLine.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "TimerManager.h"
#include "WorldCollision.h"

#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavMesh/RecastNavMeshDataChunk.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

namespace ReachNavigation
{
namespace
{
const FCollisionResponseParams& StaticGroundResponse()
{
	static const FCollisionResponseParams Response = []()
	{
		FCollisionResponseParams Params(ECR_Ignore);
		Params.CollisionResponse.SetResponse(ECC_WorldStatic, ECR_Block);
		return Params;
	}();
	return Response;
}

const ARecastNavMesh* GetDefaultRecastNavMesh(const UNavigationSystemV1* NavSys)
{
	if (!NavSys)
	{
		return nullptr;
	}
	return Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance());
}

bool IsRecastReady(const UNavigationSystemV1* NavSys, const ARecastNavMesh* NavMesh)
{
	if (!NavSys || !NavMesh || NavSys->IsNavigationBuildingLocked())
	{
		return false;
	}
	if (!NavMesh->HasValidNavmesh() || NavMesh->GetNumActiveTiles() <= 0)
	{
		return false;
	}
	if (NavSys->GetNumRemainingBuildTasks() > 0 || NavSys->HasDirtyAreasQueued())
	{
		return false;
	}
	return true;
}

double ComputePolylineLength2D(const TArray<FVector>& Points)
{
	double Total = 0.0;
	for (int32 I = 1; I < Points.Num(); ++I)
	{
		Total += FVector::Dist2D(Points[I - 1], Points[I]);
	}
	return Total;
}

double MinDistanceToPoint2D(const TArray<FVector>& Points, const FVector2D& Obstacle)
{
	double Best = TNumericLimits<double>::Max();
	for (int32 I = 1; I < Points.Num(); ++I)
	{
		const FVector2D A(Points[I - 1].X, Points[I - 1].Y);
		const FVector2D B(Points[I].X, Points[I].Y);
		const FVector2D AB = B - A;
		const double LenSq = AB.SizeSquared();
		const double T = LenSq > KINDA_SMALL_NUMBER
			? FMath::Clamp(FVector2D::DotProduct(Obstacle - A, AB) / LenSq, 0.0, 1.0)
			: 0.0;
		const double Dist = FVector2D::Distance(Obstacle, A + AB * T);
		Best = FMath::Min(Best, Dist);
	}
	return Best;
}

struct FDiagnosticState
{
	TWeakObjectPtr<UWorld> World;
	float WaitElapsed = 0.f;
	bool bFinished = false;
};

FDiagnosticState& DiagnosticState()
{
	static FDiagnosticState State;
	return State;
}

// ---- the rest of the valley. Its tiles are built once, by check_navigation.py --bake, and laid round the ones the server builds itself
constexpr int32 OuterMagic = 0x314E5943; // CYN1

FString OuterPath() { return FPaths::ProjectContentDir() / TEXT("Hunt/Valley/ValleyNav.bin"); }

bool IsBaking()
{
	static const bool bBaking = FParse::Param(FCommandLine::Get(), TEXT("CalyxNavBake"));
	return bBaking;
}

/** Ground whose tiles the server always builds for itself. A tile here is a whole tile inside the bounds, so its edges match a baked one. */
FBox InnerBox() { return DefaultValleyBounds().ExpandBy(FVector(-150, -150, 0)); }

/** Everything solid that the baked tiles were built round, as plain numbers. */
TArray<float> OuterSolids()
{
	TArray<float> Out;
	const FBox Inner = InnerBox().ExpandBy(FVector(-1100, -1100, 0));
	for (const FReachSolid& S : ReachSolids())
	{
		const FVector At = S.At.GetLocation(), Size = S.Half * S.At.GetScale3D(), Front = S.At.GetRotation().GetAxisX(), Up = S.At.GetRotation().GetAxisZ();
		if (Inner.IsInsideXY(At)) continue;
		for (const double V : { At.X, At.Y, At.Z, Size.X, Size.Y, Size.Z, Front.X * 500, Front.Y * 500, Up.X * 500, Up.Z * 500 }) Out.Add((float)V);
	}
	return Out;
}

struct FOuter
{
	TWeakObjectPtr<UWorld> World;
	FTimerHandle Timer;
	bool bWaiting = false;
	int32 Tiles = 0;
};
FOuter& Outer()
{
	static FOuter State;
	return State;
}

/** Lays the baked tiles down. They replace the outermost of the server's own, which were cut off at its bounds. */
bool AttachOuter(ARecastNavMesh& NavMesh)
{
	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File, *OuterPath(), FILEREAD_Silent))
	{
		UE_LOG(LogCalyx, Error, TEXT("ReachNavigation: %s is missing. Machines can only walk the first region. Run scripts/check_navigation.py --bake."), *OuterPath());
		return false;
	}
	FMemoryReader In(File);
	int32 Magic = 0, Size = 0;
	uint32 Stamp = 0;
	TArray<float> Solids;
	In << Magic << Stamp << Size;
	bool bMatch = Magic == OuterMagic && Stamp == Valley::Stamp() && Size > 0 && Size < (256 << 20);
	if (bMatch)
	{
		In << Solids;
		const TArray<float> Now = OuterSolids();
		const bool bOpenStair = FParse::Param(FCommandLine::Get(), TEXT("CalyxAshStair")); // a walking check that leaves two gates out
		bMatch = bOpenStair || Now.Num() == Solids.Num();
		for (int32 I = 0; bMatch && !bOpenStair && I < Now.Num(); ++I) bMatch = FMath::Abs(Now[I] - Solids[I]) < 2.f; // cm
	}
	TArray<uint8> Packed, Bytes;
	if (bMatch)
	{
		In << Packed;
		Bytes.SetNumUninitialized(Size);
		bMatch = !In.IsError() && FCompression::UncompressMemory(NAME_Zlib, Bytes.GetData(), Size, Packed.GetData(), Packed.Num());
	}
	if (!bMatch)
	{
		UE_LOG(LogCalyx, Error, TEXT("ReachNavigation: the ground or what stands on it has changed since the valley's navigation was built. Machines can only walk the first region. Run scripts/check_navigation.py --bake."));
		return false;
	}
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Ar(Reader, false);
	URecastNavMeshDataChunk* Chunk = NewObject<URecastNavMeshDataChunk>(&NavMesh, NAME_None, RF_Transient);
	Chunk->Serialize(Ar);
	const int32 Count = Chunk->GetNumTiles();
	NavMesh.AttachNavMeshDataChunk(*Chunk);
	Chunk->MarkAsGarbage();
	Outer().Tiles = Count;
	UE_LOG(LogCalyx, Display, TEXT("ReachNavigation: laid %d ready-made tiles over the rest of the valley, %d in all"), Count, NavMesh.GetNumActiveTiles());
	return Count > 0;
}

/** Waits for the server's own tiles, because building them starts a new mesh, and then adds the rest. */
void AwaitInner(UWorld* World)
{
	FOuter& State = Outer();
	if (State.World.Get() == World || !Valley::Map().Z || IsBaking()) return;
	State = FOuter();
	State.World = World;
	State.bWaiting = true;
	World->GetTimerManager().SetTimer(State.Timer, FTimerDelegate::CreateWeakLambda(World, [World]()
	{
		FOuter& Now = Outer();
		if (Now.World.Get() != World || !Now.bWaiting) return;
		const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
		if (!IsRecastReady(NavSys, NavMesh)) return;
		FTimerHandle Done = Now.Timer;
		AttachOuter(*const_cast<ARecastNavMesh*>(NavMesh));
		Now.bWaiting = false;
		World->GetTimerManager().ClearTimer(Done);
	}), 0.1f, true);
}

/** The chunk asks for the mesh's private half, which the engine only hands to subclasses. */
struct FMeshInside : ARecastNavMesh
{
	static const FPImplRecastNavMesh* Of(const ARecastNavMesh& Mesh)
	{
		const FPImplRecastNavMesh* (ARecastNavMesh::*Get)() const = &FMeshInside::GetRecastNavMeshImpl;
		return (Mesh.*Get)();
	}
};

/** Writes every tile the server will not build for itself. */
bool SaveOuter(const ARecastNavMesh& NavMesh)
{
	TArray<FNavTileRef> All, Keep;
	NavMesh.GetAllNavMeshTiles(All);
	const FBox Inner = InnerBox();
	for (const FNavTileRef Ref : All)
	{
		const FBox Box = NavMesh.GetNavMeshTileBounds(Ref);
		if (Box.IsValid && !(Inner.IsInsideXY(Box.Min) && Inner.IsInsideXY(Box.Max))) Keep.Add(Ref);
	}
	URecastNavMeshDataChunk* Chunk = NewObject<URecastNavMeshDataChunk>();
	Chunk->GetTiles(FMeshInside::Of(NavMesh), Keep, EGatherTilesCopyMode::CopyData, false);
	TArray<uint8> Bytes, Packed;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Ar(Writer, false);
	Chunk->Serialize(Ar);
	int32 Small = FCompression::CompressMemoryBound(NAME_Zlib, Bytes.Num());
	Packed.SetNumUninitialized(Small);
	if (!FCompression::CompressMemory(NAME_Zlib, Packed.GetData(), Small, Bytes.GetData(), Bytes.Num())) return false;
	Packed.SetNum(Small);
	TArray<uint8> File;
	FMemoryWriter Out(File);
	int32 Magic = OuterMagic, Size = Bytes.Num();
	uint32 Stamp = Valley::Stamp();
	TArray<float> Solids = OuterSolids();
	Out << Magic << Stamp << Size << Solids << Packed;
	const bool bSaved = Keep.Num() > 0 && FFileHelper::SaveArrayToFile(File, *OuterPath());
	UE_LOG(LogCalyx, Display, TEXT("NAVBAKE kept %d of %d tiles, %.1f MB, %.1f MB on disk"), Keep.Num(), All.Num(), Size / 1048576.0, File.Num() / 1048576.0);
	return bSaved;
}
} // anonymous namespace

FBox DefaultValleyBounds()
{
	const double HalfXY = static_cast<double>(ReachTraversal::Rim + DefaultBoundsPadXYCm);
	return FBox(
		FVector(-HalfXY - static_cast<double>(WestReach::Extension), -HalfXY, static_cast<double>(DefaultBoundsMinZCm)),
		FVector(HalfXY, HalfXY, static_cast<double>(DefaultBoundsMaxZCm)));
}

bool NeedsSolidAt(const FVector& At) { return IsBaking() || DefaultValleyBounds().ExpandBy(FVector(1100, 1100, 0)).IsInsideXY(At); }

float ComputeSweepCenterZ(float RadiusCm)
{
	const float R = FMath::Clamp(RadiusCm, 20.f, MaxSupportedBeastRadiusCm);
	// Bottom stays >= 44 cm above ground (clears 36 cm stairs and catches 62+ cm obstacles),
	// while center >= 1.42 * R stays above tangent contact on 44.5 deg walkable slopes (1 / cos(44.5) ~= 1.402).
	return FMath::Max(DefaultStepHeightCm + 8.f + R, R * 1.42f);
}

float ComputeMaxStepDeltaZ(float HorizontalStepCm)
{
	return FMath::Max(DefaultStepHeightCm + 14.f, FMath::Max(0.f, HorizontalStepCm) * 1.15f + 25.f);
}

bool IsAuthorityNavWorld(const UWorld* World)
{
	return World != nullptr && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

ANavMeshBoundsVolume* EnsureBoundsVolume(UWorld* World, const FBox& Asked)
{
	// The one run that builds the whole valley covers all of it. Every other builds only the first region.
	const FBox Bounds = IsBaking() && Valley::Map().Z
		? FBox(FVector(Valley::West, Valley::North, DefaultBoundsMinZCm), FVector(Valley::East, Valley::South, 20000)) : Asked;
	if (!IsAuthorityNavWorld(World) || !Bounds.IsValid)
	{
		return nullptr;
	}

	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
	{
		ANavMeshBoundsVolume* Existing = *It;
		if (!IsValid(Existing))
		{
			continue;
		}
		const FBox ExistingBox = Existing->GetComponentsBoundingBox(true);
		if (ExistingBox.IsValid && !ExistingBox.GetSize().IsNearlyZero())
		{
			return Existing;
		}
	}

	const FVector Center = Bounds.GetCenter();
	const FVector Size = Bounds.GetSize();
	if (Size.X <= 1.0 || Size.Y <= 1.0 || Size.Z <= 1.0)
	{
		return nullptr;
	}

	const FTransform SpawnTransform(FRotator::ZeroRotator, Center);
	ANavMeshBoundsVolume* Volume = World->SpawnActorDeferred<ANavMeshBoundsVolume>(
		ANavMeshBoundsVolume::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Volume)
	{
		UE_LOG(LogCalyx, Error, TEXT("ReachNavigation: failed to spawn runtime ANavMeshBoundsVolume."));
		return nullptr;
	}

	Volume->SupportedAgents.MarkInitialized();
	if (UBrushComponent* BrushComp = Volume->GetBrushComponent())
	{
		BrushComp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		BrushComp->SetMobility(EComponentMobility::Static);

		// Populate BrushBodySetup directly so UBrushComponent::CalcBounds returns the true box
		// in editor, headless -server, and cooked builds (where editor Brush->Polys are absent).
		UBodySetup* Setup = NewObject<UBodySetup>(BrushComp);
		Setup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Setup->AggGeom.BoxElems.Add(FKBoxElem(
			static_cast<float>(Size.X),
			static_cast<float>(Size.Y),
			static_cast<float>(Size.Z)));
		BrushComp->BrushBodySetup = Setup;
	}

	Volume->FinishSpawning(SpawnTransform);

	if (UBrushComponent* BrushComp = Volume->GetBrushComponent())
	{
		BrushComp->UpdateBounds();
	}

	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		NavSys->OnNavigationBoundsUpdated(Volume);
	}

	const FBox RegisteredBox = Volume->GetComponentsBoundingBox(true);
	UE_LOG(LogCalyx, Display, TEXT("ReachNavigation: registered authority bounds %s"), *RegisteredBox.ToString());
	return Volume;
}

void NotifyLateSolidsAndBuild(UWorld* World)
{
	if (!IsAuthorityNavWorld(World))
	{
		return;
	}

	EnsureBoundsVolume(World, DefaultValleyBounds());
	AwaitInner(World);

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!NavSys)
	{
		UE_LOG(LogCalyx, Warning, TEXT("ReachNavigation: UNavigationSystemV1 missing on authority world."));
		return;
	}

	NavSys->ProcessPendingOctreeUpdates();

	if (NavSys->IsNavigationBuildingLocked(ENavigationBuildLock::InitialLock))
	{
		NavSys->ReleaseInitialBuildingLock();
		UE_LOG(LogCalyx, Display, TEXT("ReachNavigation: released initial build lock after late solids."));
		return;
	}

	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	const bool bHasTiles = NavMesh && NavMesh->HasValidNavmesh() && NavMesh->GetNumActiveTiles() > 0;
	if (!bHasTiles && !NavSys->IsNavigationBuildInProgress())
	{
		NavSys->Build();
		UE_LOG(LogCalyx, Display, TEXT("ReachNavigation: triggered Recast build after late solids."));
	}
}

void DisableNavigationOnActor(AActor& Actor)
{
	Actor.ForEachComponent<UPrimitiveComponent>(false, [](UPrimitiveComponent* Comp)
	{
		if (Comp && Comp->CanEverAffectNavigation())
		{
			Comp->SetCanEverAffectNavigation(false);
		}
	});
}

bool IsReady(const UWorld* World)
{
	if (!IsAuthorityNavWorld(World))
	{
		return false;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	return IsRecastReady(NavSys, NavMesh) && !(Outer().bWaiting && Outer().World.Get() == World);
}

bool SampleAuthoritativeGround(
	const UWorld& World,
	const FVector& NearPoint,
	float SearchUpCm,
	float SearchDownCm,
	const AActor* IgnoreActor,
	FVector& OutGroundPoint,
	FVector* OutNormal)
{
	const FVector Start(NearPoint.X, NearPoint.Y, NearPoint.Z + FMath::Max(1.f, SearchUpCm));
	const FVector End(NearPoint.X, NearPoint.Y, NearPoint.Z - FMath::Max(1.f, SearchDownCm));

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(ReachNavGround), false, IgnoreActor);
	FHitResult Hit;
	if (!World.LineTraceSingleByChannel(Hit, Start, End, ECC_Pawn, QueryParams, StaticGroundResponse()))
	{
		return false;
	}

	if (Hit.bStartPenetrating || Hit.ImpactNormal.Z < MaxWalkableNormalZ)
	{
		return false;
	}

	OutGroundPoint = Hit.ImpactPoint;
	if (OutNormal)
	{
		*OutNormal = Hit.ImpactNormal;
	}
	return true;
}

bool ProjectToGround(
	const UWorld& World,
	const FVector& Point,
	FVector& OutGroundPoint,
	const AActor* IgnoreActor,
	float SearchRadiusCm)
{
	if (!IsAuthorityNavWorld(&World))
	{
		return false;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	if (!IsRecastReady(NavSys, NavMesh))
	{
		return false;
	}

	const float R = FMath::Max(25.f, SearchRadiusCm);
	FNavLocation NavLoc;
	if (!NavMesh->ProjectPoint(Point, NavLoc, FVector(R, R, 350.f), NavMesh->GetDefaultQueryFilter(), IgnoreActor)
		|| !NavLoc.HasNodeRef())
	{
		return false;
	}

	FVector GroundPoint;
	if (SampleAuthoritativeGround(World, NavLoc.Location, 75.f, 180.f, IgnoreActor, GroundPoint))
	{
		OutGroundPoint = GroundPoint;
		return true;
	}

	OutGroundPoint = NavLoc.Location;
	return true;
}

bool IsSweepClear(
	const UWorld& World,
	const FVector& FromGround,
	const FVector& ToGround,
	float RadiusCm,
	const AActor* IgnoreActor,
	FHitResult* OutHit)
{
	const float SweepRadius = FMath::Clamp(RadiusCm > 0.f ? RadiusCm : DefaultAgentRadiusCm, 20.f, MaxSupportedBeastRadiusCm);
	const float CenterZ = ComputeSweepCenterZ(SweepRadius);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(SweepRadius);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(ReachNavSweep), false, IgnoreActor);

	auto RunSweep = [&](float ExtraLiftZ, FHitResult& HitOut) -> bool
	{
		const FVector Start = FromGround + FVector(0.0, 0.0, static_cast<double>(CenterZ + ExtraLiftZ));
		const FVector End = ToGround + FVector(0.0, 0.0, static_cast<double>(CenterZ + ExtraLiftZ));
		return World.SweepSingleByChannel(HitOut, Start, End, FQuat::Identity, ECC_Pawn, Shape, QueryParams, StaticGroundResponse());
	};

	FHitResult Hit;
	if (!RunSweep(0.f, Hit))
	{
		return true;
	}

	// Ignore a glancing crest hit on a walkable slope/ridge by retrying slightly higher once.
	if (!Hit.bStartPenetrating && Hit.ImpactNormal.Z >= MaxWalkableNormalZ)
	{
		FHitResult HighHit;
		if (!RunSweep(18.f, HighHit) || (!HighHit.bStartPenetrating && HighHit.ImpactNormal.Z >= MaxWalkableNormalZ))
		{
			return true;
		}
		Hit = HighHit;
	}

	if (OutHit)
	{
		*OutHit = Hit;
	}
	return false;
}

bool HasClearNavSegment(
	const UWorld& World,
	const FVector& Start,
	const FVector& End,
	float RadiusCm,
	const AActor* IgnoreActor)
{
	if (!IsAuthorityNavWorld(&World))
	{
		return false;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	if (!IsRecastReady(NavSys, NavMesh))
	{
		return false;
	}

	FVector NavHitLoc = FVector::ZeroVector;
	FNavigationRaycastAdditionalResults Extra;
	const bool bObstructed = ARecastNavMesh::NavMeshRaycast(
		NavMesh,
		Start,
		End,
		NavHitLoc,
		&Extra,
		NavMesh->GetDefaultQueryFilter(),
		IgnoreActor);
	if (bObstructed || !Extra.bIsRayEndInCorridor)
	{
		return false;
	}

	return IsSweepClear(World, Start, End, RadiusCm, IgnoreActor);
}

bool FindGroundPath(
	const UWorld& World,
	const FVector& Start,
	const FVector& Goal,
	TArray<FVector>& OutWaypoints,
	float AgentRadiusCm,
	const AActor* Querier,
	bool* bOutPartial)
{
	OutWaypoints.Reset();
	if (bOutPartial)
	{
		*bOutPartial = false;
	}

	if (!IsAuthorityNavWorld(&World))
	{
		return false;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	if (!IsRecastReady(NavSys, NavMesh))
	{
		return false;
	}

	const float ClampedRadius = FMath::Clamp(AgentRadiusCm > 0.f ? AgentRadiusCm : DefaultAgentRadiusCm, 20.f, MaxSupportedBeastRadiusCm);
	const FVector ProjExtent(FMath::Max(150.f, ClampedRadius * 1.5f), FMath::Max(150.f, ClampedRadius * 1.5f), 350.f);

	FNavLocation NavStart;
	FNavLocation NavGoal;
	if (!NavMesh->ProjectPoint(Start, NavStart, ProjExtent, NavMesh->GetDefaultQueryFilter(), Querier)
		|| !NavStart.HasNodeRef())
	{
		return false;
	}
	if (!NavMesh->ProjectPoint(Goal, NavGoal, ProjExtent, NavMesh->GetDefaultQueryFilter(), Querier)
		|| !NavGoal.HasNodeRef())
	{
		return false;
	}

	FPathFindingQuery Query(Querier, *NavMesh, NavStart.Location, NavGoal.Location, NavMesh->GetDefaultQueryFilter());
	Query.SetAllowPartialPaths(true);
	Query.SetRequireNavigableEndLocation(false);

	const FPathFindingResult Result = NavMesh->FindPath(NavMesh->GetNavAgentProperties(), Query);
	if (!Result.Path.IsValid())
	{
		return false;
	}

	const TArray<FNavPathPoint>& RawPoints = Result.Path->GetPathPoints();
	if ((!Result.IsSuccessful() && !Result.IsPartial()) || RawPoints.Num() < 2)
	{
		return false;
	}

	if (bOutPartial)
	{
		*bOutPartial = Result.IsPartial();
	}

	const float ExtraWallClearance = FMath::Max(0.f, ClampedRadius - NavMesh->AgentRadius);
	OutWaypoints.Reserve(RawPoints.Num());

	for (int32 I = 0; I < RawPoints.Num(); ++I)
	{
		FVector Wp = RawPoints[I].Location;

		// For larger beasts (90-110 cm radius), push interior corners outward from navmesh walls
		// so steering arcs around obstacles cleanly before relying on swept wall-slide.
		if (ExtraWallClearance > 4.f && I > 0 && I + 1 < RawPoints.Num())
		{
			FVector ClosestWall = FVector::ZeroVector;
			const FVector::FReal WallDist = NavMesh->FindDistanceToWall(
				Wp,
				NavMesh->GetDefaultQueryFilter(),
				static_cast<FVector::FReal>(ExtraWallClearance + 24.f),
				&ClosestWall);
			if (WallDist > 0.0 && WallDist < static_cast<FVector::FReal>(ExtraWallClearance))
			{
				const FVector Away = (Wp - ClosestWall).GetSafeNormal2D();
				if (!Away.IsNearlyZero())
				{
					const double PushDist = static_cast<double>(ExtraWallClearance) - WallDist + 6.0;
					FNavLocation WpNav;
					FNavLocation PushedNav;
					if (NavMesh->ProjectPoint(Wp, WpNav, FVector(50.f, 50.f, 150.f), NavMesh->GetDefaultQueryFilter(), Querier)
						&& WpNav.HasNodeRef()
						&& NavMesh->FindMoveAlongSurface(WpNav, Wp + Away * PushDist, PushedNav, NavMesh->GetDefaultQueryFilter(), Querier)
						&& PushedNav.HasNodeRef())
					{
						Wp = PushedNav.Location;
					}
				}
			}
		}

		FVector GroundWp;
		if (SampleAuthoritativeGround(World, Wp, 75.f, 180.f, Querier, GroundWp))
		{
			Wp = GroundWp;
		}

		OutWaypoints.Add(Wp);
	}

	return OutWaypoints.Num() >= 2;
}

bool FindRandomReachablePoint(
	const UWorld& World,
	const FVector& Origin,
	float RadiusCm,
	FVector& OutGroundPoint,
	const AActor* IgnoreActor)
{
	if (!IsAuthorityNavWorld(&World) || RadiusCm <= 0.f)
	{
		return false;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	if (!IsRecastReady(NavSys, NavMesh))
	{
		return false;
	}

	FNavLocation RandomLoc;
	if (!NavMesh->GetRandomReachablePointInRadius(Origin, RadiusCm, RandomLoc, NavMesh->GetDefaultQueryFilter(), IgnoreActor)
		|| !RandomLoc.HasNodeRef())
	{
		return false;
	}

	FVector GroundPoint;
	if (SampleAuthoritativeGround(World, RandomLoc.Location, 75.f, 180.f, IgnoreActor, GroundPoint))
	{
		OutGroundPoint = GroundPoint;
		return true;
	}

	OutGroundPoint = RandomLoc.Location;
	return true;
}

bool IsDiagnosticEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxNavCheck")) || IsBaking();
	return bEnabled;
}

void TickDiagnostic(UWorld* World, float Dt)
{
	if (!IsDiagnosticEnabled() || !IsAuthorityNavWorld(World))
	{
		return;
	}

	FDiagnosticState& State = DiagnosticState();
	if (State.World.Get() != World)
	{
		State.World = World;
		State.WaitElapsed = 0.f;
		State.bFinished = false;
	}
	if (State.bFinished)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("CalyxNavCheckExit"))) FPlatformMisc::RequestExit(false);
		return;
	}

	State.WaitElapsed += FMath::Max(0.f, Dt);

	const float BuildTimeoutSec = IsBaking() ? 1500.f : 30.f;
	if (!IsReady(World))
	{
		if (State.WaitElapsed >= BuildTimeoutSec)
		{
			State.bFinished = true;
			const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
			UE_LOG(LogCalyx, Error,
				TEXT("NAVCHECK FAIL reason=build_timeout elapsed=%.2f locked=%d tiles=%d remainingTasks=%d"),
				State.WaitElapsed,
				NavSys ? (NavSys->IsNavigationBuildingLocked() ? 1 : 0) : -1,
				NavMesh ? NavMesh->GetNumActiveTiles() : -1,
				NavSys ? NavSys->GetNumRemainingBuildTasks() : -1);
		}
		return;
	}

	State.bFinished = true;

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ARecastNavMesh* NavMesh = GetDefaultRecastNavMesh(NavSys);
	const int32 ActiveTiles = NavMesh ? NavMesh->GetNumActiveTiles() : 0;
	if (IsBaking())
	{
		const bool bSaved = NavMesh && SaveOuter(*NavMesh);
		UE_LOG(LogCalyx, Display, TEXT("NAVBAKE %s buildSec=%.1f"), bSaved ? TEXT("DONE") : TEXT("FAILED"), State.WaitElapsed);
		return;
	}

	int32 Passed = 0;
	int32 Total = 0;
	auto Record = [&](const TCHAR* Name, bool bOk, const FString& Detail)
	{
		++Total;
		if (bOk)
		{
			++Passed;
			UE_LOG(LogCalyx, Display, TEXT("NAVCHECK ok name=%s %s"), Name, *Detail);
		}
		else
		{
			UE_LOG(LogCalyx, Error, TEXT("NAVCHECK fail name=%s %s"), Name, *Detail);
		}
	};

	// 1. Projections on flat clearing, sloped meadow, workshop terrace, and relay plinth.
	auto West = [](double X, double Y) { return FVector(X, Y, ReachTraversal::SurfaceZ(FVector2D(X, Y))); };
	struct FProjProbe { const TCHAR* Name; FVector Input; float ExpectedMinZ; float ExpectedMaxZ; };
	const FProjProbe ProjProbes[] = {
		{ TEXT("proj_clearing"), FVector(300.0, 0.0, 0.0), -25.f, 25.f },
		{ TEXT("proj_meadow_slope"), FVector(2200.0, -400.0, ReachTraversal::SurfaceZ(FVector2D(2200.0, -400.0))), -150.f, 250.f },
		{ TEXT("proj_workshop_terrace"), FVector(176.0, -2840.0, 165.0), 140.f, 195.f },
		{ TEXT("proj_relay_plinth"), FVector(3515.0, 365.0, 120.0), 95.f, 185.f },
		{ TEXT("proj_west_road"), West(-9460.0, 108.0), 830.f, 950.f },
		{ TEXT("proj_west_high_flank"), West(-9954.0, 4029.0), 1470.f, 1660.f },
	};
	for (const FProjProbe& P : ProjProbes)
	{
		FVector Projected = FVector::ZeroVector;
		const bool bOk = ProjectToGround(*World, P.Input, Projected, nullptr, 180.f)
			&& Projected.Z >= P.ExpectedMinZ && Projected.Z <= P.ExpectedMaxZ;
		Record(P.Name, bOk, FString::Printf(TEXT("out=(%.1f,%.1f,%.1f)"), Projected.X, Projected.Y, Projected.Z));
	}

	// 2. Negative rim probe: outside 48.5 m rim must not project outside the rim wall.
	{
		const FVector OutsideRim(static_cast<double>(ReachTraversal::Rim + 750.f), 0.0, ReachTraversal::SurfaceZ(FVector2D(ReachTraversal::Rim + 750.f, 0.0)));
		FVector Projected = FVector::ZeroVector;
		const bool bHit = ProjectToGround(*World, OutsideRim, Projected, nullptr, 150.f);
		const bool bContained = !bHit || (Valley::Map().Z ? Valley::Contains(FVector2D(Projected), -20.0) : FVector2D(Projected.X, Projected.Y).Size() <= static_cast<double>(ReachTraversal::Rim + 20.f));
		Record(TEXT("rim_containment"), bContained, FString::Printf(TEXT("hit=%d dist=%.1f"), bHit ? 1 : 0, bHit ? FVector2D(Projected.X, Projected.Y).Size() : 0.0));
	}
	// The same past the flank and the far end of the western valley.
	{
		const double Past = ReachTraversal::Rim + 750.0, Half = WestReach::Extension * 0.5;
		bool bContained = true;
		for (const FVector& Outside : { West(-Half, Past), West(-Half, -Past), West(-WestReach::Extension - Past, 0.0) })
		{
			FVector Projected = FVector::ZeroVector;
			if (ProjectToGround(*World, Outside, Projected, nullptr, 150.f)) bContained &= Valley::Map().Z ? Valley::Contains(FVector2D(Projected), -20.0) : WestReach::Contains(FVector2D(Projected), -20.0);
		}
		Record(TEXT("west_rim_containment"), bContained, TEXT("both flanks and the far end"));
	}

	// Nothing may lead through the walls round the valley, and every road on the plan has to lead on, in steps of about 50 m.
	if (Valley::Map().Z)
	{
		int32 Leaks = 0, Tried = 0;
		FString Where;
		for (const Valley::FWall& W : Valley::Walls())
		{
			// There is ground on the far side too, so ask for a way across from just inside.
			const FVector2D Mid = (W.A + W.B) * 0.5, Across = FVector2D(W.B.Y - W.A.Y, W.A.X - W.B.X).GetSafeNormal() * 300;
			const FVector2D P = Valley::Inside(Mid + Across) > Valley::Inside(Mid - Across) ? Mid + Across : Mid - Across, Q = Mid * 2 - P;
			FVector From, To;
			if (!ProjectToGround(*World, West(P.X, P.Y), From, nullptr, 150.f) || !ProjectToGround(*World, West(Q.X, Q.Y), To, nullptr, 150.f)) continue;
			if (Valley::Contains(FVector2D(To), -20.0)) continue;
			TArray<FVector> Through;
			bool bPartial = false;
			++Tried;
			if (FindGroundPath(*World, From, To, Through, DefaultAgentRadiusCm, nullptr, &bPartial) && !bPartial) { ++Leaks; Where = To.ToCompactString(); }
		}
		Record(TEXT("valley_walls"), Leaks == 0 && Tried > 50, FString::Printf(TEXT("walls=%d tried=%d leaks=%d %s"), Valley::Walls().Num(), Tried, Leaks, *Where));

		TArray<FVector> Leg;
		for (const Valley::FRoad& Road : Valley::Roads())
		{
			if (Road.bLate) continue; // shut at both ends
			FVector From = West(Road.Points[0].X, Road.Points[0].Y);
			double Length = 0, Since = 0;
			int32 Legs = 0, Broken = 0;
			FString First;
			for (int32 I = 1; I < Road.Points.Num(); ++I)
			{
				Since += FVector2D::Distance(Road.Points[I - 1], Road.Points[I]);
				if (Since < 5000 && I + 1 < Road.Points.Num()) continue;
				const FVector To = West(Road.Points[I].X, Road.Points[I].Y);
				bool bPartial = false;
				++Legs;
				if (!FindGroundPath(*World, From, To, Leg, DefaultAgentRadiusCm, nullptr, &bPartial) || bPartial)
				{
					if (!Broken++) First = From.ToCompactString() + TEXT(" to ") + To.ToCompactString();
				}
				else Length += ComputePolylineLength2D(Leg);
				From = To;
				Since = 0;
			}
			Record(*(TEXT("road_") + Road.Name.Replace(TEXT(" "), TEXT("_"))), Broken == 0, FString::Printf(TEXT("legs=%d broken=%d len=%.0f %s"), Legs, Broken, Length, *First));
		}
	}

	// 3. Multi-obstacle and slope routes.
	struct FRouteProbe
	{
		const TCHAR* Name;
		FVector Start;
		FVector Goal;
		float Radius;
		float MinClimbZ;
		bool bExpectDetour;
		FVector2D AvoidCenter;
		float MinAvoidDist;
	};
	const FRouteProbe Routes[] = {
		{ TEXT("route_edge_slope"), FVector(300, 0, 0), FVector(2200, -400, ReachTraversal::SurfaceZ(FVector2D(2200, -400))), DefaultAgentRadiusCm, 0.f, false, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_gate_workshop"), FVector(300, 0, 0), FVector(176, -2840, 165), DefaultAgentRadiusCm, 120.f, false, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_creek_relay"), FVector(300, 0, 0), FVector(3515, 365, 120), DefaultAgentRadiusCm, 90.f, false, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_around_reedbinder"), FVector(2800, -1100, ReachTraversal::SurfaceZ(FVector2D(2800, -1100))), FVector(3850, -1100, ReachTraversal::SurfaceZ(FVector2D(3850, -1100))), DefaultAgentRadiusCm, 0.f, false, FVector2D(3330, -1100), 90.f },
		{ TEXT("route_around_edge_wall"), FVector(650, -1250, 0), FVector(1100, -2100, ReachTraversal::SurfaceZ(FVector2D(1100, -2100))), DefaultAgentRadiusCm, 0.f, true, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_large_beast_100cm"), FVector(300, 0, 0), FVector(2200, -400, ReachTraversal::SurfaceZ(FVector2D(2200, -400))), 100.f, 0.f, false, FVector2D::ZeroVector, 0.f },
		// the old highway up to the depot's edge, and the two byways past their sites
		{ TEXT("route_west_road"), West(-4820, 55), West(-9460, 108), DefaultAgentRadiusCm, 500.f, false, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_west_meadow"), West(-4020, 1270), West(-7530, 2040), DefaultAgentRadiusCm, 500.f, false, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_west_ridge"), West(-4080, -2340), West(-8560, -2810), DefaultAgentRadiusCm, 600.f, false, FVector2D::ZeroVector, 0.f },
		{ TEXT("route_west_large_beast_100cm"), West(-8040, -75), West(-9650, -10), 100.f, 0.f, false, FVector2D::ZeroVector, 0.f },
	};

	TArray<FVector> Path;
	for (const FRouteProbe& R : Routes)
	{
		bool bPartial = false;
		const bool bFound = FindGroundPath(*World, R.Start, R.Goal, Path, R.Radius, nullptr, &bPartial);
		const double Straight2D = FVector::Dist2D(R.Start, R.Goal);
		const double Length2D = bFound ? ComputePolylineLength2D(Path) : 0.0;
		const double ClimbZ = bFound ? (Path.Last().Z - Path[0].Z) : 0.0;
		const double AvoidDist = (bFound && R.MinAvoidDist > 0.f) ? MinDistanceToPoint2D(Path, R.AvoidCenter) : 0.0;

		bool bOk = bFound && !bPartial && Path.Num() >= 2;
		if (bOk && R.MinClimbZ > 0.f)
		{
			bOk = ClimbZ >= static_cast<double>(R.MinClimbZ);
		}
		if (bOk && R.bExpectDetour)
		{
			bOk = Length2D > Straight2D + 30.0;
		}
		if (bOk && R.MinAvoidDist > 0.f)
		{
			bOk = AvoidDist >= static_cast<double>(R.MinAvoidDist);
		}

		Record(R.Name, bOk, FString::Printf(
			TEXT("pts=%d partial=%d len=%.0f straight=%.0f dz=%.1f avoid=%.1f"),
			Path.Num(), bPartial ? 1 : 0, Length2D, Straight2D, ClimbZ, AvoidDist));
	}

	// Inspect the actual stair surface and its nearest walkable polygon when an
	// artist edits the crossing. The two heights catch gaps over the creek bed.
	if (Passed != Total)
	{
		for (int32 Along = 340; Along <= 1300; Along += 32)
		{
			const FVector P = FVector(3900, 430, 0) + FRotator(0, 198, 0).RotateVector(FVector(Along, -110, 0));
			FVector Ground = P;
			SampleAuthoritativeGround(*World, P, 250, 450, nullptr, Ground);
			FNavLocation Projected;
			const bool bWalk = NavMesh->ProjectPoint(Ground, Projected, FVector(36,36,55),
				NavMesh->GetDefaultQueryFilter(), nullptr) && Projected.HasNodeRef();
			UE_LOG(LogCalyx, Display, TEXT("ford offset %d surface %.0f nav %.0f"), Along, Ground.Z, bWalk ? Projected.Location.Z : -999.0);
		}
	}
	// 4. Swept clearance checks for large beasts (100 cm): open clearing passes, edge wall blocks.
	{
		const bool bOpenClear = IsSweepClear(*World, FVector(0, 0, 0), FVector(450, 0, 0), 100.f, nullptr);
		const bool bWallBlocked = !IsSweepClear(*World, FVector(650, -1250, 0), FVector(1100, -2100, 0), 100.f, nullptr);
		Record(TEXT("sweep_100cm_clearance"), bOpenClear && bWallBlocked,
			FString::Printf(TEXT("open=%d wallBlocked=%d"), bOpenClear ? 1 : 0, bWallBlocked ? 1 : 0));
	}

	if (Passed == Total)
	{
		UE_LOG(LogCalyx, Display,
			TEXT("NAVCHECK PASS tiles=%d passed=%d/%d agentRadius=%.1f agentSlope=%.1f buildSec=%.2f"),
			ActiveTiles, Passed, Total, NavMesh->AgentRadius, NavMesh->AgentMaxSlope, State.WaitElapsed);
	}
	else
	{
		UE_LOG(LogCalyx, Error,
			TEXT("NAVCHECK FAIL tiles=%d passed=%d/%d agentRadius=%.1f agentSlope=%.1f buildSec=%.2f"),
			ActiveTiles, Passed, Total, NavMesh->AgentRadius, NavMesh->AgentMaxSlope, State.WaitElapsed);
	}
}
} // namespace ReachNavigation

// ============================================================================
// FReachPath
// ============================================================================

void FReachPath::Reset()
{
	Waypoints.Reset();
	WaypointIndex = 0;
	CachedGoal = FVector::ZeroVector;
	LastMoveDir = FVector::ZeroVector;
	NextRepathTime = -1.0;
	BlockedTime = 0.f;
	bHasCachedGoal = false;
	bBlocked = false;
}

int32 FReachPath::AdvanceWaypointIndex(
	const FVector& CurrentPos,
	const TArray<FVector>& Points,
	int32 CurrentIndex,
	float AcceptanceRadiusCm)
{
	const float SafeRadius = FMath::Max(1.f, AcceptanceRadiusCm);
	const double AcceptSq = FMath::Square(static_cast<double>(SafeRadius));
	int32 Index = FMath::Max(0, CurrentIndex);

	while (Index < Points.Num())
	{
		const FVector& Wp = Points[Index];
		const bool bCloseXY = FVector::DistSquared2D(CurrentPos, Wp) <= AcceptSq;
		const bool bCloseZ = FMath::Abs(CurrentPos.Z - Wp.Z) <= 180.0;
		if (!bCloseXY || !bCloseZ)
		{
			break;
		}
		++Index;
	}

	return Index;
}

bool FReachPath::ComputeWallSlideDirection(
	const FVector& DesiredDir2D,
	const FVector& HitNormal,
	FVector& OutSlideDir2D)
{
	const FVector Desired = DesiredDir2D.GetSafeNormal2D();
	const FVector WallNormal = HitNormal.GetSafeNormal2D();
	if (Desired.IsNearlyZero() || WallNormal.IsNearlyZero())
	{
		OutSlideDir2D = FVector::ZeroVector;
		return false;
	}

	const double IntoWall = FVector::DotProduct(Desired, WallNormal);
	FVector Slide = IntoWall < 0.0 ? (Desired - WallNormal * IntoWall) : Desired;
	Slide.Z = 0.0;
	const double SlideLen = Slide.Size();
	if (SlideLen < 0.15)
	{
		OutSlideDir2D = FVector::ZeroVector;
		return false;
	}

	OutSlideDir2D = Slide / SlideLen;
	return true;
}

bool FReachPath::ShouldRepath(
	double NowSec,
	double NextRepathSec,
	bool bHasValidPath,
	bool bHasCachedGoal,
	const FVector& CachedGoal,
	const FVector& NewGoal,
	float GoalThresholdCm)
{
	if (!bHasValidPath)
	{
		return NowSec >= NextRepathSec;
	}
	if (NowSec < NextRepathSec)
	{
		return false;
	}
	if (!bHasCachedGoal)
	{
		return true;
	}
	return FVector::DistSquared(CachedGoal, NewGoal) >= FMath::Square(static_cast<double>(FMath::Max(1.f, GoalThresholdCm)));
}

bool FReachPath::Step(AActor& Machine, const FVector& Goal, float Speed, float Dt, float StopDistance, float Radius)
{
	UWorld* World = Machine.GetWorld();
	if (!World || !ReachNavigation::IsAuthorityNavWorld(World) || Speed <= 0.f || Dt <= 0.f || Goal.ContainsNaN())
	{
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	const float SafeDt = FMath::Min(Dt, 0.1f);
	const float SafeStop = FMath::Max(0.f, StopDistance);
	const float SafeRadius = FMath::Clamp(
		Radius > 0.f ? Radius : ReachNavigation::DefaultAgentRadiusCm,
		20.f,
		ReachNavigation::MaxSupportedBeastRadiusCm);

	const FVector StartLoc = Machine.GetActorLocation();
	const double DistToGoal2D = FVector::Dist2D(StartLoc, Goal);
	if (DistToGoal2D <= static_cast<double>(SafeStop) && FMath::Abs(StartLoc.Z - Goal.Z) <= 200.0)
	{
		bBlocked = false;
		BlockedTime = 0.f;
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ARecastNavMesh* NavMesh = ReachNavigation::GetDefaultRecastNavMesh(NavSys);
	if (!ReachNavigation::IsRecastReady(NavSys, NavMesh))
	{
		// Never walk straight through walls while Recast is still building.
		bBlocked = true;
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	const double Now = World->GetTimeSeconds();
	const bool bNeedRepath = ShouldRepath(
		Now,
		NextRepathTime,
		HasPath() && !bBlocked,
		bHasCachedGoal,
		CachedGoal,
		Goal,
		GoalRepathThresholdCm);

	if (bNeedRepath)
	{
		NextRepathTime = Now + static_cast<double>(FMath::Max(0.05f, RepathIntervalSec));
		CachedGoal = Goal;
		bHasCachedGoal = true;

		bool bPartial = false;
		if (!ReachNavigation::FindGroundPath(*World, StartLoc, Goal, Waypoints, SafeRadius, &Machine, &bPartial)
			|| Waypoints.Num() < 2)
		{
			Waypoints.Reset();
			WaypointIndex = 0;
			bBlocked = true;
			LastMoveDir = FVector::ZeroVector;
			return false;
		}

		WaypointIndex = 1;
		bBlocked = false;
	}

	const float AcceptRadius = FMath::Clamp(SafeRadius * 0.65f, 24.f, 75.f);
	WaypointIndex = AdvanceWaypointIndex(StartLoc, Waypoints, WaypointIndex, AcceptRadius);
	if (!HasPath())
	{
		bBlocked = DistToGoal2D > static_cast<double>(SafeStop) + 25.0;
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	const FVector TargetWp = Waypoints[WaypointIndex];
	const FVector Delta2D(TargetWp.X - StartLoc.X, TargetWp.Y - StartLoc.Y, 0.0);
	const double DistToWp = Delta2D.Size();
	if (DistToWp < KINDA_SMALL_NUMBER)
	{
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	const FVector DesiredDir = Delta2D / DistToWp;
	double StepDist = static_cast<double>(Speed) * static_cast<double>(SafeDt);
	if (WaypointIndex == Waypoints.Num() - 1)
	{
		StepDist = FMath::Min(StepDist, FMath::Max(0.0, DistToGoal2D - static_cast<double>(SafeStop)));
	}
	StepDist = FMath::Min(StepDist, DistToWp);
	if (StepDist <= 0.1)
	{
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	const float StartProjXY = FMath::Max(SafeRadius * 1.5f, 120.f);
	FNavLocation StartNavLoc;
	if (!NavMesh->ProjectPoint(StartLoc, StartNavLoc, FVector(StartProjXY, StartProjXY, 300.f), NavMesh->GetDefaultQueryFilter(), &Machine)
		|| !StartNavLoc.HasNodeRef())
	{
		bBlocked = true;
		LastMoveDir = FVector::ZeroVector;
		return false;
	}

	auto TryStep = [&](const FVector& Dir2D, double Dist, FVector& OutNextLoc, FHitResult& OutSweepHit) -> bool
	{
		const double Frac = FMath::Clamp(Dist / FMath::Max(DistToWp, 1.0), 0.0, 1.0);
		FVector Candidate = StartLoc + Dir2D * Dist;
		Candidate.Z = FMath::Lerp(StartLoc.Z, TargetWp.Z, Frac);

		FNavLocation MovedNavLoc;
		if (!NavMesh->FindMoveAlongSurface(StartNavLoc, Candidate, MovedNavLoc, NavMesh->GetDefaultQueryFilter(), &Machine)
			|| !MovedNavLoc.HasNodeRef())
		{
			return false;
		}

		const double Moved2D = FVector::Dist2D(StartLoc, MovedNavLoc.Location);
		if (Moved2D < 0.5)
		{
			return false;
		}

		const double MaxDeltaZ = static_cast<double>(ReachNavigation::ComputeMaxStepDeltaZ(static_cast<float>(Moved2D)));
		FVector Grounded = MovedNavLoc.Location;
		FVector TracedGround;
		if (ReachNavigation::SampleAuthoritativeGround(*World, MovedNavLoc.Location, 75.f, 180.f, &Machine, TracedGround))
		{
			if (FMath::Abs(TracedGround.Z - StartLoc.Z) > MaxDeltaZ)
			{
				return false;
			}
			Grounded = TracedGround;
		}
		else if (FMath::Abs(Grounded.Z - StartLoc.Z) > MaxDeltaZ)
		{
			return false;
		}

		if (!ReachNavigation::IsSweepClear(*World, StartLoc, Grounded, SafeRadius, &Machine, &OutSweepHit))
		{
			return false;
		}

		OutNextLoc = Grounded;
		return true;
	};

	FVector NextLoc = StartLoc;
	FHitResult SweepHit;
	bool bMoved = TryStep(DesiredDir, StepDist, NextLoc, SweepHit);

	if (!bMoved && SweepHit.bBlockingHit)
	{
		FVector SlideDir = FVector::ZeroVector;
		if (ComputeWallSlideDirection(DesiredDir, SweepHit.ImpactNormal, SlideDir))
		{
			const double SlideScale = FMath::Clamp(FMath::Abs(FVector::DotProduct(DesiredDir, SlideDir)), 0.5, 1.0);
			FHitResult SlideHit;
			bMoved = TryStep(SlideDir, StepDist * SlideScale, NextLoc, SlideHit);
		}
	}

	if (!bMoved)
	{
		BlockedTime += SafeDt;
		bBlocked = true;
		LastMoveDir = FVector::ZeroVector;
		if (BlockedTime >= 0.35f)
		{
			Waypoints.Reset();
			WaypointIndex = 0;
			NextRepathTime = Now;
			BlockedTime = 0.f;
		}
		return false;
	}

	BlockedTime = 0.f;
	bBlocked = false;
	LastMoveDir = (NextLoc - StartLoc).GetSafeNormal2D();

	// Update location only; rotation, collision, and axes remain caller-owned.
	Machine.SetActorLocation(NextLoc, false);
	WaypointIndex = AdvanceWaypointIndex(NextLoc, Waypoints, WaypointIndex, AcceptRadius);
	return true;
}
