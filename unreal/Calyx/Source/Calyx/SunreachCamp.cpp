// Sunreach, a lane of buildings round the weaver's terrace. The forge, stash and cookfire are made here. The buildings are modelled by
// scripts/camp_build.py from the plan in SunreachTown.h. Everything wears materials the workshop and relay already ship.
// See design/camp.md. camp_check.py reads the block between the layout marks.
#include "SunreachCamp.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "ReachBake.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "SunreachTown.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"

namespace SunreachCamp
{
// >>> layout
// Centimetres. In a site's own frame X faces whoever arrives, Y is to that side's left hand as they look at it, Z is up.
enum ESite : int32 { Forge, Stash, Rest, Stair };
struct FSite { float X, Y, Yaw; };
const FSite Sites[] = {
	{ 592.f, -2880.f, 102.f },  // Forge: the middle of the hearth
	{ -190.f, -2715.f, 68.f },  // Stash: the middle of the awning
	{ 640.f, -2345.f, 0.f },    // Rest: the cookfire
	{ 250.f, -2600.f, 0.f },    // Stair: the terrace edge, for the two flower pots
};
enum class EShape : uint8 { Box, Round };
enum class EStops : uint8 { Everything, Camera, NotCamera };
/** Heights run from the site's ground, or with bOwn from the ground under the piece itself. Round pieces use HalfX as their radius. */
struct FSolid { ESite Site; EShape Shape; EStops Stops; bool bOwn; float X, Y, Base, Top, HalfX, HalfY, Yaw, Pitch; };
const FSolid Solids[] = {
	{ Forge, EShape::Box, EStops::Everything, false, 0.f, 0.f, -40.f, 80.f, 46.f, 74.f, 0.f, 0.f },          // hearth
	{ Forge, EShape::Box, EStops::Everything, false, -37.f, 0.f, 76.f, 130.f, 9.f, 62.f, 0.f, 0.f },         // its fire wall
	{ Forge, EShape::Box, EStops::Camera, false, -6.f, 0.f, 148.f, 206.f, 42.f, 54.f, 0.f, 0.f },            // copper hood
	{ Forge, EShape::Box, EStops::Everything, false, 6.f, -112.f, -30.f, 86.f, 26.f, 28.f, 0.f, 0.f },       // bellows
	{ Forge, EShape::Round, EStops::Everything, true, 158.f, 50.f, -20.f, 74.f, 28.f, 28.f, 0.f, 0.f },      // anvil on its stump
	{ Forge, EShape::Round, EStops::Everything, true, 20.f, 104.f, -20.f, 58.f, 25.f, 25.f, 0.f, 0.f },      // quench barrel
	{ Forge, EShape::Box, EStops::Everything, true, 78.f, -118.f, -30.f, 44.f, 34.f, 20.f, 0.f, 0.f },       // split logs
	{ Forge, EShape::Box, EStops::Everything, true, 98.f, 134.5f, -30.f, 78.f, 10.f, 34.f, -102.f, 0.f },    // salvage leaning on the terrace
	{ Forge, EShape::Round, EStops::NotCamera, true, 250.f, -118.f, -30.f, 308.f, 7.f, 7.f, 0.f, 0.f },      // banner pole
	{ Stash, EShape::Box, EStops::Everything, false, -10.f, -46.f, -30.f, 60.f, 32.f, 54.f, 0.f, 0.f },      // strongbox
	{ Stash, EShape::Box, EStops::Everything, false, -8.f, 60.f, -30.f, 44.f, 32.f, 42.f, 0.f, 0.f },        // baskets
	{ Stash, EShape::Box, EStops::Everything, false, -60.f, 0.f, -30.f, 128.f, 14.f, 106.f, 0.f, 0.f },      // shelf and what stands on it
	{ Stash, EShape::Round, EStops::NotCamera, false, 80.f, -112.f, -30.f, 250.f, 6.f, 6.f, 0.f, 0.f },      // awning posts
	{ Stash, EShape::Round, EStops::NotCamera, false, 80.f, 112.f, -30.f, 318.f, 6.f, 6.f, 0.f, 0.f },
	{ Stash, EShape::Round, EStops::NotCamera, false, -72.f, -112.f, -30.f, 166.f, 6.f, 6.f, 0.f, 0.f },
	{ Stash, EShape::Round, EStops::NotCamera, false, -72.f, 112.f, -30.f, 166.f, 6.f, 6.f, 0.f, 0.f },
	{ Stash, EShape::Box, EStops::Camera, false, 4.f, 0.f, 189.f, 197.f, 100.f, 126.f, 0.f, 27.f },          // awning
	{ Rest, EShape::Round, EStops::NotCamera, true, 0.f, 0.f, -10.f, 112.f, 32.f, 32.f, 0.f, 0.f },          // fire ring and tripod
	{ Rest, EShape::Box, EStops::Everything, true, 42.f, -97.f, -30.f, 36.f, 48.f, 15.f, 12.f, 0.f },        // log bench
	{ Stair, EShape::Round, EStops::Everything, true, -146.f, 27.f, -14.f, 40.f, 14.f, 14.f, 0.f, 0.f },     // flower pots
	{ Stair, EShape::Round, EStops::Everything, true, 146.f, 27.f, -14.f, 40.f, 14.f, 14.f, 0.f, 0.f },
};
/** Where a Seeker stands to use each place, in its site's frame. */
const FVector2D StashStand(72, -46), ForgeStand(99, -4);
/** The buildings, in the frames of SunreachTown.h and measured from the ground at their middles. Their walls are shut: nobody goes inside. */
struct FTownSolid { SunreachTown::EBuilding Site; EShape Shape; EStops Stops; float X, Y, Base, Top, HalfX, HalfY, Yaw; };
const FTownSolid TownSolids[] = {
	{ SunreachTown::Hall, EShape::Box, EStops::Everything, 0.f, 0.f, -80.f, 300.f, 186.f, 338.f, 0.f },       // walls
	{ SunreachTown::Hall, EShape::Box, EStops::Everything, 0.f, 0.f, 300.f, 480.f, 100.f, 370.f, 0.f },       // roof
	{ SunreachTown::Hall, EShape::Box, EStops::Everything, 234.f, 0.f, -40.f, 10.f, 54.f, 330.f, 0.f },       // porch floor
	{ SunreachTown::Hall, EShape::Box, EStops::Camera, 230.f, 0.f, 232.f, 262.f, 92.f, 378.f, 0.f },          // porch roof
	{ SunreachTown::Hall, EShape::Round, EStops::NotCamera, 262.f, -320.f, -20.f, 214.f, 10.f, 10.f, 0.f },   // porch posts
	{ SunreachTown::Hall, EShape::Round, EStops::NotCamera, 262.f, -112.f, -20.f, 214.f, 10.f, 10.f, 0.f },
	{ SunreachTown::Hall, EShape::Round, EStops::NotCamera, 262.f, 112.f, -20.f, 214.f, 10.f, 10.f, 0.f },
	{ SunreachTown::Hall, EShape::Round, EStops::NotCamera, 262.f, 320.f, -20.f, 214.f, 10.f, 10.f, 0.f },
	{ SunreachTown::Hall, EShape::Box, EStops::Everything, 205.f, -222.f, 0.f, 55.f, 17.f, 62.f, 0.f },       // benches
	{ SunreachTown::Hall, EShape::Box, EStops::Everything, 205.f, 205.f, 0.f, 55.f, 17.f, 62.f, 0.f },
	{ SunreachTown::Hall, EShape::Round, EStops::Everything, 319.f, 302.f, -30.f, 60.f, 23.f, 23.f, 0.f },    // barrel by the steps
	{ SunreachTown::Hall, EShape::Box, EStops::Everything, 320.f, -307.f, -30.f, 62.f, 27.f, 23.f, 8.f },     // crates
	{ SunreachTown::House, EShape::Box, EStops::Everything, 0.f, 0.f, -110.f, 190.f, 162.f, 182.f, 0.f },     // stone storey
	{ SunreachTown::House, EShape::Box, EStops::Everything, 12.f, 0.f, 176.f, 620.f, 166.f, 176.f, 0.f },     // timber storey and roof
	{ SunreachTown::House, EShape::Box, EStops::Everything, -24.f, -214.f, -110.f, 330.f, 62.f, 52.f, 0.f },  // chimney
	{ SunreachTown::House, EShape::Box, EStops::Everything, 178.f, -72.f, -110.f, -24.f, 22.f, 66.f, 0.f },   // door step
	{ SunreachTown::House, EShape::Box, EStops::Everything, 210.f, -72.f, -110.f, -48.f, 20.f, 62.f, 0.f },
	{ SunreachTown::House, EShape::Round, EStops::Everything, 190.f, 152.f, -110.f, 10.f, 25.f, 25.f, 0.f },  // water barrel
	{ SunreachTown::House, EShape::Box, EStops::Everything, 196.f, 30.f, -110.f, -18.f, 22.f, 28.f, 0.f },    // coal
	{ SunreachTown::House, EShape::Box, EStops::Everything, 20.f, 212.f, -110.f, 30.f, 62.f, 36.f, 0.f },     // firewood
	{ SunreachTown::Bunks, EShape::Box, EStops::Everything, 0.f, 0.f, -40.f, 215.f, 186.f, 77.f, 0.f },       // eight sides
	{ SunreachTown::Bunks, EShape::Box, EStops::Everything, 0.f, 0.f, -40.f, 215.f, 186.f, 77.f, 45.f },
	{ SunreachTown::Bunks, EShape::Box, EStops::Everything, 0.f, 0.f, -40.f, 215.f, 186.f, 77.f, 90.f },
	{ SunreachTown::Bunks, EShape::Box, EStops::Everything, 0.f, 0.f, -40.f, 215.f, 186.f, 77.f, 135.f },
	{ SunreachTown::Bunks, EShape::Round, EStops::Camera, 0.f, 0.f, 200.f, 440.f, 110.f, 110.f, 0.f },        // canvas roof
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, -88.f, 0.f, -40.f, 228.f, 8.f, 164.f, 0.f },     // back and sides
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, -46.f, -160.f, -40.f, 236.f, 44.f, 7.f, 0.f },
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, -46.f, 160.f, -40.f, 236.f, 44.f, 7.f, 0.f },
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, -62.f, 0.f, -40.f, 206.f, 22.f, 152.f, 0.f },    // shelves
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, 74.f, -38.f, -40.f, 96.f, 21.f, 110.f, 0.f },    // counter
	{ SunreachTown::Trader, EShape::Box, EStops::Camera, 0.f, 0.f, 262.f, 282.f, 132.f, 192.f, 0.f },         // roof
	{ SunreachTown::Trader, EShape::Round, EStops::NotCamera, 92.f, -160.f, -20.f, 282.f, 8.f, 8.f, 0.f },    // posts
	{ SunreachTown::Trader, EShape::Round, EStops::NotCamera, 92.f, 160.f, -20.f, 282.f, 8.f, 8.f, 0.f },
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, 88.f, 128.f, -30.f, 62.f, 48.f, 23.f, 0.f },     // barrels
	{ SunreachTown::Trader, EShape::Box, EStops::Everything, 118.f, -160.f, -30.f, 44.f, 26.f, 36.f, 0.f },   // crate and the spare wheel
	{ SunreachTown::Tower, EShape::Box, EStops::Everything, 0.f, 0.f, -60.f, 152.f, 124.f, 124.f, 0.f },      // stone foot
	{ SunreachTown::Tower, EShape::Round, EStops::NotCamera, 96.f, 96.f, 100.f, 436.f, 11.f, 11.f, 0.f },     // legs
	{ SunreachTown::Tower, EShape::Round, EStops::NotCamera, 96.f, -96.f, 100.f, 436.f, 11.f, 11.f, 0.f },
	{ SunreachTown::Tower, EShape::Round, EStops::NotCamera, -96.f, 96.f, 100.f, 436.f, 11.f, 11.f, 0.f },
	{ SunreachTown::Tower, EShape::Round, EStops::NotCamera, -96.f, -96.f, 100.f, 436.f, 11.f, 11.f, 0.f },
	{ SunreachTown::Tower, EShape::Box, EStops::Everything, 0.f, 0.f, 424.f, 446.f, 144.f, 146.f, 0.f },      // platform
	{ SunreachTown::Tower, EShape::Box, EStops::NotCamera, 160.f, 74.f, -20.f, 430.f, 16.f, 24.f, 0.f },      // ladder
	{ SunreachTown::Well, EShape::Round, EStops::Everything, 0.f, 0.f, -30.f, 80.f, 68.f, 68.f, 0.f },        // kerb
	{ SunreachTown::Well, EShape::Round, EStops::NotCamera, 0.f, -66.f, -20.f, 214.f, 7.f, 7.f, 0.f },        // posts
	{ SunreachTown::Well, EShape::Round, EStops::NotCamera, 0.f, 66.f, -20.f, 214.f, 7.f, 7.f, 0.f },
	{ SunreachTown::WestGate, EShape::Box, EStops::Everything, 0.f, -250.f, -50.f, 68.f, 40.f, 40.f, 0.f },   // stone feet and trunks
	{ SunreachTown::WestGate, EShape::Box, EStops::Everything, 0.f, 250.f, -50.f, 68.f, 40.f, 40.f, 0.f },
	{ SunreachTown::WestGate, EShape::Round, EStops::NotCamera, 0.f, -250.f, 40.f, 460.f, 19.f, 19.f, 0.f },
	{ SunreachTown::WestGate, EShape::Round, EStops::NotCamera, 0.f, 250.f, 40.f, 460.f, 19.f, 19.f, 0.f },
	{ SunreachTown::EastGate, EShape::Box, EStops::Everything, 0.f, -310.f, -50.f, 68.f, 40.f, 40.f, 0.f },
	{ SunreachTown::EastGate, EShape::Box, EStops::Everything, 0.f, 310.f, -50.f, 68.f, 40.f, 40.f, 0.f },
	{ SunreachTown::EastGate, EShape::Round, EStops::NotCamera, 0.f, -310.f, 40.f, 490.f, 19.f, 19.f, 0.f },
	{ SunreachTown::EastGate, EShape::Round, EStops::NotCamera, 0.f, 310.f, 40.f, 490.f, 19.f, 19.f, 0.f },
	{ SunreachTown::Garden, EShape::Box, EStops::NotCamera, 128.f, -100.f, -50.f, 94.f, 5.f, 60.f, 0.f },     // pickets, open in the middle of the front
	{ SunreachTown::Garden, EShape::Box, EStops::NotCamera, 128.f, 100.f, -50.f, 94.f, 5.f, 60.f, 0.f },
	{ SunreachTown::Garden, EShape::Box, EStops::NotCamera, -128.f, 0.f, -50.f, 94.f, 5.f, 160.f, 0.f },
	{ SunreachTown::Garden, EShape::Box, EStops::NotCamera, 0.f, -158.f, -50.f, 94.f, 128.f, 5.f, 0.f },
	{ SunreachTown::Garden, EShape::Box, EStops::NotCamera, 0.f, 158.f, -50.f, 94.f, 128.f, 5.f, 0.f },
	{ SunreachTown::Dyer, EShape::Round, EStops::NotCamera, -36.f, -88.f, -20.f, 232.f, 6.f, 6.f, 0.f },     // racks
	{ SunreachTown::Dyer, EShape::Round, EStops::NotCamera, -36.f, 0.f, -20.f, 232.f, 6.f, 6.f, 0.f },
	{ SunreachTown::Dyer, EShape::Round, EStops::NotCamera, -36.f, 88.f, -20.f, 232.f, 6.f, 6.f, 0.f },
	{ SunreachTown::Dyer, EShape::Round, EStops::NotCamera, 34.f, -88.f, -20.f, 208.f, 6.f, 6.f, 0.f },
	{ SunreachTown::Dyer, EShape::Round, EStops::NotCamera, 34.f, 0.f, -20.f, 208.f, 6.f, 6.f, 0.f },
	{ SunreachTown::Dyer, EShape::Round, EStops::NotCamera, 34.f, 88.f, -20.f, 208.f, 6.f, 6.f, 0.f },
	{ SunreachTown::Dyer, EShape::Round, EStops::Everything, 74.f, -72.f, -20.f, 54.f, 31.f, 31.f, 0.f },    // vats
	{ SunreachTown::Dyer, EShape::Round, EStops::Everything, 80.f, -2.f, -20.f, 54.f, 31.f, 31.f, 0.f },
};
/** A Seeker arrives inside the west gate with the whole lane ahead, nearest the middle first. */
const FVector2D Arrivals[] = {
	{ -1300, -2250 }, { -1300, -2340 }, { -1300, -2160 }, { -1390, -2250 }, { -1390, -2340 }, { -1390, -2160 }, { -1210, -2250 },
	{ -1210, -2340 }, { -1210, -2160 }, { -1480, -2250 }, { -1480, -2340 }, { -1480, -2160 }, { -1300, -2430 }, { -1390, -2430 },
	{ -1480, -2430 }, { -1570, -2250 }, { -1570, -2340 }, { -1570, -2160 }, { -1390, -2070 }, { -1480, -2070 },
};
const FVector2D ArrivalView(3400, -2360); // what everybody faces: the east gate, and the valley through it
constexpr float HalfHeight = 92.f, Clear = 3.f;
// <<< layout
static_assert(UE_ARRAY_COUNT(Arrivals) == SunreachArrivals);

double Ground(const FVector& P) { return ReachTraversal::SurfaceZ(FVector2D(P.X, P.Y)); }

FTransform SiteAt(const ESite Site)
{
	const FSite& S = Sites[Site];
	return FTransform(FRotator(0, S.Yaw, 0), FVector(S.X, S.Y, ReachTraversal::SurfaceZ(FVector2D(S.X, S.Y))));
}

/** A point of a site in the world, standing on the ground there. */
FVector Standing(const ESite Site, const FVector2D& At)
{
	FVector P = SiteAt(Site).TransformPosition(FVector(At, 0));
	P.Z = Ground(P);
	return P;
}

void BuildSolids(ACalyxClearing* Clearing, USceneComponent* Root)
{
	const bool bAffectNav = ReachNavigation::IsAuthorityNavWorld(Clearing->GetWorld());
	int32 Count = 0;
	const auto Add = [&](const EShape Shape, const EStops Stops, const float Base, const float Top, const FVector2D& Half, const FVector& Foot, const FRotator& Turn)
	{
		const FName Name(*FString::Printf(TEXT("CampSolid%d"), Count++));
		UShapeComponent* C = nullptr;
		double Middle = (Base + Top) * 0.5;
		if (Shape == EShape::Box)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(Clearing, Name);
			Box->InitBoxExtent(FVector(Half, (Top - Base) * 0.5));
			C = Box;
		}
		else
		{
			// As in the workshop: the lower cap is buried, so only the top is domed.
			const float Low = Base - Half.X;
			UCapsuleComponent* Round = NewObject<UCapsuleComponent>(Clearing, Name);
			Round->InitCapsuleSize(Half.X, (Top - Low) * 0.5f);
			Round->CanCharacterStepUpOn = ECB_No;
			Middle = (Low + Top) * 0.5;
			C = Round;
		}
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Static);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		if (Stops == EStops::Camera) C->SetCollisionResponseToAllChannels(ECR_Ignore);
		if (Stops != EStops::Everything) C->SetCollisionResponseToChannel(ECC_Camera, Stops == EStops::Camera ? ECR_Block : ECR_Ignore);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(bAffectNav && Stops != EStops::Camera);
		C->SetupAttachment(Root);
		C->SetRelativeLocationAndRotation(Foot + FVector(0, 0, Middle), Turn);
		C->RegisterComponent();
	};
	for (const FSolid& S : Solids)
	{
		FVector Foot = SiteAt(S.Site).TransformPosition(FVector(S.X, S.Y, 0));
		if (S.bOwn) Foot.Z = Ground(Foot);
		Add(S.Shape, S.Stops, S.Base, S.Top, FVector2D(S.HalfX, S.HalfY), Foot, FRotator(S.Pitch, Sites[S.Site].Yaw + S.Yaw, 0));
	}
	for (const FTownSolid& S : TownSolids)
	{
		const SunreachTown::FBuilding& B = SunreachTown::Buildings[S.Site];
		const FTransform Site(FRotator(0, B.Yaw, 0), FVector(B.X, B.Y, ReachTraversal::SurfaceZ(FVector2D(B.X, B.Y))));
		Add(S.Shape, S.Stops, S.Base, S.Top, FVector2D(S.HalfX, S.HalfY), Site.TransformPosition(FVector(S.X, S.Y, 0)), FRotator(0, B.Yaw + S.Yaw, 0));
	}
	for (const SunreachTown::FFence& F : SunreachTown::Fences) // in short lengths, so the top follows the ground
	{
		const FVector2D A(F.AX, F.AY), Along = FVector2D(F.BX, F.BY) - A;
		const int32 Parts = FMath::Max(1, FMath::RoundToInt32(Along.Size() / 120));
		for (int32 K = 0; K < Parts; ++K)
		{
			const FVector2D P = A + Along * ((K + .5) / Parts);
			Add(EShape::Box, F.bStone ? EStops::Everything : EStops::NotCamera, -50.f, F.bStone ? 66.f : 100.f, FVector2D(Along.Size() / Parts * .5 + 2, F.bStone ? 16. : 6.),
				FVector(P, ReachTraversal::SurfaceZ(P)), FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)), 0));
		}
	}
	for (const FVector2D& P : SunreachTown::Lamps) Add(EShape::Round, EStops::NotCamera, -20.f, 270.f, FVector2D(7), FVector(P, ReachTraversal::SurfaceZ(P)), FRotator::ZeroRotator);
	UE_LOG(LogCalyx, Display, TEXT("Sunreach Camp: %d solids, stash at %s, forge at %s"), Count, *SunreachStashPosition().ToCompactString(), *SunreachForgePosition().ToCompactString());
}

// ---------------------------------------------------------------- what it is made of

enum EStuff : int32 { Frame, Cloth, Stone, Sway, Ember, StuffCount };
const TCHAR* const Materials[] = {
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopCloth.M_WorkshopCloth"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopStone.M_WorkshopStone"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCloth.M_RelayCloth"), // vertex alpha is how far it sways
	TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"),   // breathes by itself, in the vertex colour
};
static_assert(UE_ARRAY_COUNT(Materials) == StuffCount);

/** One row of a texture sheet. U runs along the grain and repeats every Span cm. */
struct FBand { EStuff Stuff; float Lo, Hi, Span; };
const FBand Grey = { Frame, .005f, .212f, 130.f }, Warm = { Frame, .226f, .343f, 130.f }, Carved = { Frame, .351f, .403f, 110.f },
	Rope = { Frame, .411f, .464f, 34.f }, Wicker = { Frame, .473f, .559f, 150.f }, Wire = { Frame, .566f, .652f, 60.f },
	Copper = { Frame, .661f, .729f, 110.f }, Iron = { Frame, .739f, .777f, 80.f }, Enamel = { Frame, .786f, .855f, 210.f },
	Leather = { Frame, .863f, .902f, 110.f }, Clay = { Frame, .909f, .934f, 60.f }, Yarn = { Frame, .943f, .995f, 50.f },
	Red = { Cloth, .015f, .110f, 250.f }, Ochre = { Cloth, .150f, .225f, 250.f }, Teal = { Cloth, .385f, .428f, 250.f },
	Masonry = { Stone, 0.f, 1.f, 100.f }, Glow = { Ember, 0.f, 1.f, 100.f };

using FTint = FLinearColor;
const FTint White(.98f, .98f, .98f), Sand(.46f, .36f, .21f), Soot(.17f, .13f, .085f), Coal(.20f, .19f, .19f), Hot(1.f, .22f, .030f), Lamp(.85f, .40f, .10f);
// For the plain weave of the swaying cloth
const FTint Rust(.66f, .17f, .10f), Gold(.95f, .62f, .22f), Cream(.98f, .97f, .92f), Lake(.14f, .38f, .46f), Char(.07f, .07f, .08f);

FTint Dim(const FTint& C, const float K) { return FTint(FMath::Min(C.R * K, 1.f), FMath::Min(C.G * K, 1.f), FMath::Min(C.B * K, 1.f), C.A); }

struct FPoint
{
	FVector P = FVector::ZeroVector;
	FVector Out = FVector::UpVector;    // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D::ZeroVector;
	FTint C = White;
	FVector N = FVector::ZeroVector;    // zero: worked out from the neighbours
};

/** Collects every piece of the camp into one list of triangles per material. */
class FCraft
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FRandomStream Dice{ 1106 };
	FTransform At;              // the piece being made, in the world
	double Floor = -1e9;        // things darken a little where they meet this height
	float Damp = .3f;           // the aged stone's moss and stain

	float Roll(const float A, const float B) { return float(Dice.FRandRange(A, B)); }

	void Begin(const ESite InSite) { Site = SiteAt(InSite); At = Site; Floor = Site.GetLocation().Z; }
	/** Measured from the site's ground. */
	void Put(const FVector& Where, const FRotator& Turn = FRotator::ZeroRotator) { At = FTransform(Turn, Where) * Site; Floor = Site.GetLocation().Z; }
	/** Standing on the ground under the piece. */
	void Stand(const double X, const double Y, const double Yaw = 0)
	{
		At = FTransform(FRotator(0, Yaw, 0), FVector(X, Y, 0)) * Site;
		FVector P = At.GetLocation();
		P.Z = Floor = Ground(P);
		At.SetLocation(P);
	}
	FVector Local(const FVector& World) const { return At.InverseTransformPosition(World); }

	/** A sheet of NU by NV cells. bLoop joins the last column to the first. */
	void Grid(const EStuff Stuff, const int32 NU, const int32 NV, const bool bLoop, TFunctionRef<FPoint(int32, int32)> Make)
	{
		const int32 Wide = NU + 1, Num = Wide * (NV + 1);
		TArray<FPoint, TInlineAllocator<128>> Q;
		TArray<FVector, TInlineAllocator<128>> Sum;
		Q.Reserve(Num);
		Sum.Init(FVector::ZeroVector, Num);
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				FPoint P = Make(I, J);
				P.P = At.TransformPosition(P.P);
				P.Out = At.TransformVectorNoScale(P.Out);
				if (!P.N.IsZero()) P.N = At.TransformVectorNoScale(P.N);
				Q.Add(P);
			}
		double Facing = 0;
		for (int32 J = 0; J < NV; ++J)
			for (int32 I = 0; I < NU; ++I)
			{
				const int32 A = J * Wide + I, B = A + 1, D = A + Wide, C = D + 1;
				const FVector Face = FVector::CrossProduct(Q[C].P - Q[A].P, Q[D].P - Q[B].P);
				Facing += Face | (Q[A].Out + Q[B].Out + Q[C].Out + Q[D].Out);
				for (const int32 K : { A, B, C, D }) Sum[K] += Face;
			}
		if (bLoop)
			for (int32 J = 0; J <= NV; ++J) Sum[J * Wide] = Sum[J * Wide + NU] = Sum[J * Wide] + Sum[J * Wide + NU];
		const double Flip = Facing < 0 ? -1 : 1;

		FSection& S = Sections[Stuff];
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FPoint& P = Q[K];
				const FVector N = (P.N.IsZero() ? Sum[K] * Flip : P.N).GetSafeNormal(UE_SMALL_NUMBER, P.Out.GetSafeNormal());
				// The normal maps need to know which way U and V run across the surface.
				const FPoint &L = Q[K - (I > 0)], &R = Q[K + (I < NU)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
				const FVector Pi = R.P - L.P, Pj = D.P - U.P;
				const FVector2D Ui = R.UV - L.UV, Uj = D.UV - U.UV;
				const double Det = Ui.X * Uj.Y - Ui.Y * Uj.X;
				FVector T = FVector::ZeroVector, B = FVector::ZeroVector;
				if (FMath::Abs(Det) > 1e-9)
				{
					T = (Pi * Uj.Y - Pj * Ui.Y) / Det;
					B = (Pj * Ui.X - Pi * Uj.X) / Det;
				}
				T = (T - N * (N | T)).GetSafeNormal();
				if (T.IsZero()) { FVector Unused; N.FindBestAxisVectors(T, Unused); }
				FTint C = P.C;
				if (Stuff != Ember && Stuff != Sway) C = Dim(C, FMath::Lerp(.58f, 1.f, FMath::SmoothStep(0.f, 18.f, float(P.P.Z - Floor))));
				S.V.Add({ FVector3f(P.P - Origin()), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, FVector2f(P.UV), C });
			}
		const auto Triangle = [&](const int32 A, const int32 B, const int32 C)
		{
			if (FVector::CrossProduct(Q[B].P - Q[A].P, Q[C].P - Q[A].P).SizeSquared() < 1e-6) return; // fans and points
			S.I.Append({ First + A, First + (Flip > 0 ? C : B), First + (Flip > 0 ? B : C) }); // Unreal's front faces wind the other way round
		};
		for (int32 J = 0; J < NV; ++J)
			for (int32 I = 0; I < NU; ++I)
			{
				const int32 A = J * Wide + I, B = A + 1, D = A + Wide, C = D + 1;
				Triangle(A, B, C);
				Triangle(A, C, D);
			}
	}

	/** A block with its edges taken off. */
	void Block(const FBand& B, const FVector& Centre, const FVector& Half, const FTint& Tint, const float Edge = .6f, const FQuat& Turn = FQuat::Identity)
	{
		const double Bevel = FMath::Min3((double)Edge, Half.GetMin() * .45, 6.0);
		const FVector In = Half - FVector(Bevel);
		const int32 Long = Half.X >= Half.Y && Half.X >= Half.Z ? 0 : Half.Y >= Half.Z ? 1 : 2;
		const float U0 = Roll(0, 1), V0 = Roll(0, 1);
		const FTint Worn = Dim(Tint, 1.25f);
		const auto Map = [&](const FVector& P, const int32 Axis)
		{
			if (B.Stuff == Stone) return FVector2D(Damp, V0);
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			const int32 Along = Long != Axis ? Long : Half[One] >= Half[Two] ? One : Two, Across = 3 - Axis - Along;
			const double Room = B.Hi - B.Lo, Take = FMath::Min(2 * Half[Across] / B.Span, Room);
			return FVector2D(U0 + P[Along] / B.Span, B.Lo + (Room - Take) * V0 + Take * (.5 + .5 * P[Across] / Half[Across]));
		};
		const auto Corner = [&](const FVector& P, const FVector& Out, const int32 Axis, const FTint& C)
		{
			FPoint Q;
			Q.P = Centre + Turn.RotateVector(P);
			Q.Out = Turn.RotateVector(Out);
			Q.UV = Map(P, Axis);
			Q.C = C;
			return Q;
		};
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			for (const double Sign : { -1., 1. })
			{
				FVector Out = FVector::ZeroVector;
				Out[Axis] = Sign;
				Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
				{
					FVector P;
					P[Axis] = Sign * Half[Axis]; P[One] = (I * 2 - 1) * In[One]; P[Two] = (J * 2 - 1) * In[Two];
					return Corner(P, Out, Axis, Tint);
				});
				for (const double Other : { -1., 1. }) // the four edges that run along Axis
				{
					FVector Lean = FVector::ZeroVector;
					Lean[One] = Sign; Lean[Two] = Other;
					Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
					{
						FVector P;
						P[Axis] = (I * 2 - 1) * In[Axis]; P[One] = Sign * (J ? In : Half)[One]; P[Two] = Other * (J ? Half : In)[Two];
						return Corner(P, Lean, One, Worn);
					});
				}
			}
		}
		for (int32 K = 0; K < 8; ++K)
		{
			const FVector Sign(K & 1 ? 1 : -1, K & 2 ? 1 : -1, K & 4 ? 1 : -1);
			Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
			{
				FVector P = In;
				const int32 Tip = J ? 2 : I;
				P[Tip] = Half[Tip];
				return Corner(P * Sign, Sign, 0, Worn);
			});
		}
	}

	/** Turned round local Z. Line is radius and height, from the foot up and then down the inside if there is one. Sharp corners stay sharp. */
	void Lathe(const FBand& B, const TArray<FVector2D>& Line, const int32 Sides, const FTint& Tint, const FTransform& Own = FTransform::Identity)
	{
		double Widest = 0;
		for (const FVector2D& L : Line) Widest = FMath::Max(Widest, L.X);
		const double Turns = FMath::Max(1, FMath::RoundToInt32(UE_TWO_PI * Widest / B.Span)), U0 = Roll(0, 1), Mossy = Roll(0, 1);
		const auto Normal = [&Line](const int32 K) { const FVector2D D = Line[K + 1] - Line[K]; return FVector2D(D.Y, -D.X).GetSafeNormal(); };
		for (int32 K = 0; K + 1 < Line.Num(); ++K)
		{
			const double Long = (Line[K + 1] - Line[K]).Size();
			if (Long < .01) continue;
			const FVector2D Mine = Normal(K);
			FVector2D Ends[2] = { Mine, Mine };
			if (K > 0) { const FVector2D Other = Normal(K - 1); if ((Mine | Other) > .6) Ends[0] = (Mine + Other).GetSafeNormal(); }
			if (K + 2 < Line.Num()) { const FVector2D Other = Normal(K + 1); if ((Mine | Other) > .6) Ends[1] = (Mine + Other).GetSafeNormal(); }
			const double Take = FMath::Min(Long / B.Span, double(B.Hi - B.Lo));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = UE_TWO_PI * (I % Sides) / Sides;
				const FVector Round(FMath::Cos(A), FMath::Sin(A), 0);
				FPoint Q;
				Q.P = Own.TransformPosition(Round * Line[K + J].X + FVector(0, 0, Line[K + J].Y));
				Q.N = Q.Out = Own.TransformVectorNoScale(Round * Ends[J].X + FVector(0, 0, Ends[J].Y));
				Q.UV = B.Stuff == Stone ? FVector2D(Damp, Mossy) : FVector2D(U0 + Turns * I / Sides, B.Hi - Take * J);
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** A round bar along a path. The grain runs along it. */
	void Tube(const FBand& B, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint, const bool bCaps = true)
	{
		const int32 Last = Path.Num() - 1;
		TArray<FVector, TInlineAllocator<64>> Along, Side;
		TArray<double, TInlineAllocator<64>> Length;
		double Run = 0;
		for (int32 K = 0; K <= Last; ++K)
		{
			const FVector D = (Path[FMath::Min(K + 1, Last)] - Path[FMath::Max(K - 1, 0)]).GetSafeNormal();
			FVector X = K ? Side[K - 1] : FMath::Abs(D.Z) < .9 ? FVector::UpVector : FVector::ForwardVector;
			X = (X - D * (D | X)).GetSafeNormal();
			if (K) Run += (Path[K] - Path[K - 1]).Size();
			Along.Add(D); Side.Add(X); Length.Add(Run);
		}
		const auto Radius = [&Radii](const int32 K) { return Radii[FMath::Min(K, Radii.Num() - 1)]; };
		const double U0 = Roll(0, 1), Room = B.Hi - B.Lo, Take = FMath::Min(UE_TWO_PI * Radius(0) / B.Span, Room), V0 = B.Lo + (Room - Take) * Roll(0, 1);
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = UE_TWO_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		Grid(B.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FPoint Q;
			Q.N = Q.Out = Spoke(I, K);
			Q.P = Path[K] + Q.N * Radius(K);
			Q.UV = B.Stuff == Stone ? FVector2D(Damp, V0) : FVector2D(U0 + Length[K] / B.Span, V0 + Take * I / Sides);
			Q.C = Tint;
			return Q;
		});
		if (!bCaps) return;
		for (const int32 K : { 0, Last })
		{
			if (Radius(K) < .8) continue;
			const FVector Out = Along[K] * (K ? 1. : -1.);
			const double Fit = FMath::Min(1. / B.Span, Room * .48 / Radius(K));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = UE_TWO_PI * (I % Sides) / Sides, R = J * Radius(K);
				FPoint Q;
				Q.N = Q.Out = Out;
				Q.P = Path[K] + Spoke(I, K) * R;
				Q.UV = FVector2D(U0 + FMath::Cos(A) * R * Fit, (B.Lo + B.Hi) * .5 + FMath::Sin(A) * R * Fit);
				Q.C = Dim(Tint, 1.1f);
				return Q;
			});
		}
	}

	/** A pole or bar, with a little bend to it. */
	void Pole(const FBand& B, const FVector& A, const FVector& Z, const double R0, const double R1, const int32 Sides, const FTint& Tint, const double Bend = 0)
	{
		if (Bend == 0) { Tube(B, { A, Z }, { R0, R1 }, Sides, Tint); return; }
		const FVector D = (Z - A).GetSafeNormal();
		FVector X, Y;
		D.FindBestAxisVectors(X, Y);
		const FVector Off = X * Roll(-1, 1) + Y * Roll(-1, 1);
		TArray<FVector> Path;
		TArray<double> Radii;
		for (int32 K = 0; K <= 6; ++K)
		{
			const double T = K / 6.;
			Path.Add(FMath::Lerp(A, Z, T) + (Off * FMath::Sin(T * UE_PI) + X * .35 * FMath::Sin(T * 8)) * Bend);
			Radii.Add(FMath::Lerp(R0, R1, T) * (1 + .05 * FMath::Sin(T * 11 + Off.X * 5)));
		}
		Tube(B, Path, Radii, Sides, Tint);
	}

	/** Cord wound round a joint. */
	void Coil(const FVector& Centre, const FVector& Axis, const double Radius, const int32 Turns, const double Thick = .9, const FBand& B = Rope, const FTint& Tint = White)
	{
		FVector X, Y;
		const FVector D = Axis.GetSafeNormal();
		D.FindBestAxisVectors(X, Y);
		TArray<FVector> Path;
		for (int32 K = 0; K <= Turns * 10; ++K)
		{
			const double A = UE_TWO_PI * K / 10;
			Path.Add(Centre + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * Radius + D * Thick * 1.9 * (K / 10. - Turns * .5));
		}
		Tube(B, Path, { Thick }, 5, Tint, false);
	}

	void Ball(const FBand& B, const FVector& Centre, const double R, const FTint& Tint)
	{
		TArray<FVector2D> Line;
		for (int32 K = 0; K <= 6; ++K) Line.Add(FVector2D(FMath::Max(FMath::Sin(K * UE_DOUBLE_PI / 6), .002), -FMath::Cos(K * UE_DOUBLE_PI / 6)) * R);
		Lathe(B, Line, 12, Tint, FTransform(FRotator(Roll(-40, 40), Roll(0, 360), 0), Centre));
	}

	/** A cloth on a pole's arm, hung from the local origin and facing +X. Shapes are sewn to both sides: centimetres, Z down from the top. */
	struct FShape { TArray<FVector2D> Outline; FTint C; };
	void Banner(const double Width, const double Height, const FTint& Field, const TArray<FShape>& Sign)
	{
		const double Trim = 15;
		const auto Hang = [&](const double Y, const double Z, const double Lift)
		{
			const double Down = FMath::Clamp(-Z / Height, 0., 1.3);
			FPoint Q;
			// Everything sewn on shares the field's normal and sway, so the layers move as one.
			Q.P = FVector(1.7 * Down * FMath::Sin(Y * .115 + Z * .045) + Lift, Y * (1 - .05 * Down), Z);
			Q.N = Q.Out = FVector::ForwardVector;
			Q.C.A = float(.30 * Down);
			return Q;
		};
		const auto Weave = [&](const double Y, const double Z) { return FVector2D(.702 + .056 * (Y / Width + .5), .715 + .17 * FMath::Clamp(-Z / Height, 0., 1.)); };
		const auto Dyed = [](FPoint Q, const FTint& C) { Q.C = FTint(C.R, C.G, C.B, Q.C.A); return Q; };
		Grid(Sway, 4, 9, false, [&](const int32 I, const int32 J)
		{
			const double Y = Width * (I / 4. - .5), Z = -(Height - Trim) * J / 9.;
			FPoint Q = Dyed(Hang(Y, Z, 0), Dim(Field, 1.f - .12f * (I & 1)));
			Q.UV = Weave(Y, Z);
			return Q;
		});
		Grid(Sway, 4, 3, false, [&](const int32 I, const int32 J) // the relay pennants' own toothed border
		{
			FPoint Q = Dyed(Hang(Width * (I / 4. - .5), -(Height - Trim) - Trim * J / 3., 0), White);
			Q.UV = FVector2D(.196 - .190 * J / 3., .645 + .26 * I / 4.);
			return Q;
		});
		const int32 Tassels = FMath::RoundToInt32(Width / 8);
		for (int32 K = 0; K < Tassels; ++K)
			Grid(Sway, 1, 3, false, [&](const int32 I, const int32 J)
			{
				const double Y = Width * ((K + .5) / Tassels - .5), Z = -Height + 1 - 3.2 * J;
				FPoint Q = Dyed(Hang(Y + (I - .5) * (3.4 - .8 * FMath::Abs(J - 1.)), Z, .2), K & 1 ? Gold : Rust);
				Q.UV = Weave(Y + I * 2, Z + 30);
				return Q;
			});
		for (const double Face : { -.9, .9 })
			for (const FShape& S : Sign)
			{
				FVector2D Middle = FVector2D::ZeroVector;
				for (const FVector2D& P : S.Outline) Middle += P / S.Outline.Num();
				const int32 Num = S.Outline.Num();
				Grid(Sway, Num, 3, true, [&](const int32 I, const int32 J)
				{
					const FVector2D P = FMath::Lerp(Middle, S.Outline[I % Num], J / 3.);
					FPoint Q = Dyed(Hang(P.X, P.Y, Face), S.C);
					Q.UV = Weave(P.X, P.Y);
					return Q;
				});
			}
	}

	/** A cord with small cloths on it, between two places in the world. */
	void Garland(const FVector& A, const FVector& Z, const double Sag, const int32 Flags)
	{
		At = FTransform::Identity;
		Floor = -1e9;
		const auto Along = [&](const double T) { return FMath::Lerp(A, Z, T) - FVector(0, 0, Sag * 4 * T * (1 - T)); };
		TArray<FVector> Path;
		for (int32 K = 0; K <= 14; ++K) Path.Add(Along(K / 14.));
		Tube(Rope, Path, { .55 }, 5, White, false);
		const FTint Dyes[] = { Rust, Cream, Lake, Gold };
		const FVector Out = FVector::CrossProduct(FVector::UpVector, Z - A).GetSafeNormal();
		for (int32 F = 0; F < Flags; ++F)
		{
			const double T0 = (F + 1.) / (Flags + 1), Half = 7.5 / (Z - A).Size(), Tall = Roll(17, 23), U0 = .702 + .03 * (F % 2), V0 = Roll(.715f, .80f);
			const FTint Dye = Dyes[F % 4];
			Grid(Sway, 2, 4, false, [&](const int32 I, const int32 J)
			{
				const double Down = J / 4., Taper = J < 3 ? 1 - .1 * Down : .12; // squared shoulders, then a point
				FPoint Q;
				Q.P = Along(T0 + (I - 1) * Half * Taper) - FVector(0, 0, Tall * Down);
				Q.N = Q.Out = Out;
				Q.UV = FVector2D(U0 + .013 * I, V0 + .08 * Down);
				Q.C = FTint(Dye.R, Dye.G, Dye.B, float(.34 * Down));
				return Q;
			});
		}
	}

	static const FVector& Origin() { static const FVector O(200, -2850, 0); return O; }

private:
	FTransform Site;
};

// ---------------------------------------------------------------- the forge

void MakeForge(FCraft& M)
{
	M.Begin(Forge);

	// Hearth: three staggered courses of the terrace's own stone, blackened towards the top
	const double Joints[3][4] = { { -74, -20, 28, 74 }, { -74, -34, 18, 74 }, { -74, -12, 36, 74 } };
	const double Rows[] = { -24, 14, 45, 72 };
	for (int32 Row = 0; Row < 3; ++Row)
		for (int32 K = 0; K < 3; ++K)
		{
			const double A = Joints[Row][K], B = Joints[Row][K + 1];
			M.Damp = .34f - .15f * Row;
			M.Block(Masonry, FVector(M.Roll(-1, 1), (A + B) / 2, (Rows[Row] + Rows[Row + 1]) / 2), FVector(45, (B - A) / 2 - .4, (Rows[Row + 1] - Rows[Row]) / 2 - .3),
				Dim(Sand, M.Roll(.74f, 1.1f) * (Row == 2 ? .62f : 1.f)), 2.4f, FQuat(FVector::UpVector, M.Roll(-.012f, .012f)));
		}
	M.Damp = .05f;
	for (int32 K = 0; K < 2; ++K) // fire wall
		M.Block(Masonry, FVector(-37, K ? 29.5 : -33, 99), FVector(8.5, K ? 32 : 28.5, K ? 27 : 30), Dim(Soot, K ? 1.3f : 1.f), 2.2f);
	for (int32 K = 0; K < 11; ++K) // rim
	{
		const bool bFront = K < 5;
		const double Side = K < 8 ? -1 : 1, Step = bFront ? -50. + 25. * K : 26. - 23. * ((K - 5) % 3);
		M.Block(Masonry, bFront ? FVector(37, Step, 75) : FVector(Step - 2, Side * 60, 75), bFront ? FVector(6, 11.4, M.Roll(4, 6)) : FVector(10.6, 7, M.Roll(4, 6)),
			Dim(Soot, M.Roll(1.1f, 1.9f)), 1.6f, FQuat(FVector::UpVector, M.Roll(-.07f, .07f)));
	}

	// Coals, with dark lumps over them so the light comes up through the gaps
	M.Put(FVector(2, 0, 71));
	M.Lathe(Glow, { { 27, 0 }, { 22, 4 }, { 12, 7 }, { .05, 8 } }, 16, Hot);
	M.Lathe(Masonry, { { 38, .9 }, { 24, 2.2 } }, 18, Dim(Soot, .6f)); // ash
	for (int32 K = 0; K < 30; ++K)
	{
		const double A = K * 2.4, R = 27 * FMath::Sqrt((K + .5) / 30);
		const double S = M.Roll(2.2f, 4.4f);
		M.Block(Iron, FVector(R * FMath::Cos(A), R * FMath::Sin(A), 7.6 - R * .2), FVector(S, S * M.Roll(.6f, 1), S * M.Roll(.5f, .8f)), Dim(Coal, M.Roll(.6f, 1.4f)), .9f,
			FRotator(M.Roll(-30, 30), M.Roll(0, 360), M.Roll(-30, 30)).Quaternion());
	}
	M.Put(FVector::ZeroVector);
	const FVector Cold(66, -24, 87), Lit(4, -5, 80), Turned = FMath::Lerp(Cold, Lit, .66);
	M.Pole(Iron, Cold, Turned, 1.1, 1.1, 7, White); // a blade blank left to heat
	M.Pole(Glow, Turned, Lit, 1.15, 1.0, 7, FTint(1.f, .40f, .085f));
	M.Pole(Rope, FVector(68, -24.6, 87.2), FMath::Lerp(Cold, Lit, .2), 1.8, 1.7, 7, White);

	// The stoke hole in front: a grate with the fire behind it
	M.Block(Iron, FVector(45, 3, 28), FVector(1.5, 17, 14), Dim(White, .6f), .8f);
	M.Block(Glow, FVector(46.4, 3, 27), FVector(.5, 12, 8.5), Dim(Hot, .55f), .1f);
	for (int32 K = 0; K < 6; ++K) M.Block(Iron, FVector(47.4, -7 + 4 * K, 27), FVector(.8, .8, 10), White, .3f);
	M.Block(Iron, FVector(47.6, 3, 38), FVector(1, 14, 1.4), White, .4f);

	// Hood and chimney: beaten copper from a machine's flank, on four iron legs
	const double Low = 150, Top = 206;
	for (const double Skin : { 1., -1. })
		for (int32 S = 0; S < 4; ++S)
			M.Grid(Frame, 4, 4, false, [&](const int32 I, const int32 J)
			{
				const double T = J / 4., X = FMath::Lerp(40., 12., FMath::Pow(T, .8)), Y = FMath::Lerp(52., 12., FMath::Pow(T, .8)), A = I / 2. - 1;
				const double Dent = 1.1 * FMath::Sin(I * 2.1 + J * 1.7 + S * 2) * (I % 4 && J % 4 ? 1 : 0), Sx = S & 2 ? -1 : 1, Lay = Skin < 0 ? -.5 : 0;
				FPoint Q;
				Q.P = S & 1 ? FVector(A * X - 6, Sx * (Y + Dent + Lay), FMath::Lerp(Low, Top, T)) : FVector(Sx * (X + Dent + Lay) - 6, A * Y, FMath::Lerp(Low, Top, T));
				Q.Out = (S & 1 ? FVector(0, Sx, .6) : FVector(Sx, 0, .6)) * Skin;
				Q.UV = FVector2D(S * .31 + A * (S & 1 ? X : Y) / Copper.Span, FMath::Lerp(Copper.Hi, Copper.Lo, float(T)));
				Q.C = Skin < 0 ? FTint(.16f, .13f, .11f) : Dim(White, .78f + .2f * float(T));
				return Q;
			});
	for (const double S : { -1., 1. })
	{
		M.Block(Copper, FVector(-6 + S * 40, 0, Low), FVector(1.6, 53.5, 2.8), Dim(White, .85f), .7f);
		M.Block(Copper, FVector(-6, S * 52, Low), FVector(38.5, 1.6, 2.8), Dim(White, .85f), .7f);
		for (const double F : { -1., 1. }) M.Pole(Iron, FVector(-6 + F * 37, S * 49, 68), FVector(-6 + F * 38, S * 50, Low), 1.7, 1.5, 7, White);
	}
	M.Tube(Copper, { { -6, 0, Top - 3 }, { -6, 0, 236 }, { -8, 2, 252 }, { -14, 5, 268 }, { -16, 6, 284 }, { -16, 6, 304 } }, { 12.6, 12, 11.6, 11.4, 11.2, 11.2 }, 14, Dim(White, .9f), false);
	for (const double Z : { Top, 234. }) M.Lathe(Iron, { { 11.8, -2 }, { 13.6, -2 }, { 13.6, 2 }, { 11.8, 2 } }, 14, White, FTransform(FVector(-6, 0, Z)));
	M.Coil(FVector(-16, 6, 290), FVector::UpVector, 12.1, 3, .8, Wire);
	M.Lathe(Copper, { { 19, 311 }, { 20, 312 }, { 12, 318 }, { .05, 323 } }, 14, Dim(White, .8f), FTransform(FVector(-16, 6, 0)));
	M.Lathe(Copper, { { .05, 316 }, { 19, 311 } }, 14, Dim(White, .25f), FTransform(FVector(-16, 6, 0))); // its underside
	for (int32 K = 0; K < 3; ++K) { const FVector D = FRotator(0, 120 * K, 0).Vector() * 10.5; M.Pole(Iron, FVector(-16, 6, 296) + D, FVector(-16, 6, 314) + D, .7, .7, 5, White); }

	// Tools on a rail, over the front where the smith can reach them
	M.Pole(Iron, FVector(49, 24, 65), FVector(49, 68, 65), 1, 1, 6, White);
	for (const double Y : { 26., 66. }) M.Block(Iron, FVector(47, Y, 65), FVector(3, 1.4, 1.4), White, .3f);
	for (const double S : { -1., 1. }) // tongs
	{
		M.Tube(Iron, { { 50.5, 31 + S * 3.4, 62 }, { 50.5, 31 + S * 2, 48 }, { 50.5 + S * .7, 31, 39 }, { 50.5, 31 - S * 3, 34 }, { 50.5, 31 - S * .8, 28 } }, { .75, .85, 1, .9, .6 }, 6, White);
		M.Tube(Leather, { { 50.5, 31 + S * 3.45, 63 }, { 50.5, 31 + S * 2.5, 53 } }, { 1.15 }, 6, White);
	}
	M.Pole(Warm, FVector(50.6, 45, 31), FVector(50.6, 45, 66), 1.2, 1.0, 7, White); // cross-peen hammer, head up
	M.Block(Iron, FVector(51, 45, 64), FVector(2.3, 6.2, 2.3), White, .8f);
	M.Pole(Warm, FVector(50.4, 58, 36), FVector(50.4, 58, 64), .9, .9, 6, Dim(White, .8f)); // file
	M.Block(Iron, FVector(50.6, 58, 30), FVector(.5, 1.5, 8), White, .2f);
	M.Coil(FVector(50, 45, 65.5), FVector::RightVector, 1.5, 2, .4);

	// Bellows beside the hearth. The pleats are soft hide between two pear-shaped boards
	M.Put(FVector(6, -112, 0));
	constexpr int32 Half = 11, Loop = Half * 2;
	const auto Pear = [](const int32 I, const double Grow)
	{
		const int32 K = I % Loop;
		const double T = (K <= Half ? K : Loop - K) / double(Half), Side = K <= Half ? 1 : -1;
		const double Round = T < .32 ? FMath::Sqrt(FMath::Max(0., 1 - FMath::Square((.32 - T) / .32))) : 1;
		return FVector(Side * (Round * FMath::Lerp(20.5, 5., (double)FMath::SmoothStep(.35, 1., T)) + Grow * (T > 0 ? 1 : 0)), -26 + 50 * T - (T == 0 ? Grow : 0), T);
	};
	const auto Under = [](const double) { return 56.; };
	const auto Over = [](const double T) { return 86. - 20 * T; };
	M.Grid(Frame, Loop, 8, true, [&](const int32 I, const int32 J)
	{
		const FVector E = Pear(I, J & 1 ? -3.2 : -.3);
		FPoint Q;
		Q.P = FVector(E.X, E.Y, FMath::Lerp(Under(E.Z), Over(E.Z), J / 8.));
		Q.Out = FVector(E.X, E.Y + 6, 0);
		Q.UV = FVector2D(I * 7. / Leather.Span, FMath::Lerp(.871f, .893f, (J & 1) ? 1.f : 0.f));
		Q.C = Dim(White, J & 1 ? .55f : .95f);
		return Q;
	});
	for (int32 Board = 0; Board < 2; ++Board)
	{
		const auto Face = [&](const double T, const double Up) { return (Board ? Over(T) : Under(T) - 2.4) + Up * 2.4; };
		for (const double Up : { 0., 1. })
			M.Grid(Frame, Loop, 1, true, [&](const int32 I, const int32 J)
			{
				const FVector E = J ? Pear(I, .6) : FVector(0, -6, .4);
				FPoint Q;
				Q.P = FVector(E.X, E.Y, Face(E.Z, Up));
				Q.Out = FVector(0, 0, Up * 2 - 1);
				Q.UV = FVector2D(E.Y / Warm.Span, .285 + E.X / 420.);
				Q.C = Dim(White, .95f);
				return Q;
			});
		M.Grid(Frame, Loop, 1, true, [&](const int32 I, const int32 J)
		{
			const FVector E = Pear(I, .6);
			FPoint Q;
			Q.P = FVector(E.X, E.Y, Face(E.Z, J));
			Q.Out = FVector(E.X, E.Y + 6, 0);
			Q.UV = FVector2D(I * 7. / Warm.Span, .30 + .018 * J);
			Q.C = Dim(White, .8f);
			return Q;
		});
	}
	M.Block(Copper, FVector(0, 23, 60), FVector(6, 2, 7), Dim(White, .9f), .8f);
	M.Tube(Copper, { { 0, 24, 62 }, { 0, 32, 65 }, { 0, 42, 70 } }, { 4, 3, 2.4 }, 9, White);
	M.Pole(Warm, FVector(0, -6, 87), FVector(0, -34, 95), 1.7, 1.4, 7, White);
	M.Coil(FVector(0, -31, 94), FVector(0, -28, 8), 1.9, 4, .5, Leather);
	for (const double S : { -1., 1. })
	{
		M.Block(Grey, FVector(S * 13, -4, 50.5), FVector(2.6, 23, 2.8), Dim(White, .8f), .6f);
		for (const double E : { -20., 13. }) M.Pole(Grey, FVector(S * 17, E - 2, -18), FVector(S * 12, E, 50), 2.7, 2.5, 7, Dim(White, .85f));
	}
	M.Pole(Grey, FVector(-15, -20, 20), FVector(15, -20, 22), 1.7, 1.7, 6, Dim(White, .8f));

	// Anvil, on a stump that has been hit for years
	M.Stand(158, 50, -28);
	M.Tube(Grey, { { 0, 0, -16 }, { 0, 0, 0 }, { .5, 0, 24 }, { 0, 0, 46 } }, { 27, 24.5, 22.5, 22 }, 15, Dim(White, .82f));
	for (const double Z : { 11., 38. }) M.Lathe(Iron, { { 22.6, -1.6 }, { 24 - Z * .02, -1.6 }, { 24 - Z * .03, 1.6 }, { 22.2, 1.6 } }, 15, White, FTransform(FVector(.3, 0, Z)));
	M.Block(Iron, FVector(0, 0, 49), FVector(8.5, 14, 3), Dim(White, .8f), 1.2f);
	M.Block(Iron, FVector(0, 0, 55.5), FVector(5, 8, 4.5), Dim(White, .7f), 1.4f);
	M.Block(Iron, FVector(0, -2, 64.5), FVector(6.6, 15, 5), White, .9f);
	M.Tube(Iron, { { 0, 12, 64 }, { 0, 20, 65.2 }, { 0, 27, 67 }, { 0, 32, 68.5 } }, { 5, 4, 2.4, .5 }, 10, White);
	M.Pole(Warm, FVector(3, -19, 71), FVector(-4, 8, 71), 1.15, 1.05, 7, White);
	M.Block(Iron, FVector(-3.6, 6.6, 71.6), FVector(5.4, 2.1, 2.1), White, .7f, FQuat(FVector::UpVector, .26));
	M.Coil(FVector(13.5, -5, 47.2), FVector::UpVector, 5, 3, .5, Wire); // wire for the next grip

	// Quench barrel
	M.Stand(20, 104);
	M.Tube(Grey, { { 0, 0, -12 }, { 0, 0, 8 }, { 0, 0, 30 }, { 0, 0, 54 } }, { 21.5, 23.6, 24.6, 22.6 }, 16, Dim(White, .8f), false);
	M.Lathe(Warm, { { 22.6, 53 }, { 22.8, 55 }, { 20.4, 55 }, { 20, 47 } }, 16, Dim(White, .7f));
	M.Lathe(Iron, { { 20.4, 48 }, { .05, 48 } }, 16, FTint(.22f, .34f, .38f)); // still water
	for (const double Z : { 8., 42. }) M.Lathe(Copper, { { 23, -1.8 }, { 25, -1.8 }, { 25, 1.8 }, { 23, 1.8 } }, 16, Dim(White, .8f), FTransform(FVector(0, 0, Z)));
	M.Pole(Iron, FVector(6, -4, 30), FVector(15, -19, 74), 1, .9, 6, White);

	// Split logs between two stakes
	M.Stand(78, -118);
	for (int32 Row = 0; Row < 3; ++Row)
		for (int32 K = 0; K < 3 - (Row == 2); ++K)
		{
			const double Y = (K - (Row == 2 ? .5 : 1)) * 12.6 + (Row == 1 ? 1.5 : 0), Z = 5 + Row * 11.4, R = M.Roll(5.4f, 6.5f);
			M.Pole(Row & 1 ? Warm : Grey, FVector(-32 + M.Roll(-1, 2), Y, Z), FVector(32 + M.Roll(-2, 1), Y + M.Roll(-1, 1), Z), R, R * .95, 8, Dim(White, M.Roll(.7f, 1.f)));
		}
	for (const double X : { -20., 20. }) for (const double S : { -1., 1. }) M.Pole(Grey, FVector(X, S * 20.5, -14), FVector(X, S * 20, 42), 1.8, 1.5, 6, Dim(White, .7f));

	// Old-World plate waiting to be cut up, leaning on the terrace
	M.Stand(98, 134.5, -102);
	const FQuat Lean = FRotator(11, 0, 0).Quaternion();
	M.Block(Enamel, FVector(0, -4, 36), FVector(1.5, 29, 37), Dim(White, .9f), .7f, Lean);
	M.Block(Copper, FVector(5.5, 12, 24), FVector(1.1, 17, 24), Dim(White, .85f), .6f, FRotator(13, 0, 4).Quaternion());
	M.Coil(FVector(9, -16, 11), FVector(1, 0, .28), 11, 4, 1, Wire);

	// Banner: a hammer over an anvil, and three sparks
	M.Stand(250, -118);
	M.Pole(Grey, FVector(0, 0, -25), FVector(0, 0, 308), 4.8, 3.6, 9, Dim(White, .92f), 2.2);
	M.Pole(Grey, FVector(0, -7, 295), FVector(0, 66, 298), 2.4, 2, 7, White, .8);
	M.Pole(Grey, FVector(0, 2, 262), FVector(0, 24, 295), 1.6, 1.5, 6, Dim(White, .85f));
	M.Coil(FVector(0, 0, 295), FVector::UpVector, 5.1, 5);
	M.Coil(FVector(0, 0, 262), FVector::UpVector, 5.2, 3);
	for (int32 K = 0; K < 3; ++K) M.Block(Masonry, FRotator(0, 120 * K + 30, 0).RotateVector(FVector(11, 0, 1)), FVector(6, 8, 6), Dim(Sand, M.Roll(.7f, 1.f)), 2, FRotator(0, 120 * K + 34, 8).Quaternion());
	M.Lathe(Copper, { { 3.2, 306 }, { 4.4, 310 }, { 3.6, 316 }, { .05, 326 } }, 10, White);
	for (const double Y : { 10., 24., 38., 52., 61. }) M.Coil(FVector(0, Y, 296), FVector::RightVector, 2.7, 1, .5);
	const FTransform Sign = FTransform(FVector(0, 35, 293.5)) * M.At;
	M.At = Sign;
	const auto Tilted = [](const FVector2D& C, const double Degrees, const double HalfY, const double HalfZ)
	{
		TArray<FVector2D> Out;
		for (const FVector2D& P : { FVector2D(-HalfY, -HalfZ), FVector2D(HalfY, -HalfZ), FVector2D(HalfY, HalfZ), FVector2D(-HalfY, HalfZ) }) Out.Add(C + P.GetRotated(Degrees));
		return Out;
	};
	const auto Spark = [](const double Y, const double Z, const double S) { return TArray<FVector2D>{ { Y - S * .6, Z }, { Y, Z - S }, { Y + S * .6, Z }, { Y, Z + S } }; };
	M.Banner(54, 88, Rust, {
		{ { { -18, -49 }, { 13, -49 }, { 13, -43 }, { -18, -43 } }, Cream }, { { { 13, -49 }, { 24, -44 }, { 13, -43 } }, Cream },
		{ { { -8, -49 }, { 7, -49 }, { 4.5, -57 }, { -5.5, -57 } }, Cream }, { { { -5.5, -57 }, { 4.5, -57 }, { 11, -63 }, { -12, -63 } }, Cream },
		{ Tilted({ 6, -25 }, 38, 1.5, 12), Gold }, { Tilted({ -1.4, -15.6 }, 38, 8, 4), Char },
		{ Spark(-14, -35, 4), Gold }, { Spark(-20, -26, 3), Gold }, { Spark(18, -34, 3.2), Gold } });
}

// ---------------------------------------------------------------- the stash

void MakeStash(FCraft& M)
{
	M.Begin(Stash);
	const auto Post = [&M](const double X, const double Y, const double Top)
	{
		M.Pole(Grey, FVector(X, Y, -32), FVector(X, Y, Top), 5, 4, 9, Dim(White, .92f), 1.6);
	};
	Post(80, -112, 252); Post(80, 112, 318); Post(-72, -112, 168); Post(-72, 112, 168);
	M.Pole(Grey, FVector(85, -129, 241), FVector(85, 129, 243), 3.4, 3, 8, White, 1.5);
	M.Pole(Grey, FVector(-77, -129, 158), FVector(-77, 129, 157), 3.2, 2.9, 8, Dim(White, .9f), 1.5);
	for (const double S : { -1., 1. })
	{
		M.Pole(Grey, FVector(92, S * 107, 236), FVector(-84, S * 107, 150), 2.5, 2.3, 7, Dim(White, .85f), 1);
		M.Coil(FVector(82, S * 112, 242), FVector::UpVector, 6.4, 5);
		M.Coil(FVector(-74, S * 112, 157), FVector::UpVector, 6.4, 4);
	}

	// Awning: the workshop's own patchwork, continued
	const auto Canopy = [](const double U, const double V)
	{
		return FVector(FMath::Lerp(95., -87., V), FMath::Lerp(-129., 129., U),
			FMath::Lerp(247., 161., V) - 8 * FMath::Sin(UE_PI * V) * (.55 + .45 * FMath::Sin(UE_PI * U)) + 1.3 * FMath::Sin(U * 23) * FMath::Sin(UE_PI * V));
	};
	M.Grid(Cloth, 16, 9, false, [&](const int32 I, const int32 J)
	{
		FPoint Q;
		Q.P = Canopy(I / 16., J / 9.);
		Q.Out = FVector(-.4, 0, 1);
		Q.UV = FVector2D(.02 + I / 16., .006 + .365 * J / 9.);
		Q.C = Dim(White, .93f);
		return Q;
	});
	const FTint Dyes[] = { Rust, Cream, Lake, Gold };
	for (int32 F = 0; F < 9; ++F) // the valance. Only these move
		M.Grid(Sway, 2, 4, false, [&](const int32 I, const int32 J)
		{
			const double Down = J / 4., Taper = J < 3 ? 1 - .06 * J : .15;
			const FTint& D = Dyes[(F * 3) % 4];
			FPoint Q;
			Q.P = Canopy((F + .5 + (I - 1) * .44 * Taper) / 9, 0) + FVector(1, 0, 1 - (17 + 4 * (F % 2)) * Down);
			Q.N = Q.Out = FVector::ForwardVector;
			Q.UV = FVector2D(.704 + .02 * I, .72 + .018 * F + .02 * Down);
			Q.C = FTint(D.R, D.G, D.B, float(.26 * Down));
			return Q;
		});

	// The strongbox
	M.Put(FVector(-10, -46, 0));
	for (const double S : { -1., 1. }) M.Block(Grey, FVector(0, S * 34, 1), FVector(30, 6, 8), Dim(White, .7f), 1);
	for (int32 K = 0; K < 3; ++K) M.Block(Warm, FVector(0, 0, 14.5 + 11.6 * K), FVector(27.5 + .3 * (K & 1), 49, 5.7), Dim(White, .78f + .07f * K), .8f);
	M.Block(Carved, FVector(0, 0, 41.6), FVector(28.6, 50, 2.8), White, .7f);
	for (const double S : { -1., 1. })
	{
		M.Block(Copper, FVector(0, S * 29, 26), FVector(29, 3.2, 18.4), Dim(White, .9f), .5f);
		for (const double F : { -1., 1. }) M.Block(Iron, FVector(F * 26.4, S * 47.6, 26), FVector(2.8, 2.8, 18.6), White, .6f);
		M.Tube(Rope, { { -9, S * 49, 36 }, { -8, S * 53, 31 }, { 0, S * 54.5, 28 }, { 8, S * 53, 31 }, { 9, S * 49, 36 } }, { 1.3 }, 6, White);
		M.Coil(FVector(0, S * 54.5, 28), FVector::ForwardVector, 1.7, 5, .6, Leather);
	}
	for (int32 K = 0; K < 5; ++K) // the lid is five staves over a curve
	{
		const double A = FMath::DegreesToRadians(-58. + 29 * K);
		const FVector Out(FMath::Sin(A), 0, FMath::Cos(A));
		const FQuat Turn = FRotationMatrix::MakeFromZY(Out, FVector::RightVector).ToQuat();
		const FVector C(FMath::Sin(A) * 26.5, 0, 44 + (FMath::Cos(A) - .53) * 25);
		M.Block(Warm, C, FVector(7.2, 50, 1.9), Dim(White, .82f + .05f * (K & 1)), .7f, Turn);
		for (const double S : { -1., 1. }) M.Block(Copper, C + FVector(0, S * 29, 0) + Out * .7, FVector(7.3, 3.2, 1.9), Dim(White, .95f), .5f, Turn);
	}
	for (const double S : { -1., 1. }) // the curved ends
		M.Grid(Frame, 10, 1, false, [&](const int32 I, const int32 J)
		{
			const double A = FMath::DegreesToRadians(-62. + 12.4 * I);
			FPoint Q;
			Q.P = J ? FVector(FMath::Sin(A) * 26, S * 48, 44 + (FMath::Cos(A) - .53) * 25) : FVector(0, S * 48, 43);
			Q.N = Q.Out = FVector(0, S, 0);
			Q.UV = FVector2D(Q.P.X / Warm.Span, .24 + (Q.P.Z - 43) / 200);
			Q.C = Dim(White, .7f);
			return Q;
		});
	const FTransform Plate(FRotationMatrix::MakeFromZ(FVector::ForwardVector).ToQuat(), FVector(28, 0, 39));
	M.Lathe(Copper, { { 8.4, 0 }, { 8.4, 1.6 }, { 7, 2.6 }, { 4.6, 2.4 }, { 4.2, 1.4 }, { .05, 1.4 } }, 18, White, Plate); // the lock, shaped like the relay's broken ring
	M.Block(Enamel, FVector(30.2, 0, 39), FVector(.8, 2, 2), FTint(.25f, .75f, .72f), .4f, FRotator(0, 0, 45).Quaternion());

	// A rug where people kneel to sort their things
	M.Put(FVector::ZeroVector);
	M.Floor = -1e9; // it lies in the open, so it is not darkened
	M.Grid(Cloth, 10, 7, false, [&](const int32 I, const int32 J)
	{
		FPoint Q;
		const FVector World = M.At.TransformPosition(FVector(30 + 10 * J, -96 + 10 * I, 0));
		Q.P = M.Local(FVector(World.X, World.Y, Ground(World) + 2.2 + .5 * FMath::Sin(I * 1.9 + J * 1.3)));
		Q.UV = FVector2D(.648 + .0262 * I, .836 + .0135 * J);
		Q.C = Dim(White, 1.f);
		return Q;
	});

	// Baskets of yarn and finds
	M.Put(FVector(-16, 46, 0));
	M.Lathe(Wicker, { { 17, -8 }, { 19, 2 }, { 22.5, 14 }, { 23.5, 26 }, { 22, 38 } }, 18, Dim(White, .95f));
	M.Lathe(Rope, { { 22, 36.5 }, { 23.8, 38 }, { 22.5, 40.2 }, { 20.4, 39 }, { 20, 28 } }, 18, White);
	M.Lathe(Wicker, { { 20.2, 30 }, { .05, 32 } }, 14, Dim(White, .35f));
	M.Ball(Yarn, FVector(-6, -7, 36), 8.5, FTint(.55f, .10f, .05f));
	M.Ball(Yarn, FVector(7, -3, 37), 8, FTint(.80f, .47f, .13f));
	M.Ball(Yarn, FVector(-1, 9, 36), 8, FTint(.10f, .27f, .28f));
	M.Put(FVector(8, 84, 0));
	M.Lathe(Wicker, { { 12, -8 }, { 14, 2 }, { 15.8, 14 }, { 14.6, 25 } }, 16, Dim(White, .8f));
	M.Lathe(Wicker, { { 16.4, 25 }, { 16.4, 27.5 }, { 9, 31 }, { .05, 32.5 } }, 16, White);
	M.Lathe(Rope, { { 2, 32 }, { 3, 34 }, { 1.6, 36 }, { .05, 36.4 } }, 8, White);

	// The shelf at the back
	M.Put(FVector(-60, 0, 0));
	for (const double Z : { 46., 92. })
		for (int32 K = 0; K < 2; ++K) M.Block(Grey, FVector(K * 13.4 - 6.7, M.Roll(-2, 2), Z + M.Roll(-.3f, .3f)), FVector(6.4, 105, 1.9), Dim(White, M.Roll(.75f, .95f)), .7f);
	for (const double Y : { -98., 0., 98. })
	{
		for (const double X : { -11., 11. }) M.Pole(Grey, FVector(X, Y, -18), FVector(X, Y, 95), 2.3, 2.1, 7, Dim(White, .8f));
		for (const double Z : { 42.5, 88.5 }) M.Pole(Grey, FVector(-13, Y, Z), FVector(13, Y, Z), 1.8, 1.8, 6, Dim(White, .8f));
	}
	const auto Jar = [&M](const double Y, const double Z, const double S, const FTint& T)
	{
		M.Lathe(Clay, { { 6.5 * S, 0 }, { 10 * S, 7 * S }, { 10.5 * S, 13 * S }, { 7 * S, 21 * S }, { 5.2 * S, 24 * S }, { 6.6 * S, 27 * S }, { 5.4 * S, 27 * S }, { 4.4 * S, 22 * S } }, 16, T, FTransform(FVector(0, Y, Z)));
		M.Lathe(Clay, { { 4.8 * S, 23 * S }, { .05, 23 * S } }, 10, Dim(T, .15f), FTransform(FVector(0, Y, Z)));
	};
	Jar(-82, 94, 1.05, White); Jar(-58, 94, .8, FTint(.72f, .62f, .55f)); Jar(84, 94, .95, FTint(.55f, .62f, .60f));
	M.Coil(FVector(0, -82, 94 + 24), FVector::UpVector, 6, 2, .6);
	const auto Roll = [&M](const FBand& B, const double X, const double Y, const double Z, const double R)
	{
		M.Tube(B, { { X, Y - 21, Z }, { X + .6, Y - 7, Z }, { X - .4, Y + 7, Z }, { X, Y + 21, Z } }, { R * .96, R, R * 1.02, R * .95 }, 12, White);
		for (const double E : { -12., 12. }) M.Coil(FVector(X, Y + E, Z), FVector::RightVector, R + .5, 2, .55);
	};
	Roll(Red, -5, -12, 101.4, 7.2); Roll(Ochre, 7, -10, 100.4, 6.3); Roll(Teal, 1, -11, 112, 6.4);
	M.Block(Grey, FVector(0, 48, 103), FVector(10, 15, 9), Dim(White, .85f), .7f); // a small crate, strapped
	for (const double S : { -1., 1. }) M.Block(Leather, FVector(0, 48 + S * 8, 103), FVector(10.5, 1.7, 9.5), White, .3f);
	M.Block(Ochre, FVector(0, 48, 114.5), FVector(8.5, 12, 2.4), White, 1.1f);
	M.Block(Red, FVector(.5, 48.6, 119), FVector(8, 11.4, 2.1), White, 1.f);

	// A lantern by the way in
	M.Put(FVector(88, -94, 0));
	M.Tube(Rope, { { -1, 0, 243 }, { 0, 0, 226 }, { 0, 0, 212 } }, { .6 }, 5, White, false);
	M.Lathe(Copper, { { 8, 199 }, { 8.4, 200 }, { 5, 205 }, { 1.6, 208 }, { 1.4, 212 }, { .05, 213 } }, 12, White);
	M.Lathe(Glow, { { .05, 183 }, { 4.6, 183 }, { 5.2, 190 }, { 4.4, 199 } }, 12, Lamp);
	M.Lathe(Copper, { { .05, 178 }, { 6.4, 179 }, { 7, 181.5 }, { 6, 183 }, { .05, 183.2 } }, 12, White);
	for (int32 K = 0; K < 4; ++K) { const FVector D = FRotator(0, 90 * K + 45, 0).Vector() * 6.2; M.Pole(Iron, D + FVector(0, 0, 182), D + FVector(0, 0, 200), .5, .5, 5, White); }

	// The sign over it: the strongbox itself
	M.Put(FVector::ZeroVector);
	M.Pole(Grey, FVector(80, 119, 309), FVector(80, 48, 311), 2.2, 1.9, 7, White, .7);
	M.Coil(FVector(80, 112, 309), FVector::UpVector, 5, 4);
	M.Lathe(Copper, { { 3.4, 316 }, { 4.4, 320 }, { 3.6, 325 }, { .05, 334 } }, 10, White, FTransform(FVector(80, 112, 0)));
	for (const double Y : { 59., 71., 83., 95. }) M.Coil(FVector(80, Y, 310), FVector::RightVector, 2.5, 1, .5);
	M.At = FTransform(FVector(80, 77, 307.5)) * M.At;
	M.Banner(46, 52, Lake, {
		{ { { -16, -33 }, { 16, -33 }, { 16, -20 }, { -16, -20 } }, Cream },
		{ { { -16, -18.5 }, { 16, -18.5 }, { 14, -11 }, { 8, -7.5 }, { -8, -7.5 }, { -14, -11 } }, Cream },
		{ { { 0, -27 }, { 4.5, -21 }, { 0, -14 }, { -4.5, -21 } }, Rust } });
}

// ---------------------------------------------------------------- the cookfire, the pots and the cords

void MakeRest(FCraft& M)
{
	M.Begin(Rest);
	M.Stand(0, 0);
	M.Damp = .2f;
	for (int32 K = 0; K < 9; ++K)
	{
		const double A = 40 * K + M.Roll(-5, 5);
		M.Block(Masonry, FRotator(0, A, 0).Vector() * 27 + FVector(0, 0, 3), FVector(M.Roll(5, 7), M.Roll(7.4f, 9), M.Roll(6, 8.5f)), Dim(Sand, M.Roll(.5f, .95f)), 2.2f, FRotator(M.Roll(-8, 8), A, M.Roll(-8, 8)).Quaternion());
	}
	M.Lathe(Masonry, { { 25, .5 }, { 14, 4 }, { .05, 5 } }, 14, Dim(Soot, .7f));
	M.Lathe(Glow, { { 11, 3.4 }, { 8, 6 }, { .05, 7.4 } }, 11, Dim(Hot, .7f));
	for (int32 K = 0; K < 5; ++K)
	{
		const FVector D = FRotator(0, 72 * K + 20, 0).Vector();
		M.Pole(Grey, D * 22 + FVector(0, 0, 5), D * 2 + FVector(0, 0, 10), 2.9, 2.2, 7, FTint(.17f, .15f, .14f));
	}
	const FVector Apex(0, 0, 106);
	for (int32 K = 0; K < 3; ++K)
	{
		const FVector D = FRotator(0, 120 * K + 75, 0).Vector();
		M.Pole(Grey, D * 31 + FVector(0, 0, -8), Apex - D * 3 + FVector(0, 0, 6), 1.9, 1.4, 7, Dim(White, .8f), .8);
	}
	M.Coil(Apex, FVector::UpVector, 3.4, 4, .7);
	M.Pole(Iron, FVector(0, 0, 58), Apex, .5, .5, 5, White);
	M.Lathe(Copper, { { .05, 27 }, { 8, 27.5 }, { 13, 33 }, { 13.6, 40 }, { 10, 47 }, { 7.5, 48.5 }, { 7.5, 50 }, { 2, 52 }, { 1.4, 54 }, { .05, 54.4 } }, 16, Dim(White, .72f));
	M.Tube(Iron, { { 0, -12, 42 }, { 0, -11, 52 }, { 0, 0, 59 }, { 0, 11, 52 }, { 0, 12, 42 } }, { .7 }, 6, White);
	M.Tube(Copper, { { 12, 0, 37 }, { 17, 0, 41 }, { 20, 0, 47 } }, { 2.4, 1.8, 1.2 }, 8, Dim(White, .8f));

	// Half a log, flat side up, with somebody's bedroll and two cups left on it
	M.Stand(42, -97, 12);
	for (const double X : { -30., 30. }) M.Block(Masonry, FVector(X, 0, 2), FVector(8, 13, 9), Dim(Sand, M.Roll(.6f, .85f)), 2.2f);
	M.Tube(Grey, { { -46, 0, 20 }, { -15, .6, 20 }, { 16, -.4, 20 }, { 46, 0, 20 } }, { 12.6, 13, 12.8, 12.2 }, 11, Dim(White, .78f));
	M.Block(Warm, FVector(0, 0, 32), FVector(47, 13.5, 2), Dim(White, .9f), .9f);
	M.Tube(Teal, { { -33, -13, 42.2 }, { -32.6, 0, 42.2 }, { -33, 13, 42.2 } }, { 7.8, 8.2, 7.7 }, 12, White);
	for (const double Y : { -7., 7. }) M.Coil(FVector(-33, Y, 42.2), FVector::RightVector, 8.5, 2, .6, Leather);
	M.Block(Ochre, FVector(-8, .5, 36), FVector(12, 12, 1.9), White, .9f);
	for (const double X : { 20., 29. })
	{
		const FTransform Cup(FVector(X, X > 25 ? 4 : -3, 34));
		M.Lathe(Clay, { { 2.4, 0 }, { 3.2, 2 }, { 3.4, 7 }, { 2.9, 7 }, { 2.7, 2 }, { .05, 2 } }, 10, X > 25 ? White : FTint(.5f, .6f, .58f), Cup);
	}

	M.Begin(Stair);
	for (const double S : { -1., 1. })
	{
		M.Stand(S * 146, 27);
		M.Lathe(Clay, { { 9, -8 }, { 9.4, 0 }, { 12.6, 10 }, { 14, 21 }, { 12.4, 30 }, { 13.8, 34 }, { 12, 34.4 }, { 11, 28 } }, 18, S > 0 ? White : FTint(.74f, .66f, .58f));
		M.Lathe(Masonry, { { 11.3, 29 }, { .05, 30.5 } }, 12, FTint(.07f, .05f, .035f)); // earth
		M.Coil(FVector(0, 0, 30.5), FVector::UpVector, 13, 2, .7);
	}

	// Cords tie both ends of the camp to the weaver's poles, well above head height
	const FTransform A = SiteAt(Stash);
	M.Garland(FVector(26, -2648, 470), A.TransformPosition(FVector(80, 112, 312)), 22, 6);
	const FVector Pole = Standing(Forge, FVector2D(250, -118));
	M.Garland(FVector(376, -2643, 440), Pole + FVector(0, 0, 302), 24, 6);
}

// ---------------------------------------------------------------- into the world

UStaticMesh* Assemble(UObject* Owner, const TCHAR* Name, const FCraft& Craft, TConstArrayView<EStuff> Wanted, UMaterialInterface* const (&Skins)[StuffCount])
{
	FMeshDescription Shape;
	FStaticMeshAttributes Attributes(Shape);
	Attributes.Register();
	int32 Vertices = 0, Triangles = 0;
	for (const EStuff S : Wanted) { Vertices += Craft.Sections[S].V.Num(); Triangles += Craft.Sections[S].I.Num() / 3; }
	Shape.ReserveNewVertices(Vertices);
	Shape.ReserveNewVertexInstances(Vertices);
	Shape.ReserveNewTriangles(Triangles);
	Shape.ReserveNewPolygons(Triangles);
	Shape.ReserveNewEdges(Triangles * 2);
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals(), Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sides = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colours = Attributes.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();

	TArray<FStaticMaterial> Worn;
	TArray<FVertexInstanceID> Corners;
	for (const EStuff S : Wanted)
	{
		const FCraft::FSection& Section = Craft.Sections[S];
		if (!Skins[S] || Section.I.IsEmpty()) continue;
		const FName Slot(*FString::Printf(TEXT("Camp%d"), int32(S)));
		const FPolygonGroupID Group = Shape.CreatePolygonGroup();
		Slots[Group] = Slot;
		Worn.Add(FStaticMaterial(Skins[S], Slot));
		Corners.Reset(Section.V.Num());
		for (const FCraft::FVertex& V : Section.V)
		{
			const FVertexID Point = Shape.CreateVertex();
			Positions[Point] = V.P;
			const FVertexInstanceID Corner = Shape.CreateVertexInstance(Point);
			Normals[Corner] = V.N;
			Tangents[Corner] = V.T;
			Sides[Corner] = V.Side;
			Colours[Corner] = FVector4f(V.C.R, V.C.G, V.C.B, V.C.A); // linear. The mesh stores sRGB bytes, which is what these materials read
			UVs.Set(Corner, 0, V.UV);
			Corners.Add(Corner);
		}
		for (int32 K = 0; K + 2 < Section.I.Num(); K += 3)
		{
			const FVertexInstanceID Triangle[3] = { Corners[Section.I[K]], Corners[Section.I[K + 1]], Corners[Section.I[K + 2]] };
			Shape.CreateTriangle(Group, MakeArrayView(Triangle));
		}
	}
	if (Worn.IsEmpty()) return nullptr;
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner, Name, RF_Transient);
	Mesh->bSupportRayTracing = false;
	Mesh->SetStaticMaterials(Worn);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true; // the only kind a packaged game has
	Params.bCommitMeshDescription = false;
	Params.bMarkPackageDirty = false;
	TArray<const FMeshDescription*> Levels;
	Levels.Add(&Shape);
	return Mesh->BuildFromMeshDescriptions(Levels, Params) ? Mesh : nullptr;
}

void Dress(UPrimitiveComponent* C, const bool bShadow)
{
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	if (!bShadow) C->SetAffectDistanceFieldLighting(false);
}

void BuildView(ACalyxClearing* Clearing, USceneComponent* Root)
{
	const double Began = FPlatformTime::Seconds();
	int32 Missing = 0;
	UMaterialInterface* Skins[StuffCount] = {};
	for (int32 S = 0; S < StuffCount; ++S)
	{
		Skins[S] = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skins[S]) ++Missing;
	}
	if (Skins[Ember])
	{
		UMaterialInstanceDynamic* Fire = UMaterialInstanceDynamic::Create(Skins[Ember], Clearing);
		Fire->SetScalarParameterValue(TEXT("Glow"), 2.4f);
		Skins[Ember] = Fire;
	}

	FCraft Craft;
	MakeForge(Craft);
	MakeStash(Craft);
	MakeRest(Craft);

	const auto Show = [&](const TCHAR* Name, TConstArrayView<EStuff> Wanted, const bool bStill)
	{
		UStaticMesh* Mesh = Assemble(Clearing, Name, Craft, Wanted, Skins);
		if (!Mesh) return;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, bStill);
		if (!bStill)
		{
			C->SetWorldPositionOffsetDisableDistance(3500);
			C->SetCullDistance(9000.f);
		}
		C->SetupAttachment(Root);
		C->SetRelativeLocation(FCraft::Origin());
		C->RegisterComponent();
	};
	const EStuff Still[] = { Frame, Cloth, Stone }, Moving[] = { Sway, Ember };
	// The still parts never move, so their shadows stay cached. The imported copies are Nanite, which a mesh made while the game runs
	// cannot be, and ordinary meshes are what fills the shadow maps' queue.
	const auto Place = [&](const TCHAR* Name, const FVector& Where, const bool bStill) -> UStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Camp/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) return nullptr;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, bStill);
		C->SetupAttachment(Root);
		C->SetRelativeLocation(Where);
		return C;
	};
	if (UStaticMeshComponent* C = Place(TEXT("SM_SunreachCamp"), FCraft::Origin(), true)) C->RegisterComponent();
	else Show(TEXT("CampStill"), Still, true);
	static const TCHAR* const Buildings[] = { TEXT("SM_SunreachHall"), TEXT("SM_SunreachHouse"), TEXT("SM_SunreachBunks"), TEXT("SM_SunreachTrader"), TEXT("SM_SunreachTower"),
		TEXT("SM_SunreachWell"), TEXT("SM_SunreachWestGate"), TEXT("SM_SunreachEastGate"), TEXT("SM_SunreachGarden"), TEXT("SM_SunreachDyer") };
	static_assert(UE_ARRAY_COUNT(Buildings) == SunreachTown::BuildingCount);
	int32 Unbuilt = 0;
	for (int32 K = 0; K < SunreachTown::BuildingCount; ++K)
	{
		const FVector2D P(SunreachTown::Buildings[K].X, SunreachTown::Buildings[K].Y);
		if (UStaticMeshComponent* C = Place(Buildings[K], FVector(P, ReachTraversal::SurfaceZ(P)), true)) C->RegisterComponent();
		else ++Unbuilt;
	}
	const FVector2D Lane(0, -2250); // camp_build.py MIDDLE
	for (const TCHAR* Name : { TEXT("SM_SunreachFences"), TEXT("SM_SunreachLamps"), TEXT("SM_SunreachStir") })
	{
		const bool bStirs = FCString::Strcmp(Name, TEXT("SM_SunreachStir")) == 0;
		UStaticMeshComponent* C = Place(Name, FVector(Lane, ReachTraversal::SurfaceZ(Lane)), !bStirs);
		if (!C) { ++Unbuilt; continue; }
		if (bStirs) // cloth that moves, and every lamp and window
		{
			C->SetWorldPositionOffsetDisableDistance(4500);
			if (Skins[Ember] && C->GetNumMaterials() > 1) C->SetMaterial(1, Skins[Ember]);
		}
		C->RegisterComponent();
	}
	if (Unbuilt) UE_LOG(LogCalyx, Warning, TEXT("Sunreach Camp: %d buildings missing. Run scripts/camp_build.py, then camp_import.py in the editor."), Unbuilt);
	Show(TEXT("CampMoving"), Moving, false); // stirs or glows, and casts nothing

	// ---- borrowed: meadow flowers for the pots, and a hunter's spear and bow beside the stash
	const auto Find = [&Missing](const TCHAR* Path)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) ++Missing;
		return Mesh;
	};
	const TCHAR* const Flowers[] = { TEXT("/Game/Hunt/Meadow/Meshes/SM_MeadowDaisyA.SM_MeadowDaisyA"), TEXT("/Game/Hunt/Meadow/Meshes/SM_MeadowBellA.SM_MeadowBellA") };
	for (int32 K = 0; K < 2; ++K)
	{
		UStaticMesh* Mesh = Find(Flowers[K]);
		if (!Mesh) continue;
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, false);
		C->SetCullDistances(4000, 5600);
		C->SetWorldPositionOffsetDisableDistance(3000);
		C->SetupAttachment(Root);
		C->RegisterComponent();
		TArray<FTransform> Places;
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector Pot = Standing(Stair, FVector2D(I & 1 ? 146 : -146, 27));
			const double Turn = 90. * I + 70 * K;
			Places.Add(FTransform(FRotator(0, Turn, 0), Pot + FRotator(0, Turn, 0).Vector() * 4.5 + FVector(0, 0, 28), FVector(K ? .55 : .8)));
		}
		C->AddInstances(Places, false);
	}
	const FTransform Site = SiteAt(Stash);
	const auto Lay = [&](const TCHAR* Path, const FTransform& Where)
	{
		UStaticMesh* Mesh = Find(Path);
		if (!Mesh) return;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, true);
		C->SetCullDistance(5000.f);
		C->SetupAttachment(Root);
		C->SetRelativeTransform(Where * Site);
		C->RegisterComponent();
	};
	// The spear points along its own +X from a grip 78 cm up. It rests against the tall post.
	const FVector Up = FVector(.07, -.035, 1).GetSafeNormal();
	const double Foot = Standing(Stash, FVector2D(68, 124)).Z - Site.GetLocation().Z;
	Lay(TEXT("/Game/Calyx/Meshes/SM_Spear.SM_Spear"), FTransform(FRotationMatrix::MakeFromX(Up).ToQuat(), FVector(68, 124, Foot) + Up * 77));
	Lay(TEXT("/Game/Calyx/Meshes/SM_Bow.SM_Bow"), FTransform(FRotator(0, 0, 4), FVector(88, 105, 138)));

	// ---- the forge's warmth on whoever stands at it. One small light that never changes and casts nothing
	UPointLightComponent* Light = NewObject<UPointLightComponent>(Clearing, TEXT("CampForgeLight"));
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(SiteAt(Forge).TransformPosition(FVector(24, 0, 112)));
	Light->SetUseInverseSquaredFalloff(false); // on the sun's scale, like the workshop's two lights
	Light->SetLightFalloffExponent(2.2f);
	Light->SetIntensity(1.5f);
	Light->SetLightColor(FLinearColor(1.f, .47f, .19f));
	Light->SetAttenuationRadius(290.f);
	Light->SetSourceRadius(18.f);
	Light->SetSpecularScale(.35f);
	Light->SetVolumetricScatteringIntensity(0.f);
	Light->SetCastShadows(false);
	Light->SetAffectGlobalIllumination(false); // without shadows it would leak through the hearth
	Light->SetMaxDrawDistance(3200.f);
	Light->SetMaxDistanceFadeRange(900.f);
	Light->RegisterComponent();

	int32 Triangles = 0;
	for (const FCraft::FSection& S : Craft.Sections) Triangles += S.I.Num() / 3;
	UE_LOG(LogCalyx, Display, TEXT("Sunreach Camp: %d triangles made in %.0f ms"), Triangles, (FPlatformTime::Seconds() - Began) * 1000);
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Sunreach Camp: %d borrowed assets missing. Run workshop_import.py, relay_import.py and meadow_import.py in the editor."), Missing);
}

#if WITH_EDITOR
/** Writes the camp's still parts where camp_import.py reads them, in the same file format as every other built mesh. */
FAutoConsoleCommand BakeCommand(TEXT("Calyx.BakeCamp"), TEXT("Write the forge, stash and cookfire to assets/camp/mesh for camp_import.py"), FConsoleCommandDelegate::CreateLambda([]
{
	FCraft Craft;
	MakeForge(Craft);
	MakeStash(Craft);
	MakeRest(Craft);
	ReachBake::Write<FCraft, EStuff>(TEXT("camp"), TEXT("SM_SunreachCamp"), Craft, { { Frame, "frame" }, { Cloth, "cloth" }, { Stone, "stone" } });
}));
#endif
}

FVector SunreachStashPosition() { return SunreachCamp::Standing(SunreachCamp::Stash, SunreachCamp::StashStand); }
FVector SunreachForgePosition() { return SunreachCamp::Standing(SunreachCamp::Forge, SunreachCamp::ForgeStand); }

FTransform SunreachCampSpawn(const int32 Seat)
{
	using namespace SunreachCamp;
	const FVector2D At = Arrivals[uint32(Seat) % SunreachArrivals], Look = ArrivalView - At;
	return FTransform(FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(Look.Y, Look.X)), 0), FVector(At, ReachTraversal::SurfaceZ(At) + HalfHeight + Clear));
}

void BuildSunreachCamp(ACalyxClearing* Clearing)
{
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	if (!Root || !Clearing->GetWorld()) return;
	SunreachCamp::BuildSolids(Clearing, Root);
	if (Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	SunreachCamp::BuildView(Clearing, Root);
}
