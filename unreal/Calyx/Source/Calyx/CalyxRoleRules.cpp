#include "CalyxRoleRules.h"
#include "CalyxCharacter.h"
#include "CalyxParty.h"
#include "CalyxSocial.h"
#include "HuntPlayerComponent.h"
#include "Engine/World.h"

namespace
{
	bool Present(const ACalyxCharacter* Player)
	{
		// A downed player remains a valid beacon target. Life, reach and line of
		// sight are checked by the operation that actually applies the effect.
		return IsValid(Player) && IsValid(Player->Hunt) && Player->HasEnteredWorld()
			&& (!Player->HasAuthority() || IsValid(Player->GetController()));
	}

	bool SharesGroup(uint32 A, uint32 B)
	{
		// Zero is open play. A private party opts out of the public group.
		return A == B;
	}
}

bool CalyxAid::Allied(const ACalyxCharacter* A, const ACalyxCharacter* B)
{
	if (!Present(A) || !Present(B) || !A->GetWorld() || A->GetWorld() != B->GetWorld()
		|| A->Hunt->IsInFoundry() != B->Hunt->IsInFoundry()) return false;

	const auto* Left = A->GetPlayerState<ACalyxPlayerState>();
	const auto* Right = B->GetPlayerState<ACalyxPlayerState>();
	if ((Left && Left->IsAway()) || (Right && Right->IsAway())) return false;
	if (A == B) return true;
	if (!IsValid(Left) || !IsValid(Right) || Left->GetGuestId().IsEmpty() || Right->GetGuestId().IsEmpty()
		|| Left->GetGuestId() == Right->GetGuestId()) return false;

	// Session seat IDs index the party registry. Hunt credit uses separate
	// persistent character identities, which must never key this lookup.
	if (A->HasAuthority())
	{
		if (const auto* Parties = A->GetWorld()->GetSubsystem<UCalyxPartySubsystem>())
		{
			return SharesGroup(Parties->GetInvitedPartyIdForGuest(Left->GetGuestId()),
				Parties->GetInvitedPartyIdForGuest(Right->GetGuestId()));
		}
	}
	return (!Left->IsInInvitedParty() && !Right->IsInInvitedParty()) || Left->IsInSameParty(Right);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxAidGroupTest, "Calyx.Roles.AidGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxAidGroupTest::RunTest(const FString&)
{
	TestTrue(TEXT("Open hunt"), SharesGroup(0, 0));
	TestTrue(TEXT("Same full party"), SharesGroup(21, 21));
	TestFalse(TEXT("Target private"), SharesGroup(0, 21));
	TestFalse(TEXT("Caster private"), SharesGroup(21, 0));
	TestFalse(TEXT("Different groups"), SharesGroup(17, 21));
	TestFalse(TEXT("Missing pawns"), CalyxAid::Allied(nullptr, nullptr));
	return true;
}
#endif
