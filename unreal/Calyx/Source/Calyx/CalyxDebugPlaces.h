#pragma once

#include "CoreMinimal.h"

/**
 * Everywhere the debug menu can take a player. East and North are metres, copied from PLACES in unreal/scripts/world_plan_map.py, which draws
 * the map of the valley. check_debug_menu.py fails when the two differ.
 */
struct FCalDebugPlace
{
	enum class EArrival : uint8
	{
		Road,  // the nearest open point of a road or trail, facing the place
		Town,  // a free seat at the west gate, as every new Seeker arrives
		Arena, // the Foundry's fighting floor, which is not in the valley. By the door, out of the Bull's reach
	};

	const TCHAR* Id;
	const TCHAR* Region;
	const TCHAR* Name;
	double East;
	double North;
	const TCHAR* Note = TEXT("");
	EArrival Arrival = EArrival::Road;

	FVector2D At() const { return FVector2D(East * 100., North * -100.); }
};

TConstArrayView<FCalDebugPlace> CalyxDebugPlaces();
