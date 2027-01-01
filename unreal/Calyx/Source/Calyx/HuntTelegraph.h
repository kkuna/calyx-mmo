#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HuntTelegraph.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/**
 * One warning on the ground. Cosmetic only: no colliders, no replication, no rules, no clock of its own.
 * Call one Show function per rendered frame while a warning is up, and Hide on every other frame. The first call of either
 * kind loads the art, so calling Hide from the start keeps the load out of the first cast. Create one component for each
 * warning that can be up at the same time. Every call returns at once on a dedicated server or without a renderer.
 *
 * Origin is world space and its Z is the floor. Yaw is the world yaw in degrees. Sizes are cm. The outer side of the bright
 * rim is the exact edge of the shape. Progress runs 0 to 1 and is used as it is, so late joiners see the right moment.
 * See design/tells.md.
 */
UCLASS(ClassGroup = (Calyx))
class UHuntTelegraph : public UActorComponent
{
	GENERATED_BODY()
public:
	UHuntTelegraph();

	/** Red. Get out of the circle. It fills from the middle and reaches the rim at 1. */
	void ShowCircle(const FVector& Origin, float RadiusCm, float Progress);

	/** Red. MinYaw and MaxYaw are degrees from Yaw, positive to the right, and need not be symmetric. It fills from Origin outwards. */
	void ShowSector(const FVector& Origin, float Yaw, float MinYaw, float MaxYaw, float LengthCm, float Progress);

	/** Red. A rectangle with flat ends. Origin is the middle of its near end. It fills towards the far end. */
	void ShowLane(const FVector& Origin, float Yaw, float LengthCm, float HalfWidthCm, float Progress);

	/** Gold. Stand inside together. A ring closes inwards and meets the small one in the middle at 1. */
	void ShowShared(const FVector& Origin, float RadiusCm, float Progress);

	/** Takes the warning away at once, with no fade, so nothing is left that looks dangerous and is not. */
	void Hide();

	bool IsShown() const { return bShown; }

protected:
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	/** As the shader numbers them. */
	enum class EShape : uint8 { Circle, Sector, Lane, Shared };
	/** What the shader is told when a warning starts. The order after Progress is SENT in scripts/tells_import.py. */
	struct FForm
	{
		FVector Origin = FVector::ZeroVector;
		FVector2D Low = FVector2D::ZeroVector, High = FVector2D::ZeroVector; // the box round the shape, X along Yaw and Y to the right
		float Yaw = 0, Reach = 0, Turn = 0, Half = 0;
		EShape Shape = EShape::Circle;
		bool operator==(const FForm&) const = default;
	};

	bool Build();
	void Show(const FForm& Form, float Progress);

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Piece;
	FForm Shown;
	bool bTried = false, bShown = false, bSent = false;
};
