#include "CalyxParty.h"
#include "CalyxSocial.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool HasNoticeFor(const FCalyxPartyMutationResult& Result, const FString& RecipientGuestId, const TCHAR* Substring = nullptr)
	{
		for (const FCalyxPartyNoticeEvent& Event : Result.Notices)
		{
			if (Event.RecipientGuestId != RecipientGuestId)
			{
				continue;
			}
			if (!Substring || Event.Message.Contains(Substring, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	int32 CountNoticesFor(const FCalyxPartyMutationResult& Result, const FString& RecipientGuestId)
	{
		int32 Count = 0;
		for (const FCalyxPartyNoticeEvent& Event : Result.Notices)
		{
			if (Event.RecipientGuestId == RecipientGuestId)
			{
				++Count;
			}
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPartyCommandsAndExactNamesTest,
	"Calyx.Party.CommandsAndExactNames",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPartyCommandsAndExactNamesTest::RunTest(const FString& Parameters)
{
	// /invite preserves exact display names including internal spaces.
	{
		const FCalyxParsedChatCommand Cmd = CalyxSocial::ParseChatCommand(TEXT("/invite Sunreach Ridge"), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("/invite parsed"), Cmd.Kind, ECalyxChatParseKind::Invite);
		TestEqualSensitive(TEXT("/invite keeps space inside name"), Cmd.Text, FString(TEXT("Sunreach Ridge")));
	}
	{
		const FCalyxParsedChatCommand Cmd = CalyxSocial::ParseChatCommand(TEXT("  /INVITE   Tala 2  "), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("Case-insensitive /INVITE parsed"), Cmd.Kind, ECalyxChatParseKind::Invite);
		TestEqualSensitive(TEXT("Outer spaces trimmed, inner space kept"), Cmd.Text, FString(TEXT("Tala 2")));
	}
	{
		// Double internal space is NOT silently collapsed into a different player's name.
		const FCalyxParsedChatCommand Cmd = CalyxSocial::ParseChatCommand(TEXT("/invite Tala  2"), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("/invite parses raw trimmed name"), Cmd.Kind, ECalyxChatParseKind::Invite);
		TestNotEqual(TEXT("Mismatched double space does not collapse to single space"), Cmd.Text, FString(TEXT("Tala 2")));
	}
	{
		const FCalyxParsedChatCommand MissingArg = CalyxSocial::ParseChatCommand(TEXT("/invite   "), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("Bare /invite fails"), MissingArg.Kind, ECalyxChatParseKind::Error);
		TestEqual(TEXT("Bare /invite notice kind"), MissingArg.NoticeKind, ECalyxSocialNoticeKind::ValidationError);

		const FString Over20 = FString::Printf(TEXT("/invite %s"), *FString::ChrN(CalyxSocial::MaxGuestNameLength + 1, TEXT('a')));
		const FCalyxParsedChatCommand TooLong = CalyxSocial::ParseChatCommand(Over20, ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("Over-length /invite fails"), TooLong.Kind, ECalyxChatParseKind::Error);

		const FCalyxParsedChatCommand BadChars = CalyxSocial::ParseChatCommand(TEXT("/invite Alice\nBob"), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("Control char /invite fails"), BadChars.Kind, ECalyxChatParseKind::Error);
	}

	// /accept, /decline, /leave parse cleanly and reject unexpected arguments.
	{
		TestEqual(TEXT("/accept parses"), CalyxSocial::ParseChatCommand(TEXT("/accept"), ECalyxChatChannel::Say, TEXT("")).Kind, ECalyxChatParseKind::AcceptInvite);
		TestEqual(TEXT("/ACCEPT parses"), CalyxSocial::ParseChatCommand(TEXT(" /ACCEPT "), ECalyxChatChannel::Say, TEXT("")).Kind, ECalyxChatParseKind::AcceptInvite);
		TestEqual(TEXT("/accept with arg fails"), CalyxSocial::ParseChatCommand(TEXT("/accept Alice"), ECalyxChatChannel::Say, TEXT("")).Kind, ECalyxChatParseKind::Error);

		TestEqual(TEXT("/decline parses"), CalyxSocial::ParseChatCommand(TEXT("/decline"), ECalyxChatChannel::Say, TEXT("")).Kind, ECalyxChatParseKind::DeclineInvite);
		TestEqual(TEXT("/decline with arg fails"), CalyxSocial::ParseChatCommand(TEXT("/decline Alice"), ECalyxChatChannel::Say, TEXT("")).Kind, ECalyxChatParseKind::Error);

		TestEqual(TEXT("/leave parses"), CalyxSocial::ParseChatCommand(TEXT("/leave"), ECalyxChatChannel::Party, TEXT("Private Party")).Kind, ECalyxChatParseKind::LeaveParty);
		TestEqual(TEXT("/leave with arg fails"), CalyxSocial::ParseChatCommand(TEXT("/leave now"), ECalyxChatChannel::Party, TEXT("Private Party")).Kind, ECalyxChatParseKind::Error);
	}

	// Existing /say and /party behavior stays intact.
	{
		const FCalyxParsedChatCommand SayCmd = CalyxSocial::ParseChatCommand(TEXT("/say Ready at ford"), ECalyxChatChannel::Party, TEXT(""));
		TestEqual(TEXT("/say still sends"), SayCmd.Kind, ECalyxChatParseKind::Send);
		TestEqual(TEXT("/say channel"), SayCmd.Channel, ECalyxChatChannel::Say);

		const FCalyxParsedChatCommand PartyNoGroup = CalyxSocial::ParseChatCommand(TEXT("/party hello"), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("/party without group errors"), PartyNoGroup.Kind, ECalyxChatParseKind::Error);
		TestEqual(TEXT("/party without group kind"), PartyNoGroup.NoticeKind, ECalyxSocialNoticeKind::PartyRequired);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPartyLifecycleRepeatedAndStaleTest,
	"Calyx.Party.LifecycleRepeatedAndStale",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPartyLifecycleRepeatedAndStaleTest::RunTest(const FString& Parameters)
{
	FCalyxPartyManager Manager;
	const FString AliceId = TEXT("g_alice");
	const FString BobId = TEXT("g_bob");
	const FString CarolId = TEXT("g_carol");
	const FString DaveId = TEXT("g_dave");

	// Self-invite rejected.
	{
		const FCalyxPartyMutationResult Res = Manager.CreateInvite(AliceId, TEXT("Alice"), AliceId, TEXT("Alice"), 10.0);
		TestEqual(TEXT("Self invite rejected"), Res.Status, ECalyxPartyActionStatus::CannotInviteSelf);
		TestEqual(TEXT("No pending invite created"), Manager.GetPendingInviteCount(), 0);
	}

	// Valid invite sends notices to both inviter and target.
	{
		const FCalyxPartyMutationResult Res = Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob Ridge"), 10.0);
		TestEqual(TEXT("Invite succeeds"), Res.Status, ECalyxPartyActionStatus::Ok);
		TestTrue(TEXT("Inviter notified"), HasNoticeFor(Res, AliceId, TEXT("Invited Bob Ridge")));
		TestTrue(TEXT("Target notified"), HasNoticeFor(Res, BobId, TEXT("Alice invited you")));

		const FCalyxPendingInviteView View = Manager.GetPendingInviteForGuest(BobId, 11.0);
		TestTrue(TEXT("Target has valid pending invite view"), View.IsValid());
		TestEqualSensitive(TEXT("Pending sender GuestId matches"), View.SenderGuestId, AliceId);
		TestEqualSensitive(TEXT("Pending sender name matches"), View.SenderDisplayName, FString(TEXT("Alice")));
		TestEqual(TEXT("Pending expiry is t + 30s"), View.ExpiresAtServerTime, 10.0 + CalyxParty::InviteLifetimeSeconds, 1e-6);
	}

	// Repeated invite from same inviter is blocked cleanly without spamming target or extending expiry.
	{
		const FCalyxPartyMutationResult Repeat = Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob Ridge"), 15.0);
		TestEqual(TEXT("Repeated invite rejected as already pending"), Repeat.Status, ECalyxPartyActionStatus::AlreadyPendingFromParty);
		TestTrue(TEXT("Inviter told invite is already pending"), HasNoticeFor(Repeat, AliceId, TEXT("already pending")));
		TestEqual(TEXT("Target is NOT spammed by repeated invite"), CountNoticesFor(Repeat, BobId), 0);
		TestEqual(TEXT("Original expiry unchanged"), Manager.GetPendingInviteForGuest(BobId, 15.0).ExpiresAtServerTime, 10.0 + CalyxParty::InviteLifetimeSeconds, 1e-6);
	}

	// Conflicting invite from a different inviter does not overwrite pending invite.
	{
		const FCalyxPartyMutationResult Conflict = Manager.CreateInvite(CarolId, TEXT("Carol"), BobId, TEXT("Bob Ridge"), 16.0);
		TestEqual(TEXT("Conflicting invite rejected"), Conflict.Status, ECalyxPartyActionStatus::TargetHasOtherPendingInvite);
		TestEqualSensitive(TEXT("Original inviter preserved"), Manager.GetPendingInviteForGuest(BobId, 16.0).SenderGuestId, AliceId);
	}

	// Stale / mismatched target cannot accept or decline Bob's invite.
	{
		const FCalyxPartyMutationResult WrongAccept = Manager.AcceptInvite(CarolId, TEXT("Carol"), true, 17.0);
		TestEqual(TEXT("Wrong guest accept fails"), WrongAccept.Status, ECalyxPartyActionStatus::NoPendingInvite);
		const FCalyxPartyMutationResult WrongDecline = Manager.DeclineInvite(CarolId, TEXT("Carol"), 17.5);
		TestEqual(TEXT("Wrong guest decline fails"), WrongDecline.Status, ECalyxPartyActionStatus::NoPendingInvite);
		TestTrue(TEXT("Bob's pending invite still intact"), Manager.GetPendingInviteForGuest(BobId, 17.5).IsValid());
	}

	// Away solo inviter cannot be silently formed into a party while offline.
	{
		const FCalyxPartyMutationResult AwayAccept = Manager.AcceptInvite(BobId, TEXT("Bob Ridge"), /*bInviterOnline=*/false, 18.0);
		TestEqual(TEXT("Accept while solo inviter away fails"), AwayAccept.Status, ECalyxPartyActionStatus::InviterUnavailable);
		TestEqual(TEXT("No party formed while solo inviter away"), Manager.GetPartyCount(), 0);
		TestTrue(TEXT("Invite remains until return or expiry"), Manager.GetPendingInviteForGuest(BobId, 18.0).IsValid());
	}

	// Rename inviter updates pending invite UI display name without breaking GuestId linkage.
	{
		TArray<FString> Affected;
		TestTrue(TEXT("Rename updates pending invite"), Manager.UpdateGuestDisplayName(AliceId, TEXT("Alice Wren"), Affected));
		TestEqual(TEXT("One target affected"), Affected.Num(), 1);
		TestEqualSensitive(TEXT("Updated sender name visible"), Manager.GetPendingInviteForGuest(BobId, 19.0).SenderDisplayName, FString(TEXT("Alice Wren")));
	}

	// Decline notifies both and clears pending invite.
	{
		const FCalyxPartyMutationResult Declined = Manager.DeclineInvite(BobId, TEXT("Bob Ridge"), 20.0);
		TestEqual(TEXT("Decline succeeds"), Declined.Status, ECalyxPartyActionStatus::Ok);
		TestTrue(TEXT("Target notified of decline"), HasNoticeFor(Declined, BobId, TEXT("Declined")));
		TestTrue(TEXT("Inviter notified of decline"), HasNoticeFor(Declined, AliceId, TEXT("declined")));
		TestFalse(TEXT("Pending invite cleared"), Manager.GetPendingInviteForGuest(BobId, 20.0).IsValid());
		TestEqual(TEXT("Second accept after decline fails"), Manager.AcceptInvite(BobId, TEXT("Bob Ridge"), true, 21.0).Status, ECalyxPartyActionStatus::NoPendingInvite);
	}

	// Solo inviter invites Bob and Carol; Bob accepts first (forming party), promoting Carol's invite cleanly.
	{
		TestEqual(TEXT("Re-invite Bob succeeds"), Manager.CreateInvite(AliceId, TEXT("Alice Wren"), BobId, TEXT("Bob Ridge"), 30.0).Status, ECalyxPartyActionStatus::Ok);
		TestEqual(TEXT("Invite Carol succeeds"), Manager.CreateInvite(AliceId, TEXT("Alice Wren"), CarolId, TEXT("Carol"), 31.0).Status, ECalyxPartyActionStatus::Ok);

		const FCalyxPartyMutationResult BobAccept = Manager.AcceptInvite(BobId, TEXT("Bob Ridge"), true, 32.0);
		TestEqual(TEXT("Bob accept succeeds"), BobAccept.Status, ECalyxPartyActionStatus::Ok);
		TestTrue(TEXT("Alice and Bob in same party"), Manager.AreInSameInvitedParty(AliceId, BobId));
		TestEqual(TEXT("Repeated accept after join fails"), Manager.AcceptInvite(BobId, TEXT("Bob Ridge"), true, 32.5).Status, ECalyxPartyActionStatus::NoPendingInvite);

		// Bob (same party) trying to re-invite Carol fails as AlreadyPendingFromParty.
		TestEqual(TEXT("Teammate repeat invite rejected"), Manager.CreateInvite(BobId, TEXT("Bob Ridge"), CarolId, TEXT("Carol"), 33.0).Status, ECalyxPartyActionStatus::AlreadyPendingFromParty);

		// Carol accepts promoted invite and joins the same party.
		const FCalyxPartyMutationResult CarolAccept = Manager.AcceptInvite(CarolId, TEXT("Carol"), true, 34.0);
		TestEqual(TEXT("Carol accept succeeds"), CarolAccept.Status, ECalyxPartyActionStatus::Ok);
		TestTrue(TEXT("Carol in same party as Alice"), Manager.AreInSameInvitedParty(AliceId, CarolId));
		TestTrue(TEXT("Carol in same party as Bob"), Manager.AreInSameInvitedParty(BobId, CarolId));
		TestEqual(TEXT("Party has 3 members"), Manager.GetPartyMembersForGuest(AliceId).Num(), 3);
	}

	// Founder leaves: party is NOT stranded; outgoing invite by leaver is cancelled and cannot silently re-add.
	{
		TestEqual(TEXT("Alice invites Dave"), Manager.CreateInvite(AliceId, TEXT("Alice Wren"), DaveId, TEXT("Dave"), 40.0).Status, ECalyxPartyActionStatus::Ok);
		const FCalyxPartyMutationResult AliceLeave = Manager.LeaveParty(AliceId, TEXT("Alice Wren"), 41.0);
		TestEqual(TEXT("Alice leave succeeds"), AliceLeave.Status, ECalyxPartyActionStatus::Ok);
		TestFalse(TEXT("Alice no longer in party"), Manager.IsInInvitedParty(AliceId));
		TestTrue(TEXT("Bob and Carol stay in party after founder leaves"), Manager.AreInSameInvitedParty(BobId, CarolId));
		TestTrue(TEXT("Dave notified invite cancelled when inviter left"), HasNoticeFor(AliceLeave, DaveId, TEXT("cancelled")));
		TestEqual(TEXT("Dave cannot accept cancelled invite"), Manager.AcceptInvite(DaveId, TEXT("Dave"), true, 42.0).Status, ECalyxPartyActionStatus::NoPendingInvite);
	}

	// Two-person party disbands cleanly when one leaves (no stranded 1-person private party).
	{
		const FCalyxPartyMutationResult BobLeave = Manager.LeaveParty(BobId, TEXT("Bob Ridge"), 45.0);
		TestEqual(TEXT("Bob leave succeeds"), BobLeave.Status, ECalyxPartyActionStatus::Ok);
		TestFalse(TEXT("Bob not in party"), Manager.IsInInvitedParty(BobId));
		TestFalse(TEXT("Carol not stranded in 1-person party"), Manager.IsInInvitedParty(CarolId));
		TestEqual(TEXT("Party count is 0 after disband"), Manager.GetPartyCount(), 0);
		TestTrue(TEXT("Carol notified party disbanded"), HasNoticeFor(BobLeave, CarolId, TEXT("disbanded")));
	}

	// Departed target cannot be impersonated by a new guest taking the same display name; old invites cancelled.
	{
		TestEqual(TEXT("Alice invites Bob"), Manager.CreateInvite(AliceId, TEXT("Alice Wren"), BobId, TEXT("Bob Ridge"), 50.0).Status, ECalyxPartyActionStatus::Ok);
		const FCalyxPartyMutationResult BobDeparted = Manager.HandleGuestDeparted(BobId, TEXT("Bob Ridge"), 51.0);
		TestTrue(TEXT("Alice notified invite to departed guest cancelled"), HasNoticeFor(BobDeparted, AliceId, TEXT("cancelled")));
		TestEqual(TEXT("New guest reusing name cannot accept old invite"), Manager.AcceptInvite(TEXT("g_bob_new"), TEXT("Bob Ridge"), true, 52.0).Status, ECalyxPartyActionStatus::NoPendingInvite);
	}

	// Solo inviter accepting someone else's party cancels their own stale outgoing invites.
	{
		TestEqual(TEXT("Bob invites Carol"), Manager.CreateInvite(BobId, TEXT("Bob Ridge"), CarolId, TEXT("Carol"), 60.0).Status, ECalyxPartyActionStatus::Ok);
		TestEqual(TEXT("Dave invites Bob"), Manager.CreateInvite(DaveId, TEXT("Dave"), BobId, TEXT("Bob Ridge"), 61.0).Status, ECalyxPartyActionStatus::Ok);
		const FCalyxPartyMutationResult BobJoinDave = Manager.AcceptInvite(BobId, TEXT("Bob Ridge"), true, 62.0);
		TestEqual(TEXT("Bob joins Dave"), BobJoinDave.Status, ECalyxPartyActionStatus::Ok);
		TestTrue(TEXT("Carol notified Bob's old invite cancelled"), HasNoticeFor(BobJoinDave, CarolId, TEXT("cancelled")));
		TestEqual(TEXT("Carol cannot silently join Dave's party"), Manager.AcceptInvite(CarolId, TEXT("Carol"), true, 63.0).Status, ECalyxPartyActionStatus::NoPendingInvite);
	}

	// Scale up to 20 players and verify cap on both concurrent accept and new invite.
	{
		Manager.Reset();
		const FString Founder = TEXT("g_p1");
		for (int32 i = 2; i <= 19; ++i)
		{
			const FString MemberId = FString::Printf(TEXT("g_p%d"), i);
			const FString MemberName = FString::Printf(TEXT("Seeker %d"), i);
			TestEqual(TEXT("Invite up to 19"), Manager.CreateInvite(Founder, TEXT("Seeker"), MemberId, MemberName, 100.0 + i).Status, ECalyxPartyActionStatus::Ok);
			TestEqual(TEXT("Accept up to 19"), Manager.AcceptInvite(MemberId, MemberName, true, 100.5 + i).Status, ECalyxPartyActionStatus::Ok);
		}
		TestEqual(TEXT("Party has 19 members"), Manager.GetPartyMembersForGuest(Founder).Num(), 19);

		// Two pending invites while at 19 members: first fills to 20, second fails cleanly as PartyFull.
		TestEqual(TEXT("Invite 20th succeeds"), Manager.CreateInvite(Founder, TEXT("Seeker"), TEXT("g_p20"), TEXT("Seeker 20"), 130.0).Status, ECalyxPartyActionStatus::Ok);
		TestEqual(TEXT("Concurrent 21st invite while at 19 succeeds"), Manager.CreateInvite(TEXT("g_p2"), TEXT("Seeker 2"), TEXT("g_p21"), TEXT("Seeker 21"), 131.0).Status, ECalyxPartyActionStatus::Ok);

		TestEqual(TEXT("20th accept reaches cap"), Manager.AcceptInvite(TEXT("g_p20"), TEXT("Seeker 20"), true, 132.0).Status, ECalyxPartyActionStatus::Ok);
		TestEqual(TEXT("Party capped at 20"), Manager.GetPartyMembersForGuest(Founder).Num(), CalyxParty::MaxPartySize);

		const FCalyxPartyMutationResult OverCapAccept = Manager.AcceptInvite(TEXT("g_p21"), TEXT("Seeker 21"), true, 133.0);
		TestEqual(TEXT("21st accept rejected as PartyFull"), OverCapAccept.Status, ECalyxPartyActionStatus::PartyFull);
		TestFalse(TEXT("21st guest not added"), Manager.IsInInvitedParty(TEXT("g_p21")));

		const FCalyxPartyMutationResult OverCapInvite = Manager.CreateInvite(TEXT("g_p20"), TEXT("Seeker 20"), TEXT("g_p22"), TEXT("Seeker 22"), 134.0);
		TestEqual(TEXT("New invite at 20 rejected as PartyFull"), OverCapInvite.Status, ECalyxPartyActionStatus::PartyFull);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPartyExpiryNoticesTest,
	"Calyx.Party.ExpiryNoticesToBoth",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPartyExpiryNoticesTest::RunTest(const FString& Parameters)
{
	FCalyxPartyManager Manager;
	const FString AliceId = TEXT("g_alice");
	const FString BobId = TEXT("g_bob");

	// Timer-driven prune emits expiry notices to both inviter and target exactly once.
	{
		TestEqual(TEXT("Create invite at t=100"), Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob"), 100.0).Status, ECalyxPartyActionStatus::Ok);
		double NextExpiry = 0.0;
		TestTrue(TEXT("Next expiry reported"), Manager.GetNextExpirySeconds(NextExpiry));
		TestEqual(TEXT("Next expiry is 130"), NextExpiry, 100.0 + CalyxParty::InviteLifetimeSeconds, 1e-6);

		// Just before expiry: still active.
		const FCalyxPartyMutationResult Before = Manager.PruneExpiredInvites(100.0 + CalyxParty::InviteLifetimeSeconds - 0.1);
		TestEqual(TEXT("No expiry notices before deadline"), Before.Notices.Num(), 0);
		TestTrue(TEXT("Invite still valid before deadline"), Manager.GetPendingInviteForGuest(BobId, 129.9).IsValid());

		// At exact deadline: expired and both notified.
		const FCalyxPartyMutationResult AtExpiry = Manager.PruneExpiredInvites(100.0 + CalyxParty::InviteLifetimeSeconds);
		TestEqual(TEXT("Pending invite removed"), Manager.GetPendingInviteCount(), 0);
		TestFalse(TEXT("No next expiry once empty"), Manager.GetNextExpirySeconds(NextExpiry));
		TestTrue(TEXT("Inviter receives expiry notice"), HasNoticeFor(AtExpiry, AliceId, TEXT("expired")));
		TestTrue(TEXT("Target receives expiry notice"), HasNoticeFor(AtExpiry, BobId, TEXT("expired")));

		// Subsequent prune does not duplicate notices.
		const FCalyxPartyMutationResult After = Manager.PruneExpiredInvites(200.0);
		TestEqual(TEXT("No duplicate expiry notices"), After.Notices.Num(), 0);
	}

	// Eager expiry when target tries /accept right after deadline notifies both and never adds to party.
	{
		TestEqual(TEXT("Create second invite at t=200"), Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob"), 200.0).Status, ECalyxPartyActionStatus::Ok);
		const FCalyxPartyMutationResult LateAccept = Manager.AcceptInvite(BobId, TEXT("Bob"), true, 200.0 + CalyxParty::InviteLifetimeSeconds);
		TestEqual(TEXT("Late accept returns InviteExpired"), LateAccept.Status, ECalyxPartyActionStatus::InviteExpired);
		TestFalse(TEXT("Neither player added to party"), Manager.IsInInvitedParty(AliceId) || Manager.IsInInvitedParty(BobId));
		TestTrue(TEXT("Inviter notified of expiry on late accept"), HasNoticeFor(LateAccept, AliceId, TEXT("expired")));
		TestTrue(TEXT("Target notified of expiry on late accept"), HasNoticeFor(LateAccept, BobId, TEXT("expired")));
		TestEqual(TEXT("Target gets exactly one expiry notice (no duplicate)"), CountNoticesFor(LateAccept, BobId), 1);
	}

	// Eager expiry on late /decline notifies both cleanly.
	{
		TestEqual(TEXT("Create third invite at t=300"), Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob"), 300.0).Status, ECalyxPartyActionStatus::Ok);
		const FCalyxPartyMutationResult LateDecline = Manager.DeclineInvite(BobId, TEXT("Bob"), 300.0 + CalyxParty::InviteLifetimeSeconds + 5.0);
		TestEqual(TEXT("Late decline returns InviteExpired"), LateDecline.Status, ECalyxPartyActionStatus::InviteExpired);
		TestTrue(TEXT("Inviter notified of expiry on late decline"), HasNoticeFor(LateDecline, AliceId, TEXT("expired")));
		TestTrue(TEXT("Target notified of expiry on late decline"), HasNoticeFor(LateDecline, BobId, TEXT("expired")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPartyNoLabelBypassTest,
	"Calyx.Party.NoPartyLabelBypass",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPartyNoLabelBypassTest::RunTest(const FString& Parameters)
{
	FCalyxPartyManager Manager;
	TestEqual(TEXT("Form invited party 1"), Manager.CreateInvite(TEXT("g_a"), TEXT("Alice"), TEXT("g_b"), TEXT("Bob"), 10.0).Status, ECalyxPartyActionStatus::Ok);
	TestEqual(TEXT("Accept invited party 1"), Manager.AcceptInvite(TEXT("g_b"), TEXT("Bob"), true, 11.0).Status, ECalyxPartyActionStatus::Ok);

	TestEqual(TEXT("Form invited party 2"), Manager.CreateInvite(TEXT("g_c"), TEXT("Carol"), TEXT("g_d"), TEXT("Dave"), 12.0).Status, ECalyxPartyActionStatus::Ok);
	TestEqual(TEXT("Accept invited party 2"), Manager.AcceptInvite(TEXT("g_d"), TEXT("Dave"), true, 13.0).Status, ECalyxPartyActionStatus::Ok);

	const uint32 Party1Id = Manager.GetPartyIdForGuest(TEXT("g_a"));
	const uint32 Party2Id = Manager.GetPartyIdForGuest(TEXT("g_c"));
	const FString InvitedLabelKey = CalyxSocial::NormalizePartyKey(Manager.GetPartyLabelForGuest(TEXT("g_a")));

	TestTrue(TEXT("Party 1 ID valid"), Party1Id != 0);
	TestTrue(TEXT("Party 2 ID valid and distinct"), Party2Id != 0 && Party2Id != Party1Id);
	TestFalse(TEXT("Invited party label is non-empty"), InvitedLabelKey.IsEmpty());

	// Outsider types the exact invited party label as a manual open tag.
	const FString OutsiderOpenKey = InvitedLabelKey;

	// Invited party 1 members chat with each other only.
	TestTrue(TEXT("Invited party 1 members receive /party"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, true, Party1Id, TEXT(""), true, Party1Id, TEXT(""), false, false));

	// Second invited party with identical display label is completely isolated.
	TestFalse(TEXT("Invited party 2 cannot read party 1 /party"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, true, Party1Id, TEXT(""), true, Party2Id, TEXT(""), false, false));

	// Outsider typing the invited party's exact label cannot eavesdrop or inject.
	TestFalse(TEXT("Manual open tag matching invited label CANNOT read invited /party"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, true, Party1Id, TEXT(""), false, 0, OutsiderOpenKey, false, false));
	TestFalse(TEXT("Manual open tag matching invited label CANNOT inject into invited /party"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, false, 0, OutsiderOpenKey, true, Party1Id, TEXT(""), false, false));

	// Existing manual open tags (check_guests / check_combat / check_return) remain functional and case-insensitive.
	TestTrue(TEXT("Open tags Juniper and juniper still share /party"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, false, 0, TEXT("juniper"), false, 0, TEXT("JUNIPER"), false, false));
	TestFalse(TEXT("Different open tags stay isolated"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, false, 0, TEXT("juniper"), false, 0, TEXT("lilac"), false, false));

	// World /say still reaches everyone regardless of party mode (players remain free to play together without party).
	TestTrue(TEXT("/say reaches outsider from invited party"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Say, true, Party1Id, TEXT(""), false, 0, TEXT(""), false, false));
	TestFalse(TEXT("/party skips away invited teammate"),
		CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, true, Party1Id, TEXT(""), true, Party1Id, TEXT(""), true, false));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPartySnapshotReconnectTest,
	"Calyx.Party.SnapshotAndReconnect",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPartySnapshotReconnectTest::RunTest(const FString& Parameters)
{
	FCalyxPartyManager Manager;
	const FString AliceId = TEXT("g_alice");
	const FString BobId = TEXT("g_bob");
	const FString CarolId = TEXT("g_carol");

	// 1. Invited party persists across 12s reconnect and picks up roster changes made while away.
	TestEqual(TEXT("Alice invites Bob"), Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob"), 10.0).Status, ECalyxPartyActionStatus::Ok);
	TestEqual(TEXT("Bob accepts"), Manager.AcceptInvite(BobId, TEXT("Bob"), true, 11.0).Status, ECalyxPartyActionStatus::Ok);

	FCalyxGuestSnapshot BobSnapshot;
	BobSnapshot.GuestId = BobId;
	BobSnapshot.DisplayName = TEXT("Bob");
	BobSnapshot.PartyLabel = Manager.GetPartyLabelForGuest(BobId);
	BobSnapshot.bAway = true;
	BobSnapshot.bInInvitedParty = true;
	BobSnapshot.InvitedPartyId = Manager.GetPartyIdForGuest(BobId);

	// While Bob is held away (within 12s), Alice adds Carol.
	TestEqual(TEXT("Alice invites Carol while Bob away"), Manager.CreateInvite(AliceId, TEXT("Alice"), CarolId, TEXT("Carol"), 14.0).Status, ECalyxPartyActionStatus::Ok);
	TestEqual(TEXT("Carol accepts"), Manager.AcceptInvite(CarolId, TEXT("Carol"), true, 15.0).Status, ECalyxPartyActionStatus::Ok);

	{
		FCalyxGuestSnapshot Resolved;
		TArray<FString> Members;
		FCalyxPendingInviteView Pending;
		Manager.ResolveGuestSnapshot(BobSnapshot, 18.0, Resolved, Members, Pending);

		TestTrue(TEXT("Reconnect preserves invited membership"), Resolved.bInInvitedParty);
		TestEqual(TEXT("Reconnect preserves same party ID"), Resolved.InvitedPartyId, BobSnapshot.InvitedPartyId);
		TestEqualSensitive(TEXT("Reconnect preserves display party label"), Resolved.PartyLabel, FString(CalyxParty::DefaultInvitedPartyLabel));
		TestEqual(TEXT("Reconnect receives updated 3-member list"), Members.Num(), 3);
		TestTrue(TEXT("Updated member list includes Carol"), Members.Contains(CarolId));
		TestFalse(TEXT("No pending invite"), Pending.IsValid());
	}

	// 2. If the invited party disbanded while the guest was away, reconnect clears stale invited state.
	TestEqual(TEXT("Alice leaves"), Manager.LeaveParty(AliceId, TEXT("Alice"), 20.0).Status, ECalyxPartyActionStatus::Ok);
	TestEqual(TEXT("Carol leaves (party disbands)"), Manager.LeaveParty(CarolId, TEXT("Carol"), 21.0).Status, ECalyxPartyActionStatus::Ok);
	TestEqual(TEXT("Party count is 0"), Manager.GetPartyCount(), 0);
	{
		FCalyxGuestSnapshot Resolved;
		TArray<FString> Members;
		FCalyxPendingInviteView Pending;
		Manager.ResolveGuestSnapshot(BobSnapshot, 22.0, Resolved, Members, Pending);

		TestFalse(TEXT("Stale invited flag cleared when party disbanded"), Resolved.bInInvitedParty);
		TestEqual(TEXT("Stale party ID cleared"), Resolved.InvitedPartyId, 0u);
		TestTrue(TEXT("Stale party label cleared (no stranded guest)"), Resolved.PartyLabel.IsEmpty());
		TestEqual(TEXT("Member list empty"), Members.Num(), 0);
	}

	// 3. Manual open-tag snapshot stays preserved and NEVER escalates into an invited party.
	{
		FCalyxGuestSnapshot OpenTagSnap;
		OpenTagSnap.GuestId = TEXT("g_open");
		OpenTagSnap.DisplayName = TEXT("Tala");
		OpenTagSnap.PartyLabel = TEXT("Juniper");
		OpenTagSnap.bInInvitedParty = false;

		FCalyxGuestSnapshot Resolved;
		TArray<FString> Members;
		FCalyxPendingInviteView Pending;
		Manager.ResolveGuestSnapshot(OpenTagSnap, 25.0, Resolved, Members, Pending);

		TestFalse(TEXT("Open tag remains non-invited"), Resolved.bInInvitedParty);
		TestEqual(TEXT("Open tag has no invited party ID"), Resolved.InvitedPartyId, 0u);
		TestEqualSensitive(TEXT("Open tag label preserved"), Resolved.PartyLabel, FString(TEXT("Juniper")));
	}

	// 4. Pending invite survives brief reconnect if unexpired, and expires cleanly if past deadline.
	{
		TestEqual(TEXT("Alice invites Bob again"), Manager.CreateInvite(AliceId, TEXT("Alice"), BobId, TEXT("Bob"), 100.0).Status, ECalyxPartyActionStatus::Ok);

		FCalyxGuestSnapshot SoloSnap;
		SoloSnap.GuestId = BobId;
		SoloSnap.DisplayName = TEXT("Bob");

		FCalyxGuestSnapshot ResolvedEarly;
		TArray<FString> MembersEarly;
		FCalyxPendingInviteView PendingEarly;
		Manager.ResolveGuestSnapshot(SoloSnap, 108.0, ResolvedEarly, MembersEarly, PendingEarly);
		TestTrue(TEXT("Unexpired pending invite survives brief reconnect"), PendingEarly.IsValid());
		TestEqualSensitive(TEXT("Pending sender preserved"), PendingEarly.SenderGuestId, AliceId);

		FCalyxGuestSnapshot ResolvedLate;
		TArray<FString> MembersLate;
		FCalyxPendingInviteView PendingLate;
		FCalyxPartyMutationResult ExpiryResult;
		Manager.ResolveGuestSnapshot(SoloSnap, 100.0 + CalyxParty::InviteLifetimeSeconds + 1.0, ResolvedLate, MembersLate, PendingLate, &ExpiryResult);
		TestFalse(TEXT("Expired pending invite cleared on reconnect"), PendingLate.IsValid());
		TestTrue(TEXT("Both notified when invite expired during reconnect"), HasNoticeFor(ExpiryResult, AliceId, TEXT("expired")) && HasNoticeFor(ExpiryResult, BobId, TEXT("expired")));
	}

	// 5. ACalyxPlayerState CDO sanity: no per-frame tick, clean default party & invite state.
	{
		const ACalyxPlayerState* Cdo = GetDefault<ACalyxPlayerState>();
		if (TestNotNull(TEXT("ACalyxPlayerState CDO exists"), Cdo))
		{
			TestFalse(TEXT("No per-frame tick on ACalyxPlayerState"), Cdo->PrimaryActorTick.bCanEverTick);
			TestFalse(TEXT("Default not in party"), Cdo->IsInParty());
			TestFalse(TEXT("Default not in invited party"), Cdo->IsInInvitedParty());
			TestFalse(TEXT("Default has no pending invite"), Cdo->HasPendingPartyInvite());
			TestTrue(TEXT("Default pending sender ID empty"), Cdo->GetPendingInviteSenderGuestId().IsEmpty());
			TestTrue(TEXT("Default pending sender name empty"), Cdo->GetPendingInviteSenderDisplayName().IsEmpty());
			TestEqual(TEXT("Default pending remaining seconds is 0"), Cdo->GetPendingInviteRemainingSeconds(), 0.0, 1e-6);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
