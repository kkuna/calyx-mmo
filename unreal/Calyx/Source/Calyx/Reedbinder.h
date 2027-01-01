#pragma once
#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "ReedbinderMotion.h"
#include "Reedbinder.generated.h"

class ACalyxClearing;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPoseableMeshComponent;

/**
 * The Reedbinder, a peaceful machine weaving a reed mat in the creek. Call once from BeginPlay on every machine,
 * dedicated servers too: they get the one solid that keeps hunters from walking through it, and nothing else.
 * Placement is at the top of Reedbinder.cpp. See design/reedbinder.md.
 */
void BuildReedbinder(ACalyxClearing* Clearing);

/**
 * Poses the machine and the water around it. Only exists where someone is looking. Nothing is replicated: work follows
 * the server's clock, attention follows the characters this machine already has, so everybody sees the same thing.
 */
UCLASS()
class UReedbinderComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	UReedbinderComponent();
	/** Makes the parts. False when the machine's mesh is missing or does not match ReedbinderMotion.h. */
	bool Setup();
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	UInstancedStaticMeshComponent* AddInstanced(const TCHAR* Mesh, int32 Count, int32 Floats);
	int32 FindVisitors(Reedbinder::FVisitor* Out) const;
	void Advance(double Dt);
	void Pose();
	void DrawCreek();

	UPROPERTY(Transient) TObjectPtr<UPoseableMeshComponent> Machine;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Paint;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Rings;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Drops;

	Reedbinder::FMind Mind;
	Reedbinder::FRig Rig;
	Reedbinder::FCreek Creek;
	/** For each moving part: its bone in the asset, where the asset rests it, and the undoing of its rest pose in the rig. */
	int32 BoneOf[Reedbinder::NumBones] = {};
	FTransform RestOf[Reedbinder::NumBones];
	Reedbinder::Frame Undo[Reedbinder::NumBones];
	FTransform RootRest;
	TArray<FTransform> RingAt, DropAt;
	double Clock = -1;
};
