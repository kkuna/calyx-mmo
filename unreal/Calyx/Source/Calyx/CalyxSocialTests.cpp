#include "CalyxSocial.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSocialValidationTest,
	"Calyx.Social.Validation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSocialValidationTest::RunTest(const FString& Parameters)
{
	// Guest name sanitization: trim, collapse ASCII and Unicode Zs spaces, enforce 1..20 chars.
	TestEqualSensitive(TEXT("Trim and collapse spaces"), CalyxSocial::SanitizeGuestName(TEXT("  Sunreach   Ridge  ")), FString(TEXT("Sunreach Ridge")));
	TestEqualSensitive(TEXT("Collapse Unicode Zs spaces"), CalyxSocial::SanitizeGuestName(TEXT("A\u00A0\u00A0B\u2003C\u3000D")), FString(TEXT("A B C D")));
	TestEqualSensitive(TEXT("Allow Unicode letters"), CalyxSocial::SanitizeGuestName(TEXT("  \u00C9lodie  \u68EE  ")), FString(TEXT("\u00C9lodie \u68EE")));

	const FString Exact20 = FString::ChrN(CalyxSocial::MaxGuestNameLength, TEXT('a'));
	const FString Over20 = FString::ChrN(CalyxSocial::MaxGuestNameLength + 1, TEXT('a'));
	TestEqualSensitive(TEXT("Accept exact 20-char name"), CalyxSocial::SanitizeGuestName(Exact20), Exact20);
	TestEqualSensitive(TEXT("Accept 20-char name with outer spaces"), CalyxSocial::SanitizeGuestName(FString::Printf(TEXT("  %s  "), *Exact20)), Exact20);
	TestTrue(TEXT("Reject 21-char name"), CalyxSocial::SanitizeGuestName(Over20).IsEmpty());
	TestTrue(TEXT("Reject empty name"), CalyxSocial::SanitizeGuestName(TEXT("")).IsEmpty());
	TestTrue(TEXT("Reject whitespace-only name"), CalyxSocial::SanitizeGuestName(TEXT("  \u00A0\u3000 ")).IsEmpty());

	// Control, line separator, bidi control, and lone surrogate rejection.
	const TCHAR DisallowedChars[] = {
		TEXT('\t'), TEXT('\n'), TEXT('\r'), static_cast<TCHAR>(0x001B), static_cast<TCHAR>(0x007F),
		static_cast<TCHAR>(0x0085), static_cast<TCHAR>(0x009F), static_cast<TCHAR>(0x2028), static_cast<TCHAR>(0x2029),
		static_cast<TCHAR>(0x061C), static_cast<TCHAR>(0x200E), static_cast<TCHAR>(0x200F),
		static_cast<TCHAR>(0x202A), static_cast<TCHAR>(0x202E), static_cast<TCHAR>(0x2066), static_cast<TCHAR>(0x2069),
		static_cast<TCHAR>(0xD800), static_cast<TCHAR>(0xDC00)
	};
	for (const TCHAR Bad : DisallowedChars)
	{
		FString Sample = TEXT("Al");
		Sample.AppendChar(Bad);
		Sample.Append(TEXT("ice"));
		TestTrue(TEXT("Reject disallowed char in guest name"), CalyxSocial::SanitizeGuestName(Sample).IsEmpty());
		TestTrue(TEXT("Reject disallowed char in chat text"), CalyxSocial::SanitizeChatText(Sample).IsEmpty());
	}

	// Optional party label: empty/spaces clear cleanly; disallowed or >20 fail.
	FString CleanParty;
	TestTrue(TEXT("Empty party clears"), CalyxSocial::ValidateOptionalPartyLabel(TEXT(""), CleanParty));
	TestTrue(TEXT("Cleared party is empty"), CleanParty.IsEmpty());
	TestTrue(TEXT("Whitespace-only party clears"), CalyxSocial::ValidateOptionalPartyLabel(TEXT("  \u00A0 "), CleanParty));
	TestTrue(TEXT("Whitespace-only party yields empty"), CleanParty.IsEmpty());
	TestTrue(TEXT("Valid party accepted"), CalyxSocial::ValidateOptionalPartyLabel(TEXT("  Alpha   Squad "), CleanParty));
	TestEqualSensitive(TEXT("Valid party normalized"), CleanParty, FString(TEXT("Alpha Squad")));
	TestFalse(TEXT("Over-limit party rejected"), CalyxSocial::ValidateOptionalPartyLabel(Over20, CleanParty));
	TestFalse(TEXT("Newline party rejected"), CalyxSocial::ValidateOptionalPartyLabel(TEXT("Alpha\nBeta"), CleanParty));

	// Chat text 200-char limit.
	const FString Exact200 = FString::ChrN(CalyxSocial::MaxChatTextLength, TEXT('x'));
	const FString Over200 = FString::ChrN(CalyxSocial::MaxChatTextLength + 1, TEXT('x'));
	TestEqualSensitive(TEXT("Accept exact 200-char chat"), CalyxSocial::SanitizeChatText(Exact200), Exact200);
	TestTrue(TEXT("Reject 201-char chat"), CalyxSocial::SanitizeChatText(Over200).IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSocialUniqueNameAndIdTest,
	"Calyx.Social.UniqueNamesAndGuestId",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSocialUniqueNameAndIdTest::RunTest(const FString& Parameters)
{
	TArray<FString> Taken = { TEXT("Alice"), TEXT("ALICE 2") };
	TestEqualSensitive(TEXT("Case-insensitive duplicate gets next free suffix"), CalyxSocial::AllocateUniqueGuestName(TEXT("alice"), Taken), FString(TEXT("alice 3")));
	TestEqualSensitive(TEXT("Unique name kept as-is"), CalyxSocial::AllocateUniqueGuestName(TEXT("Bob"), Taken), FString(TEXT("Bob")));

	// 20-char collision truncates stem so suffixed name stays <= 20 chars with no double spaces.
	const FString MaxLenName = TEXT("12345678901234567 90");
	TestEqual(TEXT("Fixture length is 20"), MaxLenName.Len(), CalyxSocial::MaxGuestNameLength);
	const FString Suffixed = CalyxSocial::AllocateUniqueGuestName(MaxLenName, { MaxLenName });
	TestTrue(TEXT("Suffixed max-len name fits within 20 chars"), Suffixed.Len() <= CalyxSocial::MaxGuestNameLength);
	TestEqualSensitive(TEXT("Suffixed name trims trailing space before suffix"), Suffixed, FString(TEXT("12345678901234567 2")));

	// Opaque guest IDs are valid, distinct, and separate from Seat letters or display names.
	const FString IdA = CalyxSocial::GenerateOpaqueGuestId();
	const FString IdB = CalyxSocial::GenerateOpaqueGuestId();
	TestTrue(TEXT("Generated GuestId A valid"), CalyxSocial::IsValidGuestId(IdA));
	TestTrue(TEXT("Generated GuestId B valid"), CalyxSocial::IsValidGuestId(IdB));
	TestNotEqual(TEXT("Generated GuestIds are distinct"), IdA, IdB);
	TestTrue(TEXT("Generated GuestId uses opaque prefix"), IdA.StartsWith(TEXT("g_")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSocialChatCommandsAndRoutingTest,
	"Calyx.Social.ChatCommandsAndRouting",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSocialChatCommandsAndRoutingTest::RunTest(const FString& Parameters)
{
	// Slash-command parsing.
	{
		const FCalyxParsedChatCommand Empty = CalyxSocial::ParseChatCommand(TEXT("   "), ECalyxChatChannel::Say, TEXT("Alpha"));
		TestEqual(TEXT("Blank input is Empty"), Empty.Kind, ECalyxChatParseKind::Empty);

		const FCalyxParsedChatCommand SwitchParty = CalyxSocial::ParseChatCommand(TEXT("/PARTY"), ECalyxChatChannel::Say, TEXT("Alpha"));
		TestEqual(TEXT("Bare /PARTY switches channel"), SwitchParty.Kind, ECalyxChatParseKind::SwitchChannel);
		TestEqual(TEXT("Switched channel is Party"), SwitchParty.Channel, ECalyxChatChannel::Party);

		const FCalyxParsedChatCommand SendParty = CalyxSocial::ParseChatCommand(TEXT(" /party  Rally  at  ford "), ECalyxChatChannel::Say, TEXT("Alpha"));
		TestEqual(TEXT("/party with body sends"), SendParty.Kind, ECalyxChatParseKind::Send);
		TestEqual(TEXT("/party channel"), SendParty.Channel, ECalyxChatChannel::Party);
		TestEqualSensitive(TEXT("/party sanitized body"), SendParty.Text, FString(TEXT("Rally at ford")));

		const FCalyxParsedChatCommand NoParty = CalyxSocial::ParseChatCommand(TEXT("/party hello"), ECalyxChatChannel::Say, TEXT(""));
		TestEqual(TEXT("/party without party fails"), NoParty.Kind, ECalyxChatParseKind::Error);
		TestEqual(TEXT("/party without party notice kind"), NoParty.NoticeKind, ECalyxSocialNoticeKind::PartyRequired);

		const FCalyxParsedChatCommand UnknownCmd = CalyxSocial::ParseChatCommand(TEXT("/whisper bob hi"), ECalyxChatChannel::Say, TEXT("Alpha"));
		TestEqual(TEXT("Unknown command fails"), UnknownCmd.Kind, ECalyxChatParseKind::Error);
		TestEqual(TEXT("Unknown command notice kind"), UnknownCmd.NoticeKind, ECalyxSocialNoticeKind::ValidationError);
	}

	// Routing eligibility: /say world vs /party nonempty case-insensitive isolation.
	TestTrue(TEXT("/say reaches online peer"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Say, TEXT(""), TEXT(""), false, false));
	TestFalse(TEXT("/say skips away peer"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Say, TEXT(""), TEXT(""), true, false));
	TestFalse(TEXT("/say skips inactive peer"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Say, TEXT(""), TEXT(""), false, true));

	TestTrue(TEXT("/party matches case-insensitively"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, TEXT("alpha"), TEXT("ALPHA"), false, false));
	TestFalse(TEXT("/party isolates different parties"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, TEXT("alpha"), TEXT("beta"), false, false));
	TestFalse(TEXT("/party never leaks across empty parties"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, TEXT(""), TEXT(""), false, false));
	TestFalse(TEXT("/party skips away teammate"), CalyxSocial::ShouldDeliverChatMessage(ECalyxChatChannel::Party, TEXT("alpha"), TEXT("alpha"), true, false));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSocialRateHistoryMuteRosterTest,
	"Calyx.Social.RateLimitHistoryMuteRoster",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSocialRateHistoryMuteRosterTest::RunTest(const FString& Parameters)
{
	// Sliding-window rate limiter: 5 messages per 4.0s.
	FCalyxSlidingWindowRateLimiter Limiter;
	for (int32 i = 0; i < CalyxSocial::ChatRateMaxMessages; ++i)
	{
		TestTrue(TEXT("Within burst limit"), Limiter.TryConsume(10.0 + i * 0.2, CalyxSocial::ChatRateMaxMessages, CalyxSocial::ChatRateWindowSeconds));
	}
	TestFalse(TEXT("6th message within 4s rejected"), Limiter.TryConsume(13.9, CalyxSocial::ChatRateMaxMessages, CalyxSocial::ChatRateWindowSeconds));
	TestTrue(TEXT("Recovers once oldest expires at t+4s"), Limiter.TryConsume(14.0, CalyxSocial::ChatRateMaxMessages, CalyxSocial::ChatRateWindowSeconds));

	// Local chat store: 60-line cap, dedupe, mute per guest ID, self unmutable.
	FCalyxClientChatStore Store;
	const FString SelfId = TEXT("g_self");
	const FString PeerId = TEXT("g_peer");

	for (int32 i = 1; i <= 75; ++i)
	{
		FCalyxChatMessage Msg;
		Msg.MessageId = i;
		Msg.SenderGuestId = (i % 2 == 0) ? PeerId : SelfId;
		Msg.SenderDisplayName = (i % 2 == 0) ? TEXT("Peer") : TEXT("Self");
		Msg.Channel = ECalyxChatChannel::Say;
		Msg.Text = FString::Printf(TEXT("Line %d"), i);
		Store.PushMessage(Msg);
	}
	// Duplicate positive MessageId ignored.
	{
		FCalyxChatMessage Dup;
		Dup.MessageId = 75;
		Dup.SenderGuestId = SelfId;
		Dup.Text = TEXT("Duplicate");
		Store.PushMessage(Dup);
	}

	const TArray<FCalyxChatMessage> AllVisible = Store.GetVisibleMessages(SelfId);
	TestEqual(TEXT("History bounded to 60"), AllVisible.Num(), CalyxSocial::MaxChatHistory);
	TestEqual(TEXT("Oldest kept is ID 16"), AllVisible[0].MessageId, 16);
	TestEqual(TEXT("Newest kept is ID 75"), AllVisible.Last().MessageId, 75);

	TestFalse(TEXT("Cannot mute self"), Store.ToggleMuted(SelfId, SelfId));
	TestFalse(TEXT("Self never muted"), Store.IsMuted(SelfId, SelfId));
	TestTrue(TEXT("Mute peer succeeds"), Store.ToggleMuted(PeerId, SelfId));
	TestTrue(TEXT("Peer is muted"), Store.IsMuted(PeerId, SelfId));

	const TArray<FCalyxChatMessage> Filtered = Store.GetVisibleMessages(SelfId);
	TestEqual(TEXT("Muted peer lines hidden"), Filtered.Num(), 30);
	for (const FCalyxChatMessage& Msg : Filtered)
	{
		TestNotEqual(TEXT("No muted peer line visible"), Msg.SenderGuestId, PeerId);
	}
	TestFalse(TEXT("Unmute peer succeeds"), Store.ToggleMuted(PeerId, SelfId));
	TestEqual(TEXT("Unmuted lines restored"), Store.GetVisibleMessages(SelfId).Num(), CalyxSocial::MaxChatHistory);

	// Notice history capped at MaxNoticeHistory.
	for (int32 i = 1; i <= CalyxSocial::MaxNoticeHistory + 5; ++i)
	{
		FCalyxSocialNotice Notice;
		Notice.NoticeId = i;
		Notice.Kind = ECalyxSocialNoticeKind::Info;
		Notice.Message = FString::Printf(TEXT("Notice %d"), i);
		Store.PushNotice(Notice);
	}
	TestEqual(TEXT("Notices bounded"), Store.GetNotices().Num(), CalyxSocial::MaxNoticeHistory);
	TestEqual(TEXT("Oldest kept notice is 6"), Store.GetNotices()[0].NoticeId, 6);

	// Roster deterministic sorting: self first -> online before away -> case-insensitive name -> GuestId.
	TArray<FCalyxRosterEntry> Roster;
	Roster.Add({ TEXT("g_3"), TEXT("Zara"), TEXT(""), false, false, false, false });
	Roster.Add({ TEXT("g_2"), TEXT("alice"), TEXT(""), true, false, false, false });
	Roster.Add({ TEXT("g_1"), TEXT("Bob"), TEXT(""), false, false, false, false });
	Roster.Add({ TEXT("g_0"), TEXT("Wren"), TEXT(""), false, true, false, false });
	CalyxSocial::SortRosterEntries(Roster);

	TestEqualSensitive(TEXT("Self sorted first"), Roster[0].GuestId, FString(TEXT("g_0")));
	TestEqualSensitive(TEXT("Online Bob before Zara"), Roster[1].GuestId, FString(TEXT("g_1")));
	TestEqualSensitive(TEXT("Online Zara before away alice"), Roster[2].GuestId, FString(TEXT("g_3")));
	TestEqualSensitive(TEXT("Away alice sorted last"), Roster[3].GuestId, FString(TEXT("g_2")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
