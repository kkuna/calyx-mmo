#pragma once
#include "CoreMinimal.h"

// A bow release can reach the server before the movement packet that carried its
// view. Send just the two angles with the input. Trace origin, target, obstruction,
// damage and action timing remain server owned.
namespace CalyxBowView
{
inline constexpr float MinPitch = -55.f;
inline constexpr float MaxPitch = 40.f;

inline uint32 Pack(const FRotator& View)
{
	return (uint32(FRotator::CompressAxisToShort(View.Pitch)) << 16)
		| uint32(FRotator::CompressAxisToShort(View.Yaw));
}

inline FRotator Unpack(uint32 Bits)
{
	const double Pitch = FRotator::NormalizeAxis(FRotator::DecompressAxisFromShort(uint16(Bits >> 16)));
	const double Yaw = FRotator::NormalizeAxis(FRotator::DecompressAxisFromShort(uint16(Bits & 0xffffu)));
	return FRotator(FMath::Clamp(Pitch, double(MinPitch), double(MaxPitch)), Yaw, 0.);
}
}
