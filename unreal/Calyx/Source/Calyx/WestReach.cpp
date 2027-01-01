#include "WestReach.h"
#include "WestReachArt.h"
#include "ReachTraversal.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"

FVector WestReach::Feet(const FVector2D& P)
{
	// SurfaceZ handles the far grid (variable spacing). Interpolate the 75 cm
	// triangles between the old rim and that grid to seat props on the slope.
	if (P.X >= -3000. || P.X <= -6000.) return FVector(P, ReachTraversal::SurfaceZ(P));
	const double X0 = FMath::Floor(P.X / 75.) * 75., Y0 = FMath::Floor(P.Y / 75.) * 75.;
	const double U = (P.X - X0) / 75., V = (P.Y - Y0) / 75.;
	const float A = ReachTraversal::SurfaceZ(FVector2D(X0, Y0));
	const float B = ReachTraversal::SurfaceZ(FVector2D(X0 + 75., Y0 + 75.));
	const float C = ReachTraversal::SurfaceZ(U > V ? FVector2D(X0 + 75., Y0) : FVector2D(X0, Y0 + 75.));
	return FVector(P, (1. - FMath::Max(U, V)) * A + FMath::Min(U, V) * B + FMath::Abs(U - V) * C);
}

UStaticMesh* WestReachArt::Prop(const TCHAR* Name)
{
	const FString Path = FString::Printf(TEXT("/Game/Hunt/LocalFab/Workshop/SM_%s"), Name);
	if (!FPackageName::DoesPackageExist(Path)) return nullptr;
	return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s.SM_%s"), *Path, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
