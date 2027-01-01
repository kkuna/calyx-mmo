// A few local lights that stand in for bounce the sun cannot deliver: behind the left hillside, and under the western trees. See design/reach-lighting.md.
#include "ReachLighting.h"
#include "Components/SceneComponent.h"
#include "Components/SpotLightComponent.h"
#include "GameFramework/Actor.h"

namespace ReachLightingDetail
{
struct FBounce
{
	const TCHAR* Name;
	FVector At, Toward;  // world cm
	FLinearColor Colour;
	float Strength;      // on the sun's scale, which is 7, before distance and cone fade it
	float Reach;         // cm
	float Inner, Outer;  // cone half angles, degrees
	float Size;          // radius of the source, cm. Large, so shade edges stay soft
	float Specular;
	bool bShadow;
};

const FBounce Bounces[] = {
	// Sunlit rock and meadow, seen from the loom through the open stair. Its path to the hunter clears the posts and hanging cloth.
	// The one shadow caster: without it the underside of the bench and the spool would light up and the terrace would go flat.
	{ TEXT("WeaverBounce"), FVector(500, -2300, 540), FVector(165, -2915, 285), FLinearColor(1.f, 0.84f, 0.64f), 1.7f, 1400.f, 15.f, 31.f, 70.f, 0.8f, true },
	// Daylight through the shade cloth. Draws the crown, hair and shoulders away from the dark loom.
	{ TEXT("WeaverCloth"), FVector(150, -2890, 565), FVector(165, -2945, 165), FLinearColor(1.f, 0.72f, 0.47f), 0.75f, 620.f, 26.f, 62.f, 60.f, 0.5f, false },

	// The western valley. About 1 reaches the faces named here, so each place still reads as shade. None of these casts a shadow.
	// Sun through the gap over the meadow path. It comes over the left shoulder of whoever checks the harness, and lights the spilled crates.
	{ TEXT("WestCartBounce"), FVector(-6240, 1420, 1085), FVector(-6600, 2080, 720), FLinearColor(1.f, 0.85f, 0.62f), 2.1f, 1600.f, 20.f, 44.f, 80.f, 0.35f, false },
	// The open basin below the lookout. Its middle rests on the rails and the two trail marks, and only its soft edge on whoever stands below.
	{ TEXT("WestLookoutBounce"), FVector(-7120, -1980, 1490), FVector(-7760, -3395, 1250), FLinearColor(1.f, 0.89f, 0.70f), 2.3f, 2300.f, 16.f, 36.f, 100.f, 0.35f, false },
	// The depot's sunlit grass, seen from inside the hauler's lean-to. It points away from the shift board.
	{ TEXT("WestLeanToBounce"), FVector(-10690, -140, 1030), FVector(-10895, 220, 910), FLinearColor(1.f, 0.84f, 0.60f), 1.8f, 900.f, 18.f, 42.f, 60.f, 0.35f, false },
	// The same grass from under the awning, warmer beside the supper fire. The lantern in there only reaches the backs of the crates.
	{ TEXT("WestAwningBounce"), FVector(-10330, -600, 1050), FVector(-10755, -1000, 920), FLinearColor(1.f, 0.76f, 0.50f), 1.9f, 1050.f, 18.f, 42.f, 60.f, 0.35f, false },
};
}

void BuildReachLighting(AActor* Owner)
{
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	if (!Root) return;
	for (const ReachLightingDetail::FBounce& B : ReachLightingDetail::Bounces)
	{
		USpotLightComponent* L = NewObject<USpotLightComponent>(Owner, B.Name);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(Root);
		L->SetUsingAbsoluteLocation(true);
		L->SetUsingAbsoluteRotation(true);
		L->SetRelativeLocationAndRotation(B.At, (B.Toward - B.At).Rotation());
		// An even fall across the terrace. Inverse square would burn whoever climbs the stair past the source.
		L->SetUseInverseSquaredFalloff(false);
		L->SetLightFalloffExponent(1.f);
		L->SetIntensity(B.Strength);
		L->SetLightColor(B.Colour);
		L->SetAttenuationRadius(B.Reach);
		L->SetInnerConeAngle(B.Inner);
		L->SetOuterConeAngle(B.Outer);
		L->SetSourceRadius(B.Size);
		L->SetSpecularScale(B.Specular);
		L->SetVolumetricScatteringIntensity(0.f); // light on surfaces, no visible beam
		L->SetCastShadows(B.bShadow);
		L->SetAffectGlobalIllumination(B.bShadow); // the shadowed one bounces off the weave. The others would leak through stone
		L->SetMaxDrawDistance(3200.f);
		L->SetMaxDistanceFadeRange(900.f);
		L->RegisterComponent();
	}
}
