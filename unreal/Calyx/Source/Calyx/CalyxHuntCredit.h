#pragma once

#include "CoreMinimal.h"

// One life of one machine. Keys are server-issued guest identities. Handles rotate on
// reconnect, seats can be reused, and display names can change while a fight is live.
class FCalyxHuntCredit
{
public:
	void Participate(const FString& GuestId)
	{
		if (!GuestId.IsEmpty()) Claimed.FindOrAdd(GuestId, false);
	}

	bool CanClaim(const FString& GuestId) const
	{
		const bool* Taken = Claimed.Find(GuestId);
		return Taken && !*Taken;
	}

	bool Claim(const FString& GuestId)
	{
		bool* Taken = Claimed.Find(GuestId);
		if (!Taken || *Taken) return false;
		*Taken = true;
		return true;
	}

	int32 Num() const { return Claimed.Num(); }
	// Independent of network actor names, recycled object indices and guest seats.
	const FString& LifeKey()
	{
		if (EncounterKey.IsEmpty()) EncounterKey = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		return EncounterKey;
	}
	void Reset() { Claimed.Reset(); EncounterKey.Reset(); }

private:
	TMap<FString, bool> Claimed;
	FString EncounterKey;
};
