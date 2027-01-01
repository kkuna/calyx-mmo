#pragma once
#include "CoreMinimal.h"
#include "CalyxWeaponKind.generated.h"

UENUM()
enum class ECalyxWeapon : uint8 { Spear, Bow, Maul, Pulse, Mender };

namespace CalyxRoster
{
	inline constexpr int32 WeaponCount = 5;
	inline bool Valid(ECalyxWeapon Type) { return static_cast<uint8>(Type) < WeaponCount; }
	inline const TCHAR* Label(ECalyxWeapon Type)
	{
		switch (Type)
		{
		case ECalyxWeapon::Spear: return TEXT("Arc-Spear");
		case ECalyxWeapon::Bow: return TEXT("Hunter Bow");
		case ECalyxWeapon::Maul: return TEXT("Shock-Maul");
		case ECalyxWeapon::Pulse: return TEXT("Pulse Staff");
		case ECalyxWeapon::Mender: return TEXT("Mender's Staff");
		default: return TEXT("Unknown weapon");
		}
	}
	inline ECalyxWeapon Alternate(ECalyxWeapon Held, ECalyxWeapon Primary, ECalyxWeapon Secondary)
	{
		return Held == Primary ? Secondary : Primary;
	}
}
