#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "CalyxSocial.h"
#include "CalyxGuestSession.generated.h"

class UNetDriver;

/** Local desktop play only. A server-issued handle stays in this process across a brief disconnect. */
UCLASS()
class UCalyxGuestSession : public UGameInstance
{
	GENERATED_BODY()
public:
	/** Where the local launcher's server listens. Checks that run side by side each have their own port. */
	static FString LocalServer();

	virtual void Init() override;
	virtual void StartGameInstance() override;
	virtual void Shutdown() override;
	void Accepted(FGuid NewHandle, bool bResumed, ACalyxPlayerState* State);
	void Remember(const ACalyxPlayerState* State);
	FGuid Handle() const { return Reservation; }
	bool IsWaiting() const { return bWaiting; }
	bool CanRetry() const { return bShowRetry; }
	void Retry();

private:
	void OnFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error);
	bool UpdateConnection(float Delta);
	void StartAttempt();
	void RestoreChat(ACalyxPlayerState* State);
	bool bRestorePending = false;
	FString SavedGuestId;
#if WITH_EDITOR
	TSharedPtr<struct FGuestSessionCheck> GuestCheck;
	TSharedPtr<struct FCalyxCombatCheck> CombatCheck;
	TSharedPtr<struct FCalyxReturnCheck> ReturnCheck;
#endif
	FGuid Reservation;
	TSet<FString> RememberedMutes;
	TArray<FCalyxChatMessage> Recent;
	FTSTicker::FDelegateHandle ConnectionTick;
	double EndOfWindow = 0, NextAttempt = 0;
	bool bWaiting = false;
	bool bShowRetry = false;
};
