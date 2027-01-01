#pragma once
#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "CalyxFireField.generated.h"

/**
 * A Blaze Bomb's burning ground, as every client needs it: where, how wide and until when, on the server's clock.
 * The server writes it when the field is lit and again only if it goes out early. The damage stays with CalyxRoleMoves.
 */
USTRUCT()
struct FCalyxFireField
{
	GENERATED_BODY()

	UPROPERTY() uint8 Serial = 0;
	UPROPERTY() FVector_NetQuantize Center = FVector::ZeroVector;
	UPROPERTY() float RadiusCm = 0.f;
	UPROPERTY() double StartTime = -1000.0;
	UPROPERTY() double EndTime = -1000.0;

	bool IsLit(double Clock) const { return Serial != 0 && RadiusCm > 0.f && Clock < EndTime; }

	/** Returns the field's number, which PutOut asks for. */
	uint8 Ignite(const FVector& At, float Radius, float Seconds, double Clock)
	{
		Serial = Serial == MAX_uint8 ? 1 : Serial + 1;
		Center = At;
		RadiusCm = Radius;
		StartTime = Clock;
		EndTime = Clock + Seconds;
		return Serial;
	}

	/** True if this field was still burning. A newer one, or one that has run its time, is left alone. */
	bool PutOut(uint8 Which, double Clock)
	{
		if (Which != Serial || EndTime <= Clock + 0.1) return false;
		EndTime = Clock;
		return true;
	}
};
