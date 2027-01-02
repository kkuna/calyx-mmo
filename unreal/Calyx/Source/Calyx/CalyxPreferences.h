#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class ACalyxController;

// Local player preferences. These never become world state or leave this machine.
enum class ECalBind : uint8
{
	Forward, Back, Left, Right, Walk, Sprint, Jump, Dodge, Slide, Primary, Aim, Swap,
	First, Second, Third, Fourth, Salve, Interact, Character, Inventory, Names, Journal, Map, Workshop, Count
};

struct FCalPreferences
{
	float Sensitivity = 1.f;
	bool bInvertY = false;
	bool bReduceShake = false;
	bool bNumbers = true;
	bool bNameplates = true;
	bool bCompass = true;
	bool bLog = false;
	float Scale = 1.f;
	float Master = 1.f;
	float Effects = 1.f;
	float Ambience = 1.f;
	FKey Keys[int32(ECalBind::Count)];

	FCalPreferences();
	// On conflict, exchange keys with the old action. Invalid/reserved inputs leave both intact.
	bool Rebind(ECalBind Action, FKey NewKey, FString& Feedback);
	static const TCHAR* Label(ECalBind Action);
	FString KeyLabel(ECalBind Action) const;
	FKey Key(ECalBind Action) const { return Keys[int32(Action)]; }

	void Load();
	bool Save() const;
	static FString FilePath();
};

namespace CalyxPrefs
{
	const FCalPreferences& Get(const UWorld* World);
	bool Suspended(const UWorld* World);
}
