#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponKind.h"

// One life of one machine. Neither display names nor recycled seats confer rights.
// A delayed write holds only a weak reference to that particular encounter.
class FCalyxHuntCredit
{
	struct FLife
	{
		struct FShare
		{
			bool bClaimed = false;
			TOptional<ECalyxWeapon> EarnedWith;
		};
		TMap<FString, FShare> Shares;
		FString Key;
		bool MarkTaken(const FString& Id)
		{
			FShare* Share = Shares.Find(Id);
			if (!Share || Share->bClaimed) return false;
			Share->bClaimed = true;
			return true;
		}
	};
	TSharedPtr<FLife> Life = MakeShared<FLife>();
public:
	// Record the last weapon to contribute to this life, independently of Q or a later
	// camp edit. Passive events (fuel ignition) must not erase the original contribution.
	void Participate(const FString& Id, TOptional<ECalyxWeapon> Source = {})
	{
		if (Id.IsEmpty()) return;
		auto& Share = Life->Shares.FindOrAdd(Id);
		if (!Share.bClaimed && Source.IsSet() && CalyxRoster::Valid(Source.GetValue())) Share.EarnedWith = Source;
	}

	TOptional<ECalyxWeapon> EarnedWith(const FString& Id) const
	{
		if (const auto* Share = Life->Shares.Find(Id)) return Share->EarnedWith;
		return {};
	}

	bool CanClaim(const FString& Id) const
	{
		const auto* Share = Life->Shares.Find(Id);
		return Share && !Share->bClaimed;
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

	int32 Num() const { return Life->Shares.Num(); }
	const FString& LifeKey()
	{
		if (Life->Key.IsEmpty()) Life->Key = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		return Life->Key;
	}
	void Reset() { Life = MakeShared<FLife>(); }
};
