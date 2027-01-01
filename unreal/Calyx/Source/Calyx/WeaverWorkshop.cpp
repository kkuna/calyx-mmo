// The web client's weaver workshop: arena.ts buildWaystation and art/waystation, standing in the Reach.
// Meshes come from assets/workshop/export_workshop.ts and scripts/workshop_import.py. See design/workshop.md.
#include "WeaverWorkshop.h"
#include "ReachNavigation.h"
#include "CalyxFooting.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace WeaverWorkshop
{
// >>> layout
// Data only. scripts/workshop_check.py compiles this block on its own to walk it and compare it with the meshes.
struct FSlab { FVector At; FRotator Rot; FVector Half; };
/** Centre of the terrace floor. The meshes share this origin. */
const FVector Floor(200, -2850, 165);
constexpr float Climb = 34.2869f;    // the stair's own pitch: 30 cm up for every 44 cm along
constexpr float ClimbLength = 346.f; // from the terrace edge down into the earth

/**
 * Solid pieces in the web workshop's frame, in metres, so they can be read against arena.ts.
 * U runs from the stair to the loom (world -Y), V to the open side (world +X), heights are above the floor.
 */
struct FPiece { float U, V, Base, Top, HalfU, HalfV, Turn; };
const FPiece Blocks[] = {
	{ 0.f, 0.f, -2.9f, 0.f, 2.5f, 2.2f, 0.f },           // the terrace
	{ 2.2f, -0.35f, 0.f, 2.5f, 0.3f, 1.85f, 0.f },       // the high wall behind the loom
	{ 1.f, -1.9f, 0.f, 1.55f, 0.9f, 0.3f, 0.f },         // the side wall, stepping down
	{ -0.55f, -1.9f, 0.f, 0.75f, 0.65f, 0.3f, 0.f },
	{ 0.7f, 1.55f, 0.f, 0.62f, 0.62f, 0.42f, 0.3f },     // the fallen block used as a seat
	{ 1.5f, -0.36f, 0.f, 0.98f, 0.4f, 0.96f, 0.f },      // the workbench
	{ 1.78f, -0.59f, 0.98f, 2.6f, 0.095f, 0.8f, 0.f },   // the loom standing on it
};
/** Round things. Slim ones are posts, which stop a hunter but not the camera. */
struct FRound { float U, V, Base, Top, Radius; };
const FRound Rounds[] = {
	{ -2.f, -1.72f, 0.f, 2.7f, 0.36f },      // the two broken columns at the stair head
	{ -2.f, 1.75f, 0.f, 1.05f, 0.36f },
	{ -2.f, -1.72f, 2.7f, 5.03f, 0.09f },    // the poles that carry the cloth
	{ -2.f, 1.75f, 1.05f, 4.57f, 0.09f },
	{ 2.18f, -1.8f, 2.5f, 5.79f, 0.09f },
	{ 2.18f, 1.25f, 2.5f, 5.67f, 0.09f },
};
/** Loose stones in the meadow: U, V, height above the ground there, half sizes, turn. */
const FPiece Loose[] = {
	{ 4.3f, 1.3f, 0.f, 0.95f, 0.85f, 0.7f, 0.4f },
	{ 3.7f, 3.3f, 0.f, 0.6f, 1.f, 0.55f, -0.35f },
	{ -4.2f, 3.3f, 0.f, 0.5f, 0.75f, 0.5f, 0.9f },
};
const FRound Drum = { -4.9f, -2.2f, 0.f, 0.62f, 0.4f };
/** Where a hunter stands at the loom. */
constexpr float LoomU = 0.55f, LoomV = -0.4f;

// >>> baked by scripts/workshop_bake.py from Reach::Height and the web canopy. Do not edit by hand.
/** Height of the meadow where each loose piece lies. */
constexpr float DrumGround = 4.7f, StoneGroundA = 144.9f, StoneGroundB = 120.2f, StoneGroundC = 3.8f;
/** The shade cloth, for the camera only. */
const FSlab Canopy[] = {
	{ {79.5, -3042.8, 663.4}, {-1.1, 2.6, 27.0}, {46.3, 25.5, 4.0} },
	{ {169.8, -3018.4, 654.4}, {2.7, 1.4, 25.9}, {45.7, 49.0, 4.0} },
	{ {259.4, -2996.1, 654.1}, {7.1, 0.1, 20.6}, {45.9, 71.3, 4.0} },
	{ {78.6, -3017.4, 657.0}, {-13.6, 26.4, 9.3}, {62.8, 21.4, 4.0} },
	{ {172.6, -2949.0, 631.1}, {-8.2, 26.6, 12.3}, {76.0, 41.3, 4.0} },
	{ {271.0, -2876.4, 616.3}, {0.0, 26.8, 19.3}, {93.2, 63.9, 4.0} },
	{ {72.6, -3003.6, 654.9}, {-16.2, 43.5, 0.8}, {70.6, 11.7, 4.0} },
	{ {166.5, -2901.3, 619.9}, {-11.8, 43.4, 4.9}, {81.9, 21.6, 4.0} },
	{ {290.4, -2772.6, 590.8}, {-6.9, 42.9, 10.1}, {125.5, 31.4, 4.0} },
	{ {55.6, -2990.6, 654.3}, {-16.0, 52.0, 2.8}, {71.7, 19.8, 4.0} },
	{ {128.4, -2870.9, 618.6}, {-12.5, 50.8, 1.7}, {84.2, 37.6, 4.0} },
	{ {229.8, -2724.7, 588.4}, {-8.3, 47.6, -1.5}, {132.7, 56.5, 4.0} },
	{ {27.2, -2982.6, 662.7}, {-16.1, 67.3, -17.1}, {68.4, 26.5, 4.0} },
	{ {55.1, -2858.6, 636.3}, {-13.6, 66.6, -15.2}, {78.1, 50.1, 4.0} },
	{ {84.9, -2734.0, 613.8}, {-9.5, 65.2, -8.4}, {87.4, 73.6, 4.0} },
};
// <<< baked

inline FVector At(float U, float V, float Up) { return FVector(Floor.X + V * 100, Floor.Y - U * 100, Floor.Z + Up * 100); }
inline FSlab Block(const FPiece& P, float Base, float Top)
{
	return { At(P.U, P.V, (Base + Top) * 0.5f), FRotator(0, P.Turn * -57.29578f, 0), FVector(P.HalfV * 100, P.HalfU * 100, (Top - Base) * 50) };
}
/** One smooth incline through the middle of every tread, as on the web: single stones would catch a capsule at each riser. */
inline FSlab Stair()
{
	const float S = FMath::Sin(Climb * 0.0174532925f), C = FMath::Cos(Climb * 0.0174532925f), Half = ClimbLength * 0.5f, Thick = 110.f; // solid to the ground under every tread
	// The top edge meets the terrace floor exactly. Everything else lies down and out from there.
	return { At(-2.5f - (Half * C - Thick * S) / 100, 0.5f, -(Half * S + Thick * C) / 100), FRotator(0, 0, Climb), FVector(115, Half, Thick) };
}
inline FSlab LooseStone(int32 I)
{
	const float Ground = ((I == 0 ? StoneGroundA : I == 1 ? StoneGroundB : StoneGroundC) - (float)Floor.Z) / 100;
	return Block(Loose[I], Ground - 0.45f, Ground + Loose[I].Top);
}
/** An upright capsule: Half.X is its radius and Half.Z its half height. The lower cap is buried, so only the top is domed. */
inline FSlab Shaft(const FRound& R, float Lift)
{
	const float Foot = R.Base - R.Radius, Half = (R.Top - Foot) * 0.5f;
	return { At(R.U, R.V, Lift + Foot + Half), FRotator(0, 0, 0), FVector(R.Radius * 100, R.Radius * 100, Half * 100) };
}
inline float DrumLift() { return (DrumGround - (float)Floor.Z) / 100; }
// <<< layout

const TCHAR* const Meshes[] = { TEXT("Stone"), TEXT("Frame"), TEXT("Cloth"), TEXT("Vines") };
}

FVector WeaverLoomPosition()
{
	return WeaverWorkshop::At(WeaverWorkshop::LoomU, WeaverWorkshop::LoomV, 0);
}

void BuildWeaverWorkshop(ACalyxClearing* Clearing)
{
	using namespace WeaverWorkshop;
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	if (!Root || !Clearing->GetWorld()) return;

	// ---- solid on every machine. Fixed names, made in a fixed order and net addressable, so a hunter standing on
	// any of them gets the server's position corrections. The ground around it is UReachTraversalComponent's.
	enum class EStops : uint8 { Everything, Camera, NotCamera };
	int32 Solids = 0;
	const bool bAffectNav = ReachNavigation::IsAuthorityNavWorld(Clearing->GetWorld());
	auto Finish = [&](UShapeComponent* C, const FVector& Where, const FRotator& Rot, EStops Stops)
	{
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Static);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		if (Stops == EStops::Camera) C->SetCollisionResponseToAllChannels(ECR_Ignore);
		if (Stops != EStops::Everything) C->SetCollisionResponseToChannel(ECC_Camera, Stops == EStops::Camera ? ECR_Block : ECR_Ignore);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(bAffectNav && Stops != EStops::Camera);
		C->SetupAttachment(Root);
		C->SetRelativeLocationAndRotation(Where, Rot);
		C->RegisterComponent();
	};
	auto Box = [&](const FSlab& S, EStops Stops = EStops::Everything)
	{
		UBoxComponent* B = NewObject<UBoxComponent>(Clearing, *FString::Printf(TEXT("WeaverSolid%d"), Solids++));
		B->InitBoxExtent(S.Half);
		Finish(B, S.At, S.Rot, Stops);
		return B;
	};
	auto Round = [&](const FRound& R, float Lift)
	{
		const FSlab S = Shaft(R, Lift);
		UCapsuleComponent* C = NewObject<UCapsuleComponent>(Clearing, *FString::Printf(TEXT("WeaverSolid%d"), Solids++));
		C->InitCapsuleSize(S.Half.X, S.Half.Z);
		C->CanCharacterStepUpOn = ECB_No;
		Finish(C, S.At, S.Rot, R.Radius < 0.2f ? EStops::NotCamera : EStops::Everything);
	};
	for (const FPiece& P : Blocks) Box(Block(P, P.Base, P.Top));
	Box(Stair())->ComponentTags.Add(CalyxFooting::TreadTag());
	for (const FRound& R : Rounds) Round(R, 0);
	for (int32 I = 0; I < 3; ++I) Box(LooseStone(I));
	Round(Drum, DrumLift());
	for (const FSlab& S : Canopy) Box(S, EStops::Camera);

	UE_LOG(LogCalyx, Display, TEXT("Weaver workshop: %d solids, loom at %s"), Solids, *WeaverLoomPosition().ToCompactString());

	// ---- what it looks like, only where someone is looking. Nothing here ticks, moves or collides.
	if (Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	int32 Missing = 0;
	for (const TCHAR* Name : Meshes)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Workshop/Meshes/SM_Workshop%s.SM_Workshop%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) { ++Missing; continue; }
		const bool bVines = FCString::Strcmp(Name, TEXT("Vines")) == 0;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(!bVines);
		if (bVines)
		{
			C->SetEvaluateWorldPositionOffset(false); // ivy on a wall holds still, which keeps its draw and the cached shadows free of per-frame work
			C->SetAffectDistanceFieldLighting(false);
		}
		C->SetupAttachment(Root);
		C->SetRelativeLocation(Floor);
		C->RegisterComponent();
	}
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Weaver workshop: %d meshes missing. Run scripts/workshop_import.py in the editor."), Missing);
}
