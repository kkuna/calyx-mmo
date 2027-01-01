#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CalyxFitting.generated.h"

class APlayerController;
struct FMinimalViewInfo;

/** Session cosmetics. Trying on a piece only changes the owning view until the server confirms it. */
UCLASS()
class UCalyxFittingComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UCalyxFittingComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Props) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Why) override;

	bool InRange() const;
	bool IsPreviewing() const { return bPreview; }
	bool IsPending() const { return bPending; }
	bool ShowsCrown() const { return (Shown() & Crown) != 0; }
	bool ShowsGuards() const { return (Shown() & Guards) != 0; }
	int32 ViewIndex() const { return View; }
	uint8 WornPieces() const { return Worn; }
	bool PreviewCamera(FMinimalViewInfo& Camera) const;
	bool HandleInput(APlayerController& PC, float Dt);
	bool Open();
	void Toggle(uint8 Piece);
	void Close(bool bCommit);
	void ResetForTrail();

private:
	static constexpr uint8 Crown = 1, Guards = 2;
	UPROPERTY(ReplicatedUsing=OnRep_Worn) uint8 Worn = 0;
	UFUNCTION() void OnRep_Worn();
	UFUNCTION(Server, Reliable) void ServerWear(uint8 Pieces);
	UFUNCTION(Client, Reliable) void ClientFitted(uint8 Confirmed);
	void Apply() const;
	void TurnPreview() const;
	uint8 Shown() const { return bPreview ? Draft : Worn; }
	bool bPreview = false;
	bool bPending = false;
	uint8 Draft = 0;
	int32 View = 0;
	float Yaw = 0.f;
	FRotator MeshRest = FRotator::ZeroRotator;
	double LastChange = -1.0;
};
