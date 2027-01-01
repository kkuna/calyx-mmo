#include "CalyxParty.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/PlatformTime.h"
#include "TimerManager.h"

namespace
{
	FString SafeNameOrFallback(const FString& DisplayName)
	{
		return DisplayName.IsEmpty() ? FString(CalyxSocial::DefaultGuestBaseName) : DisplayName;
	}
}

// ---------------------------------------------------------------- FCalyxPartyManager

void FCalyxPartyManager::Reset()
{
	NextPartyId = 1;
	NextInviteId = 1;
	Parties.Reset();
	PartyIdByGuestId.Reset();
	PendingInviteByTarget.Reset();
}

void FCalyxPartyManager::AddUniqueGuest(TArray<FString>& Guests, const FString& GuestId)
{
	if (!GuestId.IsEmpty() && !Guests.Contains(GuestId))
	{
		Guests.Add(GuestId);
	}
}

void FCalyxPartyManager::AppendPrunedExpired(double NowSeconds, FCalyxPartyMutationResult& InOutResult)
{
	TArray<FString> ExpiredTargets;
	for (const TPair<FString, FCalyxPartyInviteRecord>& Pair : PendingInviteByTarget)
	{
		if (NowSeconds >= Pair.Value.ExpiresAtSeconds)
		{
			ExpiredTargets.Add(Pair.Key);
		}
	}

	// Deterministic notification order across expired invites.
	ExpiredTargets.Sort();
	for (const FString& TargetId : ExpiredTargets)
	{
		FCalyxPartyInviteRecord Record;
		if (!PendingInviteByTarget.RemoveAndCopyValue(TargetId, Record))
		{
			continue;
		}

		AddUniqueGuest(InOutResult.AffectedGuestIds, Record.TargetGuestId);
		InOutResult.Notices.Add({
			Record.InviterGuestId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("Your party invite to %s expired."), *SafeNameOrFallback(Record.TargetDisplayName))
		});
		InOutResult.Notices.Add({
			Record.TargetGuestId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("Party invite from %s expired."), *SafeNameOrFallback(Record.InviterDisplayName))
		});
	}
}

void FCalyxPartyManager::CancelOutgoingInvitesForGuest(
	const FString& InviterGuestId,
	const FString& InviterDisplayName,
	bool bNotifyTargets,
	FCalyxPartyMutationResult& InOutResult)
{
	if (InviterGuestId.IsEmpty())
	{
		return;
	}

	TArray<FString> CancelledTargets;
	for (const TPair<FString, FCalyxPartyInviteRecord>& Pair : PendingInviteByTarget)
	{
		if (Pair.Value.InviterGuestId == InviterGuestId)
		{
			CancelledTargets.Add(Pair.Key);
		}
	}

	CancelledTargets.Sort();
	for (const FString& TargetId : CancelledTargets)
	{
		FCalyxPartyInviteRecord Record;
		if (!PendingInviteByTarget.RemoveAndCopyValue(TargetId, Record))
		{
			continue;
		}

		AddUniqueGuest(InOutResult.AffectedGuestIds, Record.TargetGuestId);
		if (bNotifyTargets)
		{
			const FString Label = InviterDisplayName.IsEmpty() ? SafeNameOrFallback(Record.InviterDisplayName) : InviterDisplayName;
			InOutResult.Notices.Add({
				Record.TargetGuestId,
				ECalyxSocialNoticeKind::Info,
				FString::Printf(TEXT("Party invite from %s was cancelled."), *Label)
			});
		}
	}
}

void FCalyxPartyManager::CancelInvitesForParty(uint32 PartyId, const FString& ReasonMessage, FCalyxPartyMutationResult& InOutResult)
{
	if (PartyId == 0)
	{
		return;
	}

	TArray<FString> CancelledTargets;
	for (const TPair<FString, FCalyxPartyInviteRecord>& Pair : PendingInviteByTarget)
	{
		if (Pair.Value.ExpectedPartyId == PartyId)
		{
			CancelledTargets.Add(Pair.Key);
		}
	}

	CancelledTargets.Sort();
	for (const FString& TargetId : CancelledTargets)
	{
		FCalyxPartyInviteRecord Record;
		if (!PendingInviteByTarget.RemoveAndCopyValue(TargetId, Record))
		{
			continue;
		}

		AddUniqueGuest(InOutResult.AffectedGuestIds, Record.TargetGuestId);
		if (!ReasonMessage.IsEmpty())
		{
			InOutResult.Notices.Add({
				Record.TargetGuestId,
				ECalyxSocialNoticeKind::Info,
				ReasonMessage
			});
		}
	}
}

void FCalyxPartyManager::CancelIncomingInviteForGuest(
	const FString& TargetGuestId,
	const FString& TargetDisplayName,
	bool bNotifyInviter,
	FCalyxPartyMutationResult& InOutResult)
{
	FCalyxPartyInviteRecord Record;
	if (!PendingInviteByTarget.RemoveAndCopyValue(TargetGuestId, Record))
	{
		return;
	}

	AddUniqueGuest(InOutResult.AffectedGuestIds, TargetGuestId);
	if (bNotifyInviter)
	{
		const FString Label = TargetDisplayName.IsEmpty() ? SafeNameOrFallback(Record.TargetDisplayName) : TargetDisplayName;
		InOutResult.Notices.Add({
			Record.InviterGuestId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("Your party invite to %s was cancelled."), *Label)
		});
	}
}

void FCalyxPartyManager::RemoveMemberAndMaybeDisband(const FString& GuestId, const FString& DisplayName, FCalyxPartyMutationResult& InOutResult)
{
	uint32 PartyId = 0;
	if (!PartyIdByGuestId.RemoveAndCopyValue(GuestId, PartyId))
	{
		return;
	}

	AddUniqueGuest(InOutResult.AffectedGuestIds, GuestId);

	FCalyxPartyRecord* Party = Parties.Find(PartyId);
	if (!Party)
	{
		return;
	}

	Party->MemberGuestIds.Remove(GuestId);
	const FString LeaverName = SafeNameOrFallback(DisplayName);

	if (Party->MemberGuestIds.Num() >= 2)
	{
		for (const FString& RemainingId : Party->MemberGuestIds)
		{
			AddUniqueGuest(InOutResult.AffectedGuestIds, RemainingId);
			InOutResult.Notices.Add({
				RemainingId,
				ECalyxSocialNoticeKind::Info,
				FString::Printf(TEXT("%s left the party."), *LeaverName)
			});
		}
		return;
	}

	// Fewer than 2 members remain: disband cleanly so no single player is stranded in a private party.
	const TArray<FString> RemainingMembers = Party->MemberGuestIds;
	Parties.Remove(PartyId);

	for (const FString& RemainingId : RemainingMembers)
	{
		PartyIdByGuestId.Remove(RemainingId);
		AddUniqueGuest(InOutResult.AffectedGuestIds, RemainingId);
		InOutResult.Notices.Add({
			RemainingId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("%s left the party. The party disbanded."), *LeaverName)
		});
	}

	CancelInvitesForParty(PartyId, TEXT("The party invite was cancelled because the party disbanded."), InOutResult);
}

FCalyxPartyMutationResult FCalyxPartyManager::CreateInvite(
	const FString& InviterGuestId,
	const FString& InviterDisplayName,
	const FString& TargetGuestId,
	const FString& TargetDisplayName,
	double NowSeconds)
{
	FCalyxPartyMutationResult Result;
	AppendPrunedExpired(NowSeconds, Result);

	if (!CalyxSocial::IsValidGuestId(InviterGuestId) || !CalyxSocial::IsValidGuestId(TargetGuestId))
	{
		Result.Status = ECalyxPartyActionStatus::InvalidInput;
		if (!InviterGuestId.IsEmpty())
		{
			Result.Notices.Add({ InviterGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("Invalid player identity.") });
		}
		return Result;
	}

	if (InviterGuestId == TargetGuestId)
	{
		Result.Status = ECalyxPartyActionStatus::CannotInviteSelf;
		Result.Notices.Add({ InviterGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("You cannot invite yourself to a party.") });
		return Result;
	}

	const FString CleanInviterName = SafeNameOrFallback(InviterDisplayName);
	const FString CleanTargetName = SafeNameOrFallback(TargetDisplayName);

	const uint32 InviterPartyId = GetPartyIdForGuest(InviterGuestId);
	const uint32 TargetPartyId = GetPartyIdForGuest(TargetGuestId);

	if (TargetPartyId != 0)
	{
		if (TargetPartyId == InviterPartyId)
		{
			Result.Status = ECalyxPartyActionStatus::TargetAlreadyInYourParty;
			Result.Notices.Add({
				InviterGuestId,
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("%s is already in your party."), *CleanTargetName)
			});
		}
		else
		{
			Result.Status = ECalyxPartyActionStatus::TargetAlreadyInAnotherParty;
			Result.Notices.Add({
				InviterGuestId,
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("%s is already in another party."), *CleanTargetName)
			});
		}
		return Result;
	}

	if (InviterPartyId != 0)
	{
		const FCalyxPartyRecord* Party = Parties.Find(InviterPartyId);
		if (Party && Party->MemberGuestIds.Num() >= CalyxParty::MaxPartySize)
		{
			Result.Status = ECalyxPartyActionStatus::PartyFull;
			Result.Notices.Add({
				InviterGuestId,
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("Your party is full (maximum %d players)."), CalyxParty::MaxPartySize)
			});
			return Result;
		}
	}

	if (const FCalyxPartyInviteRecord* Existing = PendingInviteByTarget.Find(TargetGuestId))
	{
		const bool bSameInviter = (Existing->InviterGuestId == InviterGuestId);
		const bool bSameParty = (InviterPartyId != 0 && Existing->ExpectedPartyId == InviterPartyId);
		if (bSameInviter || bSameParty)
		{
			Result.Status = ECalyxPartyActionStatus::AlreadyPendingFromParty;
			Result.Notices.Add({
				InviterGuestId,
				ECalyxSocialNoticeKind::Info,
				FString::Printf(TEXT("An invite to %s is already pending."), *CleanTargetName)
			});
		}
		else
		{
			Result.Status = ECalyxPartyActionStatus::TargetHasOtherPendingInvite;
			Result.Notices.Add({
				InviterGuestId,
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("%s already has a pending party invite."), *CleanTargetName)
			});
		}
		return Result;
	}

	FCalyxPartyInviteRecord Record;
	Record.InviteId = NextInviteId++;
	Record.InviterGuestId = InviterGuestId;
	Record.InviterDisplayName = CleanInviterName;
	Record.TargetGuestId = TargetGuestId;
	Record.TargetDisplayName = CleanTargetName;
	Record.ExpectedPartyId = InviterPartyId;
	Record.CreatedAtSeconds = NowSeconds;
	Record.ExpiresAtSeconds = NowSeconds + CalyxParty::InviteLifetimeSeconds;

	PendingInviteByTarget.Add(TargetGuestId, Record);
	AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);

	Result.Status = ECalyxPartyActionStatus::Ok;
	Result.Notices.Add({
		InviterGuestId,
		ECalyxSocialNoticeKind::Info,
		FString::Printf(TEXT("Invited %s to your party."), *CleanTargetName)
	});
	Result.Notices.Add({
		TargetGuestId,
		ECalyxSocialNoticeKind::Info,
		FString::Printf(TEXT("%s invited you to a party. Type /accept or /decline."), *CleanInviterName)
	});
	return Result;
}

FCalyxPartyMutationResult FCalyxPartyManager::AcceptInvite(
	const FString& TargetGuestId,
	const FString& TargetDisplayName,
	bool bInviterOnline,
	double NowSeconds)
{
	FCalyxPartyMutationResult Result;
	const bool bHadInviteBeforePrune = PendingInviteByTarget.Contains(TargetGuestId);
	AppendPrunedExpired(NowSeconds, Result);

	if (!CalyxSocial::IsValidGuestId(TargetGuestId))
	{
		Result.Status = ECalyxPartyActionStatus::InvalidInput;
		return Result;
	}

	const FCalyxPartyInviteRecord* InvitePtr = PendingInviteByTarget.Find(TargetGuestId);
	if (!InvitePtr)
	{
		if (bHadInviteBeforePrune)
		{
			// Expiry notices for both inviter and target were already queued by AppendPrunedExpired.
			Result.Status = ECalyxPartyActionStatus::InviteExpired;
		}
		else
		{
			Result.Status = ECalyxPartyActionStatus::NoPendingInvite;
			Result.Notices.Add({ TargetGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("You have no pending party invite.") });
		}
		return Result;
	}

	const FCalyxPartyInviteRecord Invite = *InvitePtr;
	const FString CleanTargetName = SafeNameOrFallback(TargetDisplayName.IsEmpty() ? Invite.TargetDisplayName : TargetDisplayName);
	const FString CleanInviterName = SafeNameOrFallback(Invite.InviterDisplayName);

	// Target already in an invited party cannot silently jump or merge parties.
	if (GetPartyIdForGuest(TargetGuestId) != 0)
	{
		PendingInviteByTarget.Remove(TargetGuestId);
		AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);
		Result.Status = ECalyxPartyActionStatus::TargetAlreadyInParty;
		Result.Notices.Add({ TargetGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("Leave your current party before accepting an invite.") });
		return Result;
	}

	const uint32 CurrentInviterPartyId = GetPartyIdForGuest(Invite.InviterGuestId);
	if (CurrentInviterPartyId != Invite.ExpectedPartyId)
	{
		// Inviter's party changed since the invite was issued; invalidate without silently re-adding.
		PendingInviteByTarget.Remove(TargetGuestId);
		AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);
		Result.Status = ECalyxPartyActionStatus::InviterUnavailable;
		Result.Notices.Add({ TargetGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("The party invite is no longer valid.") });
		return Result;
	}

	if (Invite.ExpectedPartyId == 0)
	{
		if (!bInviterOnline)
		{
			// Keep invite alive briefly if inviter is in a 12s hold, without forming a party with an away player.
			Result.Status = ECalyxPartyActionStatus::InviterUnavailable;
			Result.Notices.Add({
				TargetGuestId,
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("%s is currently away."), *CleanInviterName)
			});
			return Result;
		}

		// Consume invite and form a brand-new authoritative invited party.
		PendingInviteByTarget.Remove(TargetGuestId);

		// Cancel any stale outgoing invites Target sent before joining, and any incoming invite on Inviter.
		CancelOutgoingInvitesForGuest(TargetGuestId, CleanTargetName, /*bNotifyTargets=*/true, Result);
		CancelIncomingInviteForGuest(Invite.InviterGuestId, CleanInviterName, /*bNotifyInviter=*/true, Result);

		FCalyxPartyRecord NewParty;
		NewParty.PartyId = NextPartyId++;
		NewParty.DisplayLabel = CalyxParty::DefaultInvitedPartyLabel;
		NewParty.MemberGuestIds.Add(Invite.InviterGuestId);
		NewParty.MemberGuestIds.Add(TargetGuestId);

		const uint32 NewPartyId = NewParty.PartyId;
		Parties.Add(NewPartyId, MoveTemp(NewParty));
		PartyIdByGuestId.Add(Invite.InviterGuestId, NewPartyId);
		PartyIdByGuestId.Add(TargetGuestId, NewPartyId);

		// Promote other still-valid outgoing invites from the same inviter (e.g. inviting 3 friends at once).
		for (TPair<FString, FCalyxPartyInviteRecord>& Pair : PendingInviteByTarget)
		{
			if (Pair.Value.InviterGuestId == Invite.InviterGuestId && Pair.Value.ExpectedPartyId == 0)
			{
				Pair.Value.ExpectedPartyId = NewPartyId;
			}
		}

		AddUniqueGuest(Result.AffectedGuestIds, Invite.InviterGuestId);
		AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);

		Result.Status = ECalyxPartyActionStatus::Ok;
		Result.Notices.Add({
			TargetGuestId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("Joined %s's party."), *CleanInviterName)
		});
		Result.Notices.Add({
			Invite.InviterGuestId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("%s joined the party."), *CleanTargetName)
		});
		return Result;
	}

	// Joining an existing invited party.
	FCalyxPartyRecord* ExistingParty = Parties.Find(Invite.ExpectedPartyId);
	if (!ExistingParty || !ExistingParty->MemberGuestIds.Contains(Invite.InviterGuestId))
	{
		PendingInviteByTarget.Remove(TargetGuestId);
		AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);
		Result.Status = ECalyxPartyActionStatus::InviterUnavailable;
		Result.Notices.Add({ TargetGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("The party invite is no longer valid.") });
		return Result;
	}

	if (ExistingParty->MemberGuestIds.Num() >= CalyxParty::MaxPartySize)
	{
		PendingInviteByTarget.Remove(TargetGuestId);
		AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);
		Result.Status = ECalyxPartyActionStatus::PartyFull;
		Result.Notices.Add({
			TargetGuestId,
			ECalyxSocialNoticeKind::ValidationError,
			FString::Printf(TEXT("That party is full (maximum %d players)."), CalyxParty::MaxPartySize)
		});
		return Result;
	}

	// Consume invite and add Target to the authoritative party.
	PendingInviteByTarget.Remove(TargetGuestId);
	CancelOutgoingInvitesForGuest(TargetGuestId, CleanTargetName, /*bNotifyTargets=*/true, Result);

	const TArray<FString> PriorMembers = ExistingParty->MemberGuestIds;
	ExistingParty->MemberGuestIds.Add(TargetGuestId);
	PartyIdByGuestId.Add(TargetGuestId, ExistingParty->PartyId);

	for (const FString& MemberId : PriorMembers)
	{
		AddUniqueGuest(Result.AffectedGuestIds, MemberId);
		Result.Notices.Add({
			MemberId,
			ECalyxSocialNoticeKind::Info,
			FString::Printf(TEXT("%s joined the party."), *CleanTargetName)
		});
	}
	AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);
	Result.Notices.Add({
		TargetGuestId,
		ECalyxSocialNoticeKind::Info,
		FString::Printf(TEXT("Joined %s's party."), *CleanInviterName)
	});

	Result.Status = ECalyxPartyActionStatus::Ok;
	return Result;
}

FCalyxPartyMutationResult FCalyxPartyManager::DeclineInvite(
	const FString& TargetGuestId,
	const FString& TargetDisplayName,
	double NowSeconds)
{
	FCalyxPartyMutationResult Result;
	const bool bHadInviteBeforePrune = PendingInviteByTarget.Contains(TargetGuestId);
	AppendPrunedExpired(NowSeconds, Result);

	if (!CalyxSocial::IsValidGuestId(TargetGuestId))
	{
		Result.Status = ECalyxPartyActionStatus::InvalidInput;
		return Result;
	}

	FCalyxPartyInviteRecord Invite;
	if (!PendingInviteByTarget.RemoveAndCopyValue(TargetGuestId, Invite))
	{
		if (bHadInviteBeforePrune)
		{
			Result.Status = ECalyxPartyActionStatus::InviteExpired;
		}
		else
		{
			Result.Status = ECalyxPartyActionStatus::NoPendingInvite;
			Result.Notices.Add({ TargetGuestId, ECalyxSocialNoticeKind::ValidationError, TEXT("You have no pending party invite.") });
		}
		return Result;
	}

	const FString CleanTargetName = SafeNameOrFallback(TargetDisplayName.IsEmpty() ? Invite.TargetDisplayName : TargetDisplayName);
	const FString CleanInviterName = SafeNameOrFallback(Invite.InviterDisplayName);

	AddUniqueGuest(Result.AffectedGuestIds, TargetGuestId);
	Result.Status = ECalyxPartyActionStatus::Ok;
	Result.Notices.Add({
		TargetGuestId,
		ECalyxSocialNoticeKind::Info,
		FString::Printf(TEXT("Declined party invite from %s."), *CleanInviterName)
	});
	Result.Notices.Add({
		Invite.InviterGuestId,
		ECalyxSocialNoticeKind::Info,
		FString::Printf(TEXT("%s declined your party invite."), *CleanTargetName)
	});
	return Result;
}

FCalyxPartyMutationResult FCalyxPartyManager::LeaveParty(
	const FString& GuestId,
	const FString& DisplayName,
	double NowSeconds)
{
	FCalyxPartyMutationResult Result;
	AppendPrunedExpired(NowSeconds, Result);

	if (!CalyxSocial::IsValidGuestId(GuestId))
	{
		Result.Status = ECalyxPartyActionStatus::InvalidInput;
		return Result;
	}

	if (!PartyIdByGuestId.Contains(GuestId))
	{
		Result.Status = ECalyxPartyActionStatus::NotInParty;
		return Result;
	}

	// Leaving a party cancels outgoing invites issued by the leaver so old invites cannot silently re-add.
	CancelOutgoingInvitesForGuest(GuestId, DisplayName, /*bNotifyTargets=*/true, Result);
	RemoveMemberAndMaybeDisband(GuestId, DisplayName, Result);

	Result.Status = ECalyxPartyActionStatus::Ok;
	Result.Notices.Add({ GuestId, ECalyxSocialNoticeKind::Info, TEXT("You left the party.") });
	return Result;
}

FCalyxPartyMutationResult FCalyxPartyManager::HandleGuestDeparted(
	const FString& GuestId,
	const FString& DisplayName,
	double NowSeconds)
{
	FCalyxPartyMutationResult Result;
	AppendPrunedExpired(NowSeconds, Result);

	if (GuestId.IsEmpty())
	{
		Result.Status = ECalyxPartyActionStatus::InvalidInput;
		return Result;
	}

	CancelOutgoingInvitesForGuest(GuestId, DisplayName, /*bNotifyTargets=*/true, Result);
	CancelIncomingInviteForGuest(GuestId, DisplayName, /*bNotifyInviter=*/true, Result);
	RemoveMemberAndMaybeDisband(GuestId, DisplayName, Result);

	Result.Status = ECalyxPartyActionStatus::Ok;
	return Result;
}

FCalyxPartyMutationResult FCalyxPartyManager::PruneExpiredInvites(double NowSeconds)
{
	FCalyxPartyMutationResult Result;
	AppendPrunedExpired(NowSeconds, Result);
	Result.Status = ECalyxPartyActionStatus::Ok;
	return Result;
}

bool FCalyxPartyManager::UpdateGuestDisplayName(const FString& GuestId, const FString& NewDisplayName, TArray<FString>& OutAffectedTargets)
{
	OutAffectedTargets.Reset();
	if (GuestId.IsEmpty() || NewDisplayName.IsEmpty())
	{
		return false;
	}

	bool bAnyChanged = false;
	for (TPair<FString, FCalyxPartyInviteRecord>& Pair : PendingInviteByTarget)
	{
		FCalyxPartyInviteRecord& Invite = Pair.Value;
		if (Invite.InviterGuestId == GuestId && !Invite.InviterDisplayName.Equals(NewDisplayName, ESearchCase::CaseSensitive))
		{
			Invite.InviterDisplayName = NewDisplayName;
			AddUniqueGuest(OutAffectedTargets, Invite.TargetGuestId);
			bAnyChanged = true;
		}
		if (Invite.TargetGuestId == GuestId && !Invite.TargetDisplayName.Equals(NewDisplayName, ESearchCase::CaseSensitive))
		{
			Invite.TargetDisplayName = NewDisplayName;
			bAnyChanged = true;
		}
	}
	return bAnyChanged;
}

void FCalyxPartyManager::ResolveGuestSnapshot(
	const FCalyxGuestSnapshot& Snapshot,
	double NowSeconds,
	FCalyxGuestSnapshot& OutResolved,
	TArray<FString>& OutPartyMembers,
	FCalyxPendingInviteView& OutPendingInvite,
	FCalyxPartyMutationResult* OutExpiryResult)
{
	OutResolved = Snapshot;
	OutPartyMembers.Reset();
	OutPendingInvite = FCalyxPendingInviteView{};

	if (OutExpiryResult)
	{
		*OutExpiryResult = PruneExpiredInvites(NowSeconds);
	}
	else
	{
		PruneExpiredInvites(NowSeconds);
	}

	const uint32 LivePartyId = GetPartyIdForGuest(Snapshot.GuestId);
	if (LivePartyId != 0)
	{
		if (const FCalyxPartyRecord* Party = Parties.Find(LivePartyId))
		{
			OutResolved.bInInvitedParty = true;
			OutResolved.InvitedPartyId = LivePartyId;
			OutResolved.PartyLabel = Party->DisplayLabel.IsEmpty() ? FString(CalyxParty::DefaultInvitedPartyLabel) : Party->DisplayLabel;
			OutPartyMembers = Party->MemberGuestIds;
		}
	}
	else if (Snapshot.bInInvitedParty)
	{
		// Invited party disbanded while the guest was held/away; do not strand them in a stale label.
		OutResolved.bInInvitedParty = false;
		OutResolved.InvitedPartyId = 0;
		OutResolved.PartyLabel.Reset();
	}
	else
	{
		// Manual open tag or solo player: preserve sanitized open tag cleanly distinct from invited parties.
		FString SanitizedOpenTag;
		if (!CalyxSocial::ValidateOptionalPartyLabel(Snapshot.PartyLabel, SanitizedOpenTag))
		{
			SanitizedOpenTag.Reset();
		}
		OutResolved.bInInvitedParty = false;
		OutResolved.InvitedPartyId = 0;
		OutResolved.PartyLabel = MoveTemp(SanitizedOpenTag);
	}

	OutPendingInvite = GetPendingInviteForGuest(Snapshot.GuestId, NowSeconds);
}

uint32 FCalyxPartyManager::GetPartyIdForGuest(const FString& GuestId) const
{
	if (const uint32* Found = PartyIdByGuestId.Find(GuestId))
	{
		return *Found;
	}
	return 0;
}

bool FCalyxPartyManager::IsInInvitedParty(const FString& GuestId) const
{
	return GetPartyIdForGuest(GuestId) != 0;
}

bool FCalyxPartyManager::AreInSameInvitedParty(const FString& GuestIdA, const FString& GuestIdB) const
{
	if (GuestIdA.IsEmpty() || GuestIdB.IsEmpty())
	{
		return false;
	}
	const uint32 PartyA = GetPartyIdForGuest(GuestIdA);
	return PartyA != 0 && PartyA == GetPartyIdForGuest(GuestIdB);
}

FString FCalyxPartyManager::GetPartyLabelForGuest(const FString& GuestId) const
{
	const uint32 PartyId = GetPartyIdForGuest(GuestId);
	if (PartyId == 0)
	{
		return FString();
	}
	if (const FCalyxPartyRecord* Party = Parties.Find(PartyId))
	{
		return Party->DisplayLabel;
	}
	return FString();
}

TArray<FString> FCalyxPartyManager::GetPartyMembersForGuest(const FString& GuestId) const
{
	const uint32 PartyId = GetPartyIdForGuest(GuestId);
	if (PartyId == 0)
	{
		return {};
	}
	if (const FCalyxPartyRecord* Party = Parties.Find(PartyId))
	{
		return Party->MemberGuestIds;
	}
	return {};
}

FCalyxPendingInviteView FCalyxPartyManager::GetPendingInviteForGuest(const FString& TargetGuestId, double NowSeconds) const
{
	FCalyxPendingInviteView View;
	if (const FCalyxPartyInviteRecord* Invite = PendingInviteByTarget.Find(TargetGuestId))
	{
		if (NowSeconds < Invite->ExpiresAtSeconds)
		{
			View.SenderGuestId = Invite->InviterGuestId;
			View.SenderDisplayName = Invite->InviterDisplayName;
			View.ExpiresAtServerTime = Invite->ExpiresAtSeconds;
		}
	}
	return View;
}

bool FCalyxPartyManager::GetNextExpirySeconds(double& OutEarliestExpirySeconds) const
{
	bool bFound = false;
	double Earliest = 0.0;
	for (const TPair<FString, FCalyxPartyInviteRecord>& Pair : PendingInviteByTarget)
	{
		if (!bFound || Pair.Value.ExpiresAtSeconds < Earliest)
		{
			Earliest = Pair.Value.ExpiresAtSeconds;
			bFound = true;
		}
	}
	if (bFound)
	{
		OutEarliestExpirySeconds = Earliest;
	}
	return bFound;
}

// ---------------------------------------------------------------- UCalyxPartySubsystem

bool UCalyxPartySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UCalyxPartySubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ExpiryTimerHandle);
	}
	Manager.Reset();
	Super::Deinitialize();
}

double UCalyxPartySubsystem::GetServerNowSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GS = World->GetGameState())
		{
			return GS->GetServerWorldTimeSeconds();
		}
		return World->GetTimeSeconds();
	}
	return FPlatformTime::Seconds();
}

void UCalyxPartySubsystem::FindAllLiveStatesByGuestId(const FString& GuestId, TArray<ACalyxPlayerState*>& OutStates) const
{
	OutStates.Reset();
	if (GuestId.IsEmpty())
	{
		return;
	}
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}
	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawState.Get());
		if (IsValid(PS) && !PS->IsActorBeingDestroyed() && PS->GetGuestId() == GuestId)
		{
			OutStates.Add(PS);
		}
	}
}

ACalyxPlayerState* UCalyxPartySubsystem::FindOnlineGuestByDisplayName(FStringView ExactDisplayName, ACalyxPlayerState*& OutAwayMatch) const
{
	OutAwayMatch = nullptr;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState || ExactDisplayName.IsEmpty())
	{
		return nullptr;
	}

	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->GetGuestId().IsEmpty())
		{
			continue;
		}

		if (FStringView(PS->GetGuestDisplayName()).Equals(ExactDisplayName, ESearchCase::IgnoreCase))
		{
			if (!PS->IsAway() && !PS->IsInactive())
			{
				return PS;
			}
			if (!OutAwayMatch)
			{
				OutAwayMatch = PS;
			}
		}
	}
	return nullptr;
}

ACalyxPlayerState* UCalyxPartySubsystem::FindOnlineGuestById(const FString& GuestId, ACalyxPlayerState*& OutAwayMatch) const
{
	OutAwayMatch = nullptr;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState || GuestId.IsEmpty())
	{
		return nullptr;
	}

	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->GetGuestId() != GuestId)
		{
			continue;
		}
		if (!PS->IsAway() && !PS->IsInactive())
		{
			return PS;
		}
		if (!OutAwayMatch)
		{
			OutAwayMatch = PS;
		}
	}
	return nullptr;
}

bool UCalyxPartySubsystem::IsGuestOnline(const FString& GuestId) const
{
	ACalyxPlayerState* IgnoredAway = nullptr;
	return FindOnlineGuestById(GuestId, IgnoredAway) != nullptr;
}

void UCalyxPartySubsystem::SyncPlayerStateFromManager(ACalyxPlayerState& State, double NowSeconds)
{
	const FString& GuestId = State.GetGuestId();
	const uint32 PartyId = Manager.GetPartyIdForGuest(GuestId);
	const bool bInvited = (PartyId != 0);
	const FString PartyLabel = bInvited ? Manager.GetPartyLabelForGuest(GuestId) : FString();
	const TArray<FString> Members = bInvited ? Manager.GetPartyMembersForGuest(GuestId) : TArray<FString>();
	const FCalyxPendingInviteView Pending = Manager.GetPendingInviteForGuest(GuestId, NowSeconds);

	State.ServerApplyPartyState(
		bInvited,
		PartyId,
		PartyLabel,
		Members,
		Pending.SenderGuestId,
		Pending.SenderDisplayName,
		Pending.ExpiresAtServerTime);
}

void UCalyxPartySubsystem::SyncGuestState(const FString& GuestId)
{
	const double Now = GetServerNowSeconds();
	TArray<ACalyxPlayerState*> States;
	FindAllLiveStatesByGuestId(GuestId, States);
	for (ACalyxPlayerState* PS : States)
	{
		if (IsValid(PS))
		{
			SyncPlayerStateFromManager(*PS, Now);
		}
	}
}

void UCalyxPartySubsystem::ApplyMutationResult(const FCalyxPartyMutationResult& Result)
{
	for (const FString& GuestId : Result.AffectedGuestIds)
	{
		SyncGuestState(GuestId);
	}

	for (const FCalyxPartyNoticeEvent& Event : Result.Notices)
	{
		ACalyxPlayerState* AwayMatch = nullptr;
		if (ACalyxPlayerState* OnlineTarget = FindOnlineGuestById(Event.RecipientGuestId, AwayMatch))
		{
			OnlineTarget->ServerSendNotice(Event.Kind, Event.Message);
		}
	}

	ScheduleNextExpiryTimer();
}

void UCalyxPartySubsystem::ScheduleNextExpiryTimer()
{
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return;
	}

	double EarliestExpiry = 0.0;
	if (!Manager.GetNextExpirySeconds(EarliestExpiry))
	{
		World->GetTimerManager().ClearTimer(ExpiryTimerHandle);
		return;
	}

	const double Now = GetServerNowSeconds();
	const float Delay = FMath::Max(0.05f, static_cast<float>(EarliestExpiry - Now));
	World->GetTimerManager().SetTimer(ExpiryTimerHandle, this, &UCalyxPartySubsystem::HandleExpiryTimer, Delay, /*bLoop=*/false);
}

void UCalyxPartySubsystem::HandleExpiryTimer()
{
	PruneExpiredAndNotify();
}

void UCalyxPartySubsystem::PruneExpiredAndNotify()
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || World->bIsTearingDown)
	{
		return;
	}

	const FCalyxPartyMutationResult Result = Manager.PruneExpiredInvites(GetServerNowSeconds());
	ApplyMutationResult(Result);
}

void UCalyxPartySubsystem::ServerInviteResolvedTarget(ACalyxPlayerState& Inviter, ACalyxPlayerState& Target)
{
	const double Now = GetServerNowSeconds();
	const FCalyxPartyMutationResult Result = Manager.CreateInvite(
		Inviter.GetGuestId(),
		Inviter.GetGuestDisplayName(),
		Target.GetGuestId(),
		Target.GetGuestDisplayName(),
		Now);
	ApplyMutationResult(Result);
}

void UCalyxPartySubsystem::ServerInviteByName(ACalyxPlayerState& Inviter, const FString& RawExactName)
{
	if (!Inviter.HasAuthority())
	{
		return;
	}

	PruneExpiredAndNotify();

	FString ExactName;
	if (!CalyxSocial::ValidateExactInviteTargetName(RawExactName, ExactName))
	{
		Inviter.ServerSendNotice(
			ECalyxSocialNoticeKind::ValidationError,
			FString::Printf(TEXT("Player name must be 1-%d single-line characters."), CalyxSocial::MaxGuestNameLength));
		return;
	}

	ACalyxPlayerState* AwayMatch = nullptr;
	ACalyxPlayerState* Target = FindOnlineGuestByDisplayName(ExactName, AwayMatch);
	if (!Target)
	{
		if (AwayMatch)
		{
			Inviter.ServerSendNotice(
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("%s is currently away and cannot be invited."), *AwayMatch->GetGuestDisplayName()));
		}
		else
		{
			Inviter.ServerSendNotice(
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("No online player named '%s' was found."), *ExactName));
		}
		return;
	}

	ServerInviteResolvedTarget(Inviter, *Target);
}

void UCalyxPartySubsystem::ServerInviteByGuestId(ACalyxPlayerState& Inviter, const FString& TargetGuestId)
{
	if (!Inviter.HasAuthority())
	{
		return;
	}

	PruneExpiredAndNotify();

	if (!CalyxSocial::IsValidGuestId(TargetGuestId))
	{
		Inviter.ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Invalid player target."));
		return;
	}

	ACalyxPlayerState* AwayMatch = nullptr;
	ACalyxPlayerState* Target = FindOnlineGuestById(TargetGuestId, AwayMatch);
	if (!Target)
	{
		if (AwayMatch)
		{
			Inviter.ServerSendNotice(
				ECalyxSocialNoticeKind::ValidationError,
				FString::Printf(TEXT("%s is currently away and cannot be invited."), *AwayMatch->GetGuestDisplayName()));
		}
		else
		{
			Inviter.ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("That player is no longer online."));
		}
		return;
	}

	ServerInviteResolvedTarget(Inviter, *Target);
}

void UCalyxPartySubsystem::ServerAcceptInvite(ACalyxPlayerState& Target)
{
	if (!Target.HasAuthority())
	{
		return;
	}

	const double Now = GetServerNowSeconds();
	const FCalyxPendingInviteView Preview = Manager.GetPendingInviteForGuest(Target.GetGuestId(), Now);
	const bool bInviterOnline = Preview.IsValid() && IsGuestOnline(Preview.SenderGuestId);

	const FCalyxPartyMutationResult Result = Manager.AcceptInvite(
		Target.GetGuestId(),
		Target.GetGuestDisplayName(),
		bInviterOnline,
		Now);
	ApplyMutationResult(Result);
}

void UCalyxPartySubsystem::ServerDeclineInvite(ACalyxPlayerState& Target)
{
	if (!Target.HasAuthority())
	{
		return;
	}

	const FCalyxPartyMutationResult Result = Manager.DeclineInvite(
		Target.GetGuestId(),
		Target.GetGuestDisplayName(),
		GetServerNowSeconds());
	ApplyMutationResult(Result);
}

void UCalyxPartySubsystem::ServerLeaveParty(ACalyxPlayerState& Member, bool bSendNotInPartyNotice)
{
	if (!Member.HasAuthority())
	{
		return;
	}

	const FCalyxPartyMutationResult Result = Manager.LeaveParty(
		Member.GetGuestId(),
		Member.GetGuestDisplayName(),
		GetServerNowSeconds());

	if (Result.Status == ECalyxPartyActionStatus::NotInParty)
	{
		ApplyMutationResult(Result);
		if (bSendNotInPartyNotice)
		{
			Member.ServerSendNotice(ECalyxSocialNoticeKind::PartyRequired, TEXT("You are not in a party."));
		}
		return;
	}

	ApplyMutationResult(Result);
}

void UCalyxPartySubsystem::ServerHandleGuestRenamed(ACalyxPlayerState& Guest)
{
	if (!Guest.HasAuthority())
	{
		return;
	}

	TArray<FString> AffectedTargets;
	if (Manager.UpdateGuestDisplayName(Guest.GetGuestId(), Guest.GetGuestDisplayName(), AffectedTargets))
	{
		for (const FString& TargetId : AffectedTargets)
		{
			SyncGuestState(TargetId);
		}
	}
}

void UCalyxPartySubsystem::ServerHandleGuestDeparted(const FString& GuestId, const FString& DisplayName)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || World->bIsTearingDown)
	{
		return;
	}

	const FCalyxPartyMutationResult Result = Manager.HandleGuestDeparted(GuestId, DisplayName, GetServerNowSeconds());
	ApplyMutationResult(Result);
}

void UCalyxPartySubsystem::ServerSyncGuestAfterSnapshotRestore(
	ACalyxPlayerState& Guest,
	const FCalyxGuestSnapshot& OriginalSnapshot,
	FCalyxGuestSnapshot& OutResolvedSnapshot,
	TArray<FString>& OutPartyMembers,
	FCalyxPendingInviteView& OutPendingInvite)
{
	if (!Guest.HasAuthority())
	{
		return;
	}

	TArray<FString> AffectedTargets;
	Manager.UpdateGuestDisplayName(Guest.GetGuestId(), Guest.GetGuestDisplayName(), AffectedTargets);

	FCalyxPartyMutationResult ExpiryResult;
	Manager.ResolveGuestSnapshot(
		OriginalSnapshot,
		GetServerNowSeconds(),
		OutResolvedSnapshot,
		OutPartyMembers,
		OutPendingInvite,
		&ExpiryResult);

	for (const FString& TargetId : AffectedTargets)
	{
		SyncGuestState(TargetId);
	}
	ApplyMutationResult(ExpiryResult);
}
