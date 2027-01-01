#pragma once

#include "CoreMinimal.h"

// One life of one machine. Neither display names nor recycled seats confer rights.
// A delayed write holds only a weak reference to that particular encounter.
class FCalyxHuntCredit
{
	struct FLife
	{
		TMap<FString, bool> Claimed;
		FString Key;
		bool MarkTaken(const FString& Id)
		{
			bool* Taken = Claimed.Find(Id);
			if (!Taken || *Taken) return false;
			*Taken = true;
			return true;
		}
	};
	TSharedPtr<FLife> Life = MakeShared<FLife>();
public:
	void Participate(const FString& Id)
	{
		if (!Id.IsEmpty()) Life->Claimed.FindOrAdd(Id, false);
	}

	bool CanClaim(const FString& Id) const
	{
		const bool* Taken = Life->Claimed.Find(Id);
		return Taken && !*Taken;
	}

	bool Claim(const FString& Id) { return Life->MarkTaken(Id); }

	// Call on the game thread after the database commits. A failed transaction never
	// runs this callback, so the player can make room in their bag and try again.
	TFunction<bool()> DeferredClaim(const FString& Id) const
	{
		return [Pending = TWeakPtr<FLife>(Life), Id]()
		{
			const TSharedPtr<FLife> Current = Pending.Pin();
			return Current && Current->MarkTaken(Id);
		};
	}

	int32 Num() const { return Life->Claimed.Num(); }
	const FString& LifeKey()
	{
		if (Life->Key.IsEmpty()) Life->Key = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		return Life->Key;
	}
	void Reset() { Life = MakeShared<FLife>(); }
};
