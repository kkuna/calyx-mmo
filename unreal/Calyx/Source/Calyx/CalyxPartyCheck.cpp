#include "CalyxPartyCheck.h"

#if !UE_BUILD_SHIPPING

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxGuestSession.h"
#include "HuntClientGroup.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace CalyxPartyCheck
{
namespace
{
	constexpr double StartupTimeoutSeconds = 50.0;
	constexpr double ActiveTimeoutSeconds = 70.0;
	constexpr double ChatPaceWindowSeconds = 4.25;
	constexpr int32 ChatPaceMaxInWindow = 4;

	constexpr const TCHAR* Role1Name = TEXT("Sunreach Lead");
	constexpr const TCHAR* Role2Name = TEXT("Maren Vale");
	constexpr const TCHAR* Role3Name = TEXT("Kaelen Drift");

	enum class EStage : uint8
	{
		WaitProfiles = 0,

		// Stage 1: /invite <name with space> -> /decline (notifications to both, no leak to Role 3)
		R1_SendFirstInvite,
		R1_WaitDecline,
		R2_WaitFirstInviteAndDecline,
		R2_WaitDeclineApplied,
		R3_WaitInvitedPartyFormed,

		// Stage 2: case-insensitive /invite + repeated-invite notice + /accept
		R1_SendSecondAndRepeatInvite,
		R1_WaitRepeatNoticeAndSignalAccept,
		R2_WaitSignalAndAccept,
		R2_WaitJoinedTwoParty,

		// Stage 3: Role 3 copies exact invited PartyLabel via manual open tag; bidirectional /party isolation
		R3_ApplySameLabelOpenTag,
		R3_WaitSameLabelOpenTagAndSendLeak,
		R1_WaitOutsiderTagAndChat,
		R2_WaitOutsiderTagAndChat,
		R1_WaitChatIsolation,
		R2_WaitChatIsolation,
		R3_WaitChatIsolation,

		// Stage 4: Role 2 brief disconnect & 12s reconnect while in invited party
		R2_StartReconnectDrop,
		R2_WaitStandaloneReconnect,
		R2_WaitReconnectedInParty,
		R1_WaitRole2AwayAndReturn,
		R3_WaitReconnectDone,

		// Stage 5A: Non-founder Role 2 invites Role 3 via ServerInvitePlayerByGuestId -> 3-person party
		R2_InviteRole3ById,
		R2_WaitThreeParty,
		R3_WaitInviteFromRole2AndAccept,
		R3_WaitThreePartyAndChat,
		R1_WaitThreePartyAndLeave,

		// Stage 5B: Founder Role 1 /leave -> Role 2 & Role 3 stay together, Role 1 excluded from /party
		R1_WaitLeftPartyAndRejectPartyChat,
		R2_WaitRole1LeftAndChat,
		R3_WaitAfterRole1LeftChat,

		// Stage 5C: Role 2 /leave -> 2-person party disbands cleanly, Role 3 not stranded
		R2_WaitSignalAndLeave,
		R2_WaitFinalLeft,
		R3_WaitDisbandedAndBroadcastDone,

		WaitFinish,
		Done,
	};

	struct FPartyCheckRunner
	{
		int32 Role = 0;
		bool bInitialized = false;
		EStage Stage = EStage::WaitProfiles;

		double ProcessStarted = 0.0;
		double ActiveStarted = 0.0;
		double StageEntered = 0.0;
		double SettleAt = 0.0;

		bool bProfileRequested = false;
		bool bSecondInviteSent = false;
		bool bRepeatInviteSent = false;
		bool bSawRole2Away = false;
		bool bDoneChatSent = false;

		FString Role1Id;
		FString Role2Id;
		FString Role3Id;
		FString InvitedPartyLabelObserved;

		FGuid PreDropHandle;
		FString ReconnectAddress;
		double AwayAt = 0.0;
		double StandaloneEnteredAt = 0.0;

		TSet<FString> SentTokens;
		TArray<double> ChatSentTimestamps;

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StageEntered = Now;
			SettleAt = 0.0;
		}

		void Finish(bool bPassed, const FString& Detail)
		{
			if (Stage == EStage::Done)
			{
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("PARTYCHECK %s role=%d stage=%d %s"),
				bPassed ? TEXT("PASS") : TEXT("FAIL"), Role, static_cast<int32>(Stage), *Detail);
			Stage = EStage::Done;
			bPassedCheck = bPassed;
		}

		bool bPassedCheck = false;
		bool IsCheckComplete() const
		{
			return Stage == EStage::Done;
		}

		bool CanPaceChat(double Now)
		{
			const double Cutoff = Now - ChatPaceWindowSeconds;
			int32 Drop = 0;
			while (Drop < ChatSentTimestamps.Num() && ChatSentTimestamps[Drop] <= Cutoff)
			{
				++Drop;
			}
			if (Drop > 0)
			{
				ChatSentTimestamps.RemoveAt(0, Drop, EAllowShrinking::No);
			}
			return ChatSentTimestamps.Num() < ChatPaceMaxInWindow;
		}

		bool SendChatTokenOnce(ACalyxPlayerState& State, const TCHAR* Prefix, const TCHAR* Token, double Now, ECalyxChatChannel* OutResultChannel = nullptr)
		{
			const FString Key = FString::Printf(TEXT("%s:%s"), Prefix, Token);
			if (SentTokens.Contains(Key))
			{
				return true;
			}
			if (!CanPaceChat(Now))
			{
				return false;
			}
			ECalyxChatChannel Channel = ECalyxChatChannel::Say;
			const FString Command = FString::Printf(TEXT("%s %s"), Prefix, Token);
			if (!State.SubmitChatInput(Command, ECalyxChatChannel::Say, Channel))
			{
				Finish(false, FString::Printf(TEXT("SubmitChatInput rejected '%s'"), *Command));
				return false;
			}
			if (OutResultChannel)
			{
				*OutResultChannel = Channel;
			}
			SentTokens.Add(Key);
			ChatSentTimestamps.Add(Now);
			return true;
		}

		static bool HasChat(const ACalyxPlayerState& State, const TCHAR* Token)
		{
			const TArray<FCalyxChatMessage> History = State.GetVisibleChatHistory();
			return History.ContainsByPredicate([Token](const FCalyxChatMessage& Msg)
			{
				return Msg.Text == Token;
			});
		}

		static int32 CountNoticesContaining(const ACalyxPlayerState& State, const TCHAR* Substring)
		{
			int32 Count = 0;
			for (const FCalyxSocialNotice& Notice : State.GetNotices())
			{
				if (Notice.Message.Contains(Substring, ESearchCase::IgnoreCase))
				{
					++Count;
				}
			}
			return Count;
		}

		static const FCalyxRosterEntry* FindRosterById(const TArray<FCalyxRosterEntry>& Roster, const FString& GuestId)
		{
			return Roster.FindByPredicate([&GuestId](const FCalyxRosterEntry& Entry)
			{
				return Entry.GuestId == GuestId;
			});
		}

		static FString ResolveServerAddress(const UWorld* World)
		{
			if (World)
			{
				if (const UNetDriver* Driver = World->GetNetDriver())
				{
					if (const UNetConnection* Conn = Driver->ServerConnection.Get())
					{
						if (!Conn->URL.Host.IsEmpty() && Conn->URL.Port > 0)
						{
							return FString::Printf(TEXT("%s:%d"), *Conn->URL.Host, Conn->URL.Port);
						}
					}
				}
				if (!World->URL.Host.IsEmpty() && World->URL.Port > 0)
				{
					return FString::Printf(TEXT("%s:%d"), *World->URL.Host, World->URL.Port);
				}
			}
			return UCalyxGuestSession::LocalServer();
		}

		bool CheckForbiddenLeaks(const ACalyxPlayerState& State)
		{
			if (Role == 3)
			{
				if (HasChat(State, TEXT("p_secret_r1"))
					|| HasChat(State, TEXT("p_secret_r2"))
					|| HasChat(State, TEXT("p_post_reconnect")))
				{
					Finish(false, TEXT("invited party chat leaked to outsider sharing same PartyLabel"));
					return false;
				}
				if (Stage < EStage::R3_WaitReconnectDone && State.HasPendingPartyInvite())
				{
					Finish(false, TEXT("private pending invite leaked to uninvited third client"));
					return false;
				}
			}
			else
			{
				if (HasChat(State, TEXT("p_outsider_leak")))
				{
					Finish(false, TEXT("same-label manual open tag injected /party chat into invited party"));
					return false;
				}
			}

			if (Role == 1 && HasChat(State, TEXT("p_after_r1_left")))
			{
				Finish(false, TEXT("former member still received /party chat after /leave"));
				return false;
			}
			return true;
		}

		void Tick(ACalyxController& PC)
		{
			if (Stage == EStage::Done)
			{
				return;
			}

			const double Now = FPlatformTime::Seconds();
			if (!bInitialized)
			{
				bInitialized = true;
				ProcessStarted = Now;
				StageEntered = Now;
			}

			if (ActiveStarted <= 0.0)
			{
				if (Now - ProcessStarted > StartupTimeoutSeconds)
				{
					Finish(false, FString::Printf(TEXT("timed out waiting %.0fs for 3-client profile sync"), StartupTimeoutSeconds));
					return;
				}
			}
			else if (Now - ActiveStarted > ActiveTimeoutSeconds)
			{
				Finish(false, FString::Printf(TEXT("timed out after %.1fs in stage=%d"), Now - ActiveStarted, static_cast<int32>(Stage)));
				return;
			}

			UCalyxGuestSession* Session = PC.GetGameInstance<UCalyxGuestSession>();
			if (!Session)
			{
				return;
			}

			// Stage 4 reconnect handling for Role 2 while traveling through NM_Standalone.
			if (Role == 2 && Stage == EStage::R2_WaitStandaloneReconnect)
			{
				if (PC.GetNetMode() == NM_Standalone)
				{
					if (StandaloneEnteredAt <= 0.0)
					{
						StandaloneEnteredAt = Now;
					}
					if (Now - AwayAt >= 1.5 && Now - StandaloneEnteredAt >= 0.35)
					{
						EnterStage(EStage::R2_WaitReconnectedInParty, Now);
						PC.ClientTravel(ReconnectAddress, TRAVEL_Absolute);
					}
				}
				else if (Now - StageEntered > 10.0)
				{
					Finish(false, TEXT("OpenLevel did not reach NM_Standalone for deliberate reconnect"));
				}
				return;
			}

			if (PC.GetNetMode() != NM_Client || !Session->Handle().IsValid())
			{
				return;
			}

			ACalyxPlayerState* State = PC.GetPlayerState<ACalyxPlayerState>();
			const ACalyxCharacter* Self = Cast<ACalyxCharacter>(PC.GetPawn());
			if (!State || !Self || State->GetGuestId().IsEmpty() || !Self->IsLocallyControlled())
			{
				return;
			}

			if (!CheckForbiddenLeaks(*State))
			{
				return;
			}

			const TArray<FCalyxRosterEntry> Roster = State->GetRoster();
			const double StageElapsed = Now - StageEntered;

			// =========================================================================
			// STAGE 0: Register 3 distinct display names (including spaces) and sync
			// =========================================================================
			if (Stage == EStage::WaitProfiles)
			{
				if (!bProfileRequested)
				{
					bProfileRequested = true;
					const TCHAR* DesiredName = (Role == 1) ? Role1Name : (Role == 2 ? Role2Name : Role3Name);
					State->ServerRequestGuestProfile(DesiredName, TEXT(""));
					return;
				}

				FString Found1, Found2, Found3;
				for (const FCalyxRosterEntry& Entry : Roster)
				{
					if (Entry.bAway)
					{
						continue;
					}
					if (Entry.DisplayName == Role1Name) Found1 = Entry.GuestId;
					else if (Entry.DisplayName == Role2Name) Found2 = Entry.GuestId;
					else if (Entry.DisplayName == Role3Name) Found3 = Entry.GuestId;
				}

				if (Roster.Num() != 3 || Found1.IsEmpty() || Found2.IsEmpty() || Found3.IsEmpty())
				{
					return;
				}

				if (State->IsInParty() || State->IsInInvitedParty() || State->HasPendingPartyInvite())
				{
					Finish(false, TEXT("unexpected party or pending invite state at start"));
					return;
				}

				Role1Id = Found1;
				Role2Id = Found2;
				Role3Id = Found3;
				ActiveStarted = Now;

				if (Role == 1) EnterStage(EStage::R1_SendFirstInvite, Now);
				else if (Role == 2) EnterStage(EStage::R2_WaitFirstInviteAndDecline, Now);
				else EnterStage(EStage::R3_WaitInvitedPartyFormed, Now);
				return;
			}

			// =========================================================================
			// ROLE 1 ("Sunreach Lead")
			// =========================================================================
			if (Role == 1)
			{
				switch (Stage)
				{
				case EStage::R1_SendFirstInvite:
				{
					ECalyxChatChannel Channel = ECalyxChatChannel::Say;
					if (!State->SubmitChatInput(TEXT("/invite Maren Vale"), ECalyxChatChannel::Say, Channel))
					{
						Finish(false, TEXT("/invite Maren Vale failed client SubmitChatInput"));
						return;
					}
					EnterStage(EStage::R1_WaitDecline, Now);
					return;
				}

				case EStage::R1_WaitDecline:
				{
					if (CountNoticesContaining(*State, TEXT("Invited Maren Vale")) >= 1
						&& CountNoticesContaining(*State, TEXT("declined your party invite")) >= 1
						&& HasChat(*State, TEXT("p_declined")))
					{
						if (State->IsInParty() || State->IsInInvitedParty())
						{
							Finish(false, TEXT("inviter entered party despite target decline"));
							return;
						}
						EnterStage(EStage::R1_SendSecondAndRepeatInvite, Now);
					}
					return;
				}

				case EStage::R1_SendSecondAndRepeatInvite:
				{
					if (!bSecondInviteSent)
					{
						// Case-insensitive exact display name with space.
						ECalyxChatChannel Channel = ECalyxChatChannel::Say;
						if (!State->SubmitChatInput(TEXT("/invite maren vale"), ECalyxChatChannel::Say, Channel))
						{
							Finish(false, TEXT("/invite maren vale failed client SubmitChatInput"));
							return;
						}
						bSecondInviteSent = true;
						return;
					}

					// Wait for second invite confirmation notice, then verify repeated-invite guard live.
					if (CountNoticesContaining(*State, TEXT("Invited Maren Vale")) >= 2 && !bRepeatInviteSent)
					{
						ECalyxChatChannel Channel = ECalyxChatChannel::Say;
						if (!State->SubmitChatInput(TEXT("/invite Maren Vale"), ECalyxChatChannel::Say, Channel))
						{
							Finish(false, TEXT("repeated /invite failed client SubmitChatInput"));
							return;
						}
						bRepeatInviteSent = true;
						EnterStage(EStage::R1_WaitRepeatNoticeAndSignalAccept, Now);
					}
					return;
				}

				case EStage::R1_WaitRepeatNoticeAndSignalAccept:
				{
					if (CountNoticesContaining(*State, TEXT("already pending")) >= 1)
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_accept_now"), Now))
						{
							EnterStage(EStage::R1_WaitOutsiderTagAndChat, Now);
						}
					}
					return;
				}

				case EStage::R1_WaitOutsiderTagAndChat:
				{
					if (!HasChat(*State, TEXT("p_outsider_tagged")))
					{
						return;
					}

					const FCalyxRosterEntry* R2Row = FindRosterById(Roster, Role2Id);
					const FCalyxRosterEntry* R3Row = FindRosterById(Roster, Role3Id);
					if (!State->IsInInvitedParty()
						|| State->GetPartyLabel().IsEmpty()
						|| !State->IsInSamePartyWithGuest(Role2Id)
						|| State->IsInSamePartyWithGuest(Role3Id)
						|| State->GetPartyMemberGuestIds().Num() != 2
						|| State->GetPartyMemberStates().Num() != 2
						|| !R2Row || !R2Row->bSameParty || !R2Row->bInInvitedParty
						|| !R3Row || R3Row->bSameParty || R3Row->bInInvitedParty
						|| !R3Row->PartyLabel.Equals(State->GetPartyLabel(), ESearchCase::IgnoreCase))
					{
						if (SettleAt <= 0.0)
						{
							SettleAt = Now + 10.0;
						}
						else if (Now >= SettleAt)
						{
							Finish(false, TEXT("Role 1 party membership or outsider isolation mismatch before /party chat"));
						}
						return;
					}

					ECalyxChatChannel OutChannel = ECalyxChatChannel::Say;
					if (SendChatTokenOnce(*State, TEXT("/party"), TEXT("p_secret_r1"), Now, &OutChannel))
					{
						if (OutChannel != ECalyxChatChannel::Party)
						{
							Finish(false, TEXT("/party command did not switch active channel to Party"));
							return;
						}
						EnterStage(EStage::R1_WaitChatIsolation, Now);
					}
					return;
				}

				case EStage::R1_WaitChatIsolation:
				{
					if (HasChat(*State, TEXT("p_secret_r1"))
						&& HasChat(*State, TEXT("p_secret_r2"))
						&& HasChat(*State, TEXT("p_chat_barrier")))
					{
						if (SettleAt <= 0.0)
						{
							SettleAt = Now + 0.5;
							return;
						}
						if (Now >= SettleAt && SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_r1_chat_ok"), Now))
						{
							EnterStage(EStage::R1_WaitRole2AwayAndReturn, Now);
						}
					}
					return;
				}

				case EStage::R1_WaitRole2AwayAndReturn:
				{
					// Invited party must remain intact across teammate's 12s reconnect hold.
					if (!State->IsInInvitedParty())
					{
						Finish(false, TEXT("invited party disbanded while teammate was within 12s reconnect hold"));
						return;
					}
					if (const FCalyxRosterEntry* R2Row = FindRosterById(Roster, Role2Id))
					{
						if (R2Row->bAway)
						{
							bSawRole2Away = true;
						}
						if (bSawRole2Away
							&& !R2Row->bAway
							&& R2Row->bSameParty
							&& State->IsInSamePartyWithGuest(Role2Id)
							&& HasChat(*State, TEXT("p_post_reconnect")))
						{
							if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_reconnect_ok"), Now))
							{
								EnterStage(EStage::R1_WaitThreePartyAndLeave, Now);
							}
						}
					}
					return;
				}

				case EStage::R1_WaitThreePartyAndLeave:
				{
					if (HasChat(*State, TEXT("p_three_party"))
						&& HasChat(*State, TEXT("p_r1_leave_now"))
						&& State->IsInInvitedParty()
						&& State->GetPartyMemberGuestIds().Num() == 3
						&& State->IsInSamePartyWithGuest(Role2Id)
						&& State->IsInSamePartyWithGuest(Role3Id))
					{
						ECalyxChatChannel OutChannel = ECalyxChatChannel::Party;
						if (!State->SubmitChatInput(TEXT("/leave"), ECalyxChatChannel::Party, OutChannel))
						{
							Finish(false, TEXT("/leave failed client SubmitChatInput"));
							return;
						}
						if (OutChannel != ECalyxChatChannel::Say)
						{
							Finish(false, TEXT("/leave did not reset active channel from Party to Say"));
							return;
						}
						EnterStage(EStage::R1_WaitLeftPartyAndRejectPartyChat, Now);
					}
					return;
				}

				case EStage::R1_WaitLeftPartyAndRejectPartyChat:
				{
					if (!State->IsInParty()
						&& !State->IsInInvitedParty()
						&& State->GetPartyLabel().IsEmpty()
						&& State->GetPartyMemberGuestIds().IsEmpty()
						&& CountNoticesContaining(*State, TEXT("You left the party")) >= 1)
					{
						// Verify /party is now cleanly blocked locally after leaving.
						ECalyxChatChannel OutChannel = ECalyxChatChannel::Say;
						if (State->SubmitChatInput(TEXT("/party p_should_not_send"), ECalyxChatChannel::Say, OutChannel))
						{
							Finish(false, TEXT("/party unexpectedly succeeded after /leave"));
							return;
						}
						EnterStage(EStage::WaitFinish, Now);
					}
					return;
				}

				case EStage::WaitFinish:
				{
					if (HasChat(*State, TEXT("p_all_done")))
					{
						if (SettleAt <= 0.0)
						{
							SettleAt = Now + 0.25;
							return;
						}
						if (Now >= SettleAt)
						{
							Finish(true, TEXT("invite_with_space+decline+repeat_guard+party_chat+no_label_bypass+reconnect_hold+founder_leave"));
						}
					}
					return;
				}

				default:
					return;
				}
			}

			// =========================================================================
			// ROLE 2 ("Maren Vale")
			// =========================================================================
			if (Role == 2)
			{
				switch (Stage)
				{
				case EStage::R2_WaitFirstInviteAndDecline:
				{
					if (!State->HasPendingPartyInvite())
					{
						return;
					}
					if (State->GetPendingInviteSenderGuestId() != Role1Id
						|| State->GetPendingInviteSenderDisplayName() != Role1Name
						|| State->GetPendingInviteRemainingSeconds() <= 0.0
						|| CountNoticesContaining(*State, TEXT("Sunreach Lead invited you")) < 1)
					{
						if (StageElapsed > 8.0)
						{
							Finish(false, FString::Printf(TEXT("pending invite metadata mismatch sender=%s/%s rem=%.1f"),
								*State->GetPendingInviteSenderGuestId(), *State->GetPendingInviteSenderDisplayName(),
								State->GetPendingInviteRemainingSeconds()));
						}
						return;
					}

					ECalyxChatChannel OutChannel = ECalyxChatChannel::Say;
					if (!State->SubmitChatInput(TEXT("/decline"), ECalyxChatChannel::Say, OutChannel))
					{
						Finish(false, TEXT("/decline failed client SubmitChatInput"));
						return;
					}
					EnterStage(EStage::R2_WaitDeclineApplied, Now);
					return;
				}

				case EStage::R2_WaitDeclineApplied:
				{
					if (!State->HasPendingPartyInvite()
						&& !State->IsInParty()
						&& !State->IsInInvitedParty()
						&& CountNoticesContaining(*State, TEXT("Declined party invite")) >= 1)
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_declined"), Now))
						{
							EnterStage(EStage::R2_WaitSignalAndAccept, Now);
						}
					}
					return;
				}

				case EStage::R2_WaitSignalAndAccept:
				{
					if (HasChat(*State, TEXT("p_accept_now"))
						&& State->HasPendingPartyInvite()
						&& State->GetPendingInviteSenderGuestId() == Role1Id)
					{
						ECalyxChatChannel OutChannel = ECalyxChatChannel::Say;
						if (!State->SubmitChatInput(TEXT("/accept"), ECalyxChatChannel::Say, OutChannel))
						{
							Finish(false, TEXT("/accept failed client SubmitChatInput"));
							return;
						}
						EnterStage(EStage::R2_WaitJoinedTwoParty, Now);
					}
					return;
				}

				case EStage::R2_WaitJoinedTwoParty:
				{
					const FCalyxRosterEntry* R1Row = FindRosterById(Roster, Role1Id);
					const FCalyxRosterEntry* R3Row = FindRosterById(Roster, Role3Id);
					if (State->IsInInvitedParty()
						&& State->IsInParty()
						&& !State->HasPendingPartyInvite()
						&& !State->GetPartyLabel().IsEmpty()
						&& State->IsInSamePartyWithGuest(Role1Id)
						&& !State->IsInSamePartyWithGuest(Role3Id)
						&& State->GetPartyMemberGuestIds().Num() == 2
						&& State->GetPartyMemberStates().Num() == 2
						&& R1Row && R1Row->bSameParty
						&& R3Row && !R3Row->bSameParty)
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_joined"), Now))
						{
							EnterStage(EStage::R2_WaitOutsiderTagAndChat, Now);
						}
					}
					return;
				}

				case EStage::R2_WaitOutsiderTagAndChat:
				{
					if (!HasChat(*State, TEXT("p_outsider_tagged")))
					{
						return;
					}
					if (State->IsInSamePartyWithGuest(Role3Id))
					{
						Finish(false, TEXT("same-label open tag matched invited party on Role 2"));
						return;
					}
					if (SendChatTokenOnce(*State, TEXT("/party"), TEXT("p_secret_r2"), Now))
					{
						EnterStage(EStage::R2_WaitChatIsolation, Now);
					}
					return;
				}

				case EStage::R2_WaitChatIsolation:
				{
					if (HasChat(*State, TEXT("p_secret_r1"))
						&& HasChat(*State, TEXT("p_secret_r2"))
						&& HasChat(*State, TEXT("p_chat_barrier")))
					{
						if (SettleAt <= 0.0)
						{
							SettleAt = Now + 0.5;
							return;
						}
						if (Now >= SettleAt && SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_r2_chat_ok"), Now))
						{
							EnterStage(EStage::R2_StartReconnectDrop, Now);
						}
					}
					return;
				}

				case EStage::R2_StartReconnectDrop:
				{
					if (!HasChat(*State, TEXT("p_r3_isolated_ok")))
					{
						return;
					}
					PreDropHandle = Session->Handle();
					ReconnectAddress = ResolveServerAddress(PC.GetWorld());
					AwayAt = Now;
					StandaloneEnteredAt = 0.0;
					Session->Remember(State);
					EnterStage(EStage::R2_WaitStandaloneReconnect, Now);
					UGameplayStatics::OpenLevel(&PC, FName(TEXT("/Game/Calyx/Clearing")), true);
					return;
				}

				case EStage::R2_WaitReconnectedInParty:
				{
					if (Session->Handle() == PreDropHandle)
					{
						return;
					}
					if (State->GetGuestId() != Role2Id)
					{
						if (StageElapsed > 4.0)
						{
							Finish(false, FString::Printf(TEXT("GuestId changed across reconnect (%s vs %s)"),
								*State->GetGuestId(), *Role2Id));
						}
						return;
					}
					if (!State->IsInInvitedParty()
						|| !State->IsInSamePartyWithGuest(Role1Id)
						|| State->IsInSamePartyWithGuest(Role3Id)
						|| State->GetPartyMemberGuestIds().Num() != 2)
					{
						if (StageElapsed > 10.0)
						{
							Finish(false, TEXT("invited party state not restored after 12s reconnect"));
						}
						return;
					}
					if (SendChatTokenOnce(*State, TEXT("/party"), TEXT("p_post_reconnect"), Now))
					{
						EnterStage(EStage::R2_InviteRole3ById, Now);
					}
					return;
				}

				case EStage::R2_InviteRole3ById:
				{
					if (!HasChat(*State, TEXT("p_reconnect_ok")))
					{
						return;
					}
					// Exercise the roster UI's direct GuestId invite RPC from a non-founder member.
					State->ServerInvitePlayerByGuestId(Role3Id);
					EnterStage(EStage::R2_WaitThreeParty, Now);
					return;
				}

				case EStage::R2_WaitThreeParty:
				{
					if (State->IsInInvitedParty()
						&& State->GetPartyMemberGuestIds().Num() == 3
						&& State->IsInSamePartyWithGuest(Role1Id)
						&& State->IsInSamePartyWithGuest(Role3Id)
						&& HasChat(*State, TEXT("p_three_party")))
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_r1_leave_now"), Now))
						{
							EnterStage(EStage::R2_WaitRole1LeftAndChat, Now);
						}
					}
					return;
				}

				case EStage::R2_WaitRole1LeftAndChat:
				{
					if (State->IsInInvitedParty()
						&& State->GetPartyMemberGuestIds().Num() == 2
						&& !State->IsInSamePartyWithGuest(Role1Id)
						&& State->IsInSamePartyWithGuest(Role3Id)
						&& CountNoticesContaining(*State, TEXT("Sunreach Lead left the party")) >= 1)
					{
						if (SendChatTokenOnce(*State, TEXT("/party"), TEXT("p_after_r1_left"), Now))
						{
							EnterStage(EStage::R2_WaitSignalAndLeave, Now);
						}
					}
					return;
				}

				case EStage::R2_WaitSignalAndLeave:
				{
					if (!HasChat(*State, TEXT("p_r2_leave_now")))
					{
						return;
					}
					ECalyxChatChannel OutChannel = ECalyxChatChannel::Party;
					if (!State->SubmitChatInput(TEXT("/leave"), ECalyxChatChannel::Party, OutChannel))
					{
						Finish(false, TEXT("Role 2 /leave failed client SubmitChatInput"));
						return;
					}
					EnterStage(EStage::R2_WaitFinalLeft, Now);
					return;
				}

				case EStage::R2_WaitFinalLeft:
				{
					if (!State->IsInParty()
						&& !State->IsInInvitedParty()
						&& State->GetPartyLabel().IsEmpty()
						&& State->GetPartyMemberGuestIds().IsEmpty()
						&& CountNoticesContaining(*State, TEXT("You left the party")) >= 1)
					{
						EnterStage(EStage::WaitFinish, Now);
					}
					return;
				}

				case EStage::WaitFinish:
				{
					if (HasChat(*State, TEXT("p_all_done")))
					{
						if (SettleAt <= 0.0)
						{
							SettleAt = Now + 0.25;
							return;
						}
						if (Now >= SettleAt)
						{
							Finish(true, TEXT("decline+accept+party_chat+reconnect+nonfounder_invite_by_id+leave_disband"));
						}
					}
					return;
				}

				default:
					return;
				}
			}

			// =========================================================================
			// ROLE 3 ("Kaelen Drift")
			// =========================================================================
			if (Role == 3)
			{
				switch (Stage)
				{
				case EStage::R3_WaitInvitedPartyFormed:
				{
					if (!HasChat(*State, TEXT("p_joined")))
					{
						return;
					}
					const FCalyxRosterEntry* R1Row = FindRosterById(Roster, Role1Id);
					if (R1Row && R1Row->bInInvitedParty && !R1Row->PartyLabel.IsEmpty())
					{
						InvitedPartyLabelObserved = R1Row->PartyLabel;
						EnterStage(EStage::R3_ApplySameLabelOpenTag, Now);
					}
					return;
				}

				case EStage::R3_ApplySameLabelOpenTag:
				{
					// Attempt to bypass the invited party by manually setting its exact PartyLabel as an open tag.
					State->ServerRequestGuestProfile(TEXT(""), InvitedPartyLabelObserved);
					EnterStage(EStage::R3_WaitSameLabelOpenTagAndSendLeak, Now);
					return;
				}

				case EStage::R3_WaitSameLabelOpenTagAndSendLeak:
				{
					if (!State->GetPartyLabel().Equals(InvitedPartyLabelObserved, ESearchCase::CaseSensitive))
					{
						return;
					}
					const FCalyxRosterEntry* R1Row = FindRosterById(Roster, Role1Id);
					const FCalyxRosterEntry* R2Row = FindRosterById(Roster, Role2Id);
					if (State->IsInInvitedParty()
						|| State->IsInSamePartyWithGuest(Role1Id)
						|| State->IsInSamePartyWithGuest(Role2Id)
						|| (R1Row && R1Row->bSameParty)
						|| (R2Row && R2Row->bSameParty))
					{
						Finish(false, TEXT("manual open tag bypassed invited party membership"));
						return;
					}

					if (!SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_outsider_tagged"), Now))
					{
						return;
					}
					if (!SendChatTokenOnce(*State, TEXT("/party"), TEXT("p_outsider_leak"), Now))
					{
						return;
					}
					if (HasChat(*State, TEXT("p_outsider_leak")))
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_chat_barrier"), Now))
						{
							EnterStage(EStage::R3_WaitChatIsolation, Now);
						}
					}
					return;
				}

				case EStage::R3_WaitChatIsolation:
				{
					if (HasChat(*State, TEXT("p_r1_chat_ok")) && HasChat(*State, TEXT("p_r2_chat_ok")))
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_r3_isolated_ok"), Now))
						{
							EnterStage(EStage::R3_WaitReconnectDone, Now);
						}
					}
					return;
				}

				case EStage::R3_WaitReconnectDone:
				{
					if (HasChat(*State, TEXT("p_reconnect_ok")))
					{
						EnterStage(EStage::R3_WaitInviteFromRole2AndAccept, Now);
					}
					return;
				}

				case EStage::R3_WaitInviteFromRole2AndAccept:
				{
					if (!State->HasPendingPartyInvite())
					{
						return;
					}
					if (State->GetPendingInviteSenderGuestId() != Role2Id
						|| State->GetPendingInviteSenderDisplayName() != Role2Name)
					{
						Finish(false, TEXT("Role 3 invite sender mismatch from non-founder Role 2"));
						return;
					}
					// While pending, Role 3's manual open tag should remain untouched until accepted.
					if (State->IsInInvitedParty() || !State->GetPartyLabel().Equals(InvitedPartyLabelObserved, ESearchCase::CaseSensitive))
					{
						Finish(false, TEXT("pending invite corrupted outsider open tag before /accept"));
						return;
					}

					ECalyxChatChannel OutChannel = ECalyxChatChannel::Say;
					if (!State->SubmitChatInput(TEXT("/accept"), ECalyxChatChannel::Say, OutChannel))
					{
						Finish(false, TEXT("Role 3 /accept failed client SubmitChatInput"));
						return;
					}
					EnterStage(EStage::R3_WaitThreePartyAndChat, Now);
					return;
				}

				case EStage::R3_WaitThreePartyAndChat:
				{
					if (State->IsInInvitedParty()
						&& !State->HasPendingPartyInvite()
						&& State->GetPartyMemberGuestIds().Num() == 3
						&& State->IsInSamePartyWithGuest(Role1Id)
						&& State->IsInSamePartyWithGuest(Role2Id))
					{
						if (SendChatTokenOnce(*State, TEXT("/party"), TEXT("p_three_party"), Now))
						{
							EnterStage(EStage::R3_WaitAfterRole1LeftChat, Now);
						}
					}
					return;
				}

				case EStage::R3_WaitAfterRole1LeftChat:
				{
					if (State->IsInInvitedParty()
						&& State->GetPartyMemberGuestIds().Num() == 2
						&& !State->IsInSamePartyWithGuest(Role1Id)
						&& State->IsInSamePartyWithGuest(Role2Id)
						&& HasChat(*State, TEXT("p_after_r1_left")))
					{
						if (SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_r2_leave_now"), Now))
						{
							EnterStage(EStage::R3_WaitDisbandedAndBroadcastDone, Now);
						}
					}
					return;
				}

				case EStage::R3_WaitDisbandedAndBroadcastDone:
				{
					if (!State->IsInParty()
						&& !State->IsInInvitedParty()
						&& State->GetPartyLabel().IsEmpty()
						&& State->GetPartyMemberGuestIds().IsEmpty()
						&& CountNoticesContaining(*State, TEXT("disbanded")) >= 1)
					{
						if (!bDoneChatSent && SendChatTokenOnce(*State, TEXT("/say"), TEXT("p_all_done"), Now))
						{
							bDoneChatSent = true;
							EnterStage(EStage::WaitFinish, Now);
						}
					}
					return;
				}

				case EStage::WaitFinish:
				{
					if (HasChat(*State, TEXT("p_all_done")))
					{
						if (SettleAt <= 0.0)
						{
							SettleAt = Now + 0.35;
							return;
						}
						if (Now >= SettleAt)
						{
							Finish(true, TEXT("zero_invite_leak+no_same_label_bypass+join_3p+survive_founder_leave+clean_disband"));
						}
					}
					return;
				}

				default:
					return;
				}
			}
		}
	};

	int32 ResolvePartyCheckRole()
	{
		static bool bParsed = false;
		static int32 CachedRole = 0;
		if (!bParsed)
		{
			bParsed = true;
			int32 Parsed = 0;
			if (FParse::Value(FCommandLine::Get(), TEXT("CalyxPartyCheck="), Parsed) && Parsed >= 1 && Parsed <= 3)
			{
				CachedRole = Parsed;
			}
		}
		return CachedRole;
	}

	bool ShareObserverProcess()
	{
#if WITH_EDITOR
		static const bool bGroup = ResolvePartyCheckRole() == 1
			&& FParse::Param(FCommandLine::Get(), TEXT("CalyxPartyObserver"))
			&& FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))
			&& FParse::Param(FCommandLine::Get(), TEXT("CalyxLocalGuests"));
		return bGroup;
#else
		return false;
#endif
	}
} // namespace

bool IsClientEnabled()
{
	return ResolvePartyCheckRole() != 0;
}

void TickClient(ACalyxController& PC, float Dt)
{
	if (!IsClientEnabled())
	{
		return;
	}
	// Keep role 2 in its own process so its travel and reconnect always exercise the normal path.
	static FPartyCheckRunner Main, Observer;
	const bool bGroup = ShareObserverProcess();
	if (bGroup) TickHuntClientGroup(&PC, Dt);
	Main.Role = ResolvePartyCheckRole();
	Observer.Role = 3;
	const bool bObserver = bGroup && IsHuntGuestWorld(PC.GetWorld());
	FPartyCheckRunner& Runner = bObserver ? Observer : Main;
	Runner.Tick(PC);
	if ((Runner.IsCheckComplete() && !Runner.bPassedCheck) ||
		(Main.IsCheckComplete() && (!bGroup || Observer.IsCheckComplete())))
	{
		FPlatformMisc::RequestExit(false);
	}
}
} // namespace CalyxPartyCheck

#endif // !UE_BUILD_SHIPPING
