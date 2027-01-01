#include "CalyxDebugPlaces.h"

TConstArrayView<FCalDebugPlace> CalyxDebugPlaces()
{
	using E = FCalDebugPlace::EArrival;
	static const TCHAR* const Reach = TEXT("Go to: the Reach");
	static const TCHAR* const Redrock = TEXT("Go to: Redrock");
	static const TCHAR* const Frostveil = TEXT("Go to: Frostveil");
	static const TCHAR* const Crater = TEXT("Go to: the Crater");
	static const TCHAR* const Bare = TEXT("Rough ground and markers. Nobody has built here yet.");
	static const FCalDebugPlace All[] = {
		{ TEXT("world.sunreach"), Reach, TEXT("Sunreach"), -3, 23, TEXT("The town, just inside the west gate."), E::Town },
		{ TEXT("world.hunting-ground"), Reach, TEXT("The hunting ground"), 3, 0, TEXT("The first Scrap-Hound's clearing.") }, // not on the plan: the middle of ACalyxClearing
		{ TEXT("world.relay-1"), Reach, TEXT("Relay 1"), 40, 0, TEXT("The Relay at the ford.") },
		{ TEXT("world.west-depot"), Reach, TEXT("West Depot"), -107, 3 },
		{ TEXT("world.dish"), Reach, TEXT("The Dish"), -52, 92 },
		{ TEXT("world.overpass"), Reach, TEXT("Broken Overpass"), -225, 75 },
		{ TEXT("world.sower-fields"), Reach, TEXT("Sower Fields"), -180, -95 },
		{ TEXT("world.reed-lake"), Reach, TEXT("Reed Lake"), 62, -200 },
		{ TEXT("world.surveyors-hill"), Reach, TEXT("Surveyor's Hill"), 130, 120 },
		{ TEXT("world.aqueduct-gate"), Reach, TEXT("Aqueduct Gate"), 290, -22 },
		{ TEXT("world.arena"), Reach, TEXT("The Foundry arena"), 0, 0, TEXT("The Bellow-Bull's floor, by the door."), E::Arena },
		{ TEXT("world.relay-2"), Redrock, TEXT("Relay 2"), 560, -290, Bare },
		{ TEXT("world.sunk-street"), Redrock, TEXT("Sunk Street"), 520, -205, Bare },
		{ TEXT("world.foundry"), Redrock, TEXT("Foundry"), 640, -50, Bare },
		{ TEXT("world.raider-yard"), Redrock, TEXT("Raider Yard"), 725, -310, Bare },
		{ TEXT("world.vault-alpha"), Redrock, TEXT("Forge-Vault Alpha"), 800, -165, Bare },
		{ TEXT("world.snowshed"), Frostveil, TEXT("Snowshed Camp"), -75, 425, Bare },
		{ TEXT("world.relay-3"), Frostveil, TEXT("Relay 3"), -60, 570, Bare },
		{ TEXT("world.channel"), Frostveil, TEXT("Frozen Channel"), 150, 520, Bare },
		{ TEXT("world.bunker-09"), Frostveil, TEXT("Cradle Bunker 09"), 305, 600, Bare },
		{ TEXT("world.storm"), Frostveil, TEXT("Storm Crossing"), 450, 545, Bare },
		{ TEXT("world.relay-4"), Crater, TEXT("Relay 4"), 655, 545, Bare },
		{ TEXT("world.transmitter"), Crater, TEXT("Transmitter"), 755, 555, Bare },
	};
	return All;
}
