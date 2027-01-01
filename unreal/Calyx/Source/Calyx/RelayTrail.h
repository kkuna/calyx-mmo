#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RelayTrailRun.h"
#include "RelayTrail.generated.h"

class APlayerController;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
struct FCalyxTrailView;

/** Pieces whose light or position changes. Three in a row are one per beacon. */
enum class ERelayPiece : int32
{
	Ring, Plinth, Armature,
	Beacon,             // turquoise, asleep
	Amber = Beacon + 3, // the same beacon repainted, awake
	Shaft = Amber + 3,  // the soft light over a sleeping beacon
	Tower = Shaft + 3,  // the finished relay's light
	BeaconWave, RelayWave,
	Count
};

/** Follows each local player along the beacons and plays the relay's response. Lives only where the relay is drawn. */
UCLASS()
class URelayTrailComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	URelayTrailComponent();

	struct FBeacon { FVector Foot, Eye; FString Name; float Scale = 1; };
	/** Adds the moving lights and sparks. Relay is the plinth's top, RingCentre the height of the ring's centre above it. */
	void Setup(const FTransform& Relay, float RingCentre, float Glow, TArray<FBeacon> Beacons, bool bRender);
	/** Hands over a mesh's light. Missing pieces are fine: the trail still counts. */
	void Take(ERelayPiece Piece, int32 Offset, UStaticMeshComponent* Mesh);

	bool View(const APlayerController* PC, FCalyxTrailView& Out) const;
	void Restart(const APlayerController* PC);
	static URelayTrailComponent* Find(const UWorld* World);

	/** One of the landmark's meshes, without collision. Amber repaints its light as a woken beacon; null if that cannot be done here. */
	static UStaticMeshComponent* AddMesh(AActor* Owner, UStaticMesh* Mesh, const FTransform& Where, bool bShadow, bool bMoves, bool bAmber = false);

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function) override;

private:
	struct FPlayer { TWeakObjectPtr<const APlayerController> Who; int32 Slot = INDEX_NONE; FRelayTrailRun Run; };
	static constexpr int32 PieceCount = (int32)ERelayPiece::Count;
	static constexpr int32 RelaySparks = 44, BeaconSparks = 12, Glints = 16;

	void Animate(float Dt, const FRelayTrailRun& Run);
	void AnimateSparks(float Time, float Surge);
	void Dial(ERelayPiece Piece, int32 Offset, float Value);
	static void Show(USceneComponent* What, bool bShow);
	UStaticMeshComponent* Part(ERelayPiece Piece, int32 Offset = 0) const { return Meshes[(int32)Piece + Offset]; }
	FVector OnRing(float Degrees, float Radius, float Front) const;

	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Lights;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> GlintMeshes;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GlintLight;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Sparks;
	UPROPERTY() TObjectPtr<UPointLightComponent> Well;
	UPROPERTY() TObjectPtr<UPointLightComponent> Crest;

	TArray<FPlayer> Players;
	TArray<FBeacon> Beacons;
	TArray<FVector> Feet; // Beacons[I].Foot, packed for FRelayTrailRun
	TArray<FTransform> SparkAt;
	TArray<FVector> Seeds;
	FTransform Relay;
	float RingHeight = 600, Glow = 3.5f;

	// What is on screen now, easing towards the first local player's run.
	int32 Shown = 0, Last = 0;
	float Level = 0, PlinthLevel = 0, ArmatureLevel = 0, Lit = 0, SinceStep = 1000, SinceWhole = 1000;
	float Warm[3] = {}, Burst[3] = { 1000, 1000, 1000 };
};
