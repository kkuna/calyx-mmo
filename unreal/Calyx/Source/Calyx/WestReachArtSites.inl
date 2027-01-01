// What stands at the three places. Included once, inside namespace WestReachSites in WestReachArt.cpp.
// X of each place faces whoever arrives, Y is to their left as they look at it, Z is up. Solids are in WestReachArt.cpp and use the same numbers.

// ---------------------------------------------------------------- shared pieces

/** The lost crew's trail mark: a pine of a few plain strokes, and two notches beside its foot. It stands on Own's origin in the YZ plane and faces +X. */
void TrailMark(FCraft& M, const FBand& B, const FTint& Tint, const double Tall, const double Proud, const FTransform& Own)
{
	const FTransform Was = M.At;
	M.At = Own * Was;
	const double Wide = Tall * .042;
	M.Block(B, FVector(0, 0, Tall * .5), FVector(Proud, Wide, Tall * .5), Tint, .3);
	for (int32 K = 0; K < 3; ++K)
	{
		const double Long = Tall * (.40 - .09 * K), Z = Tall * (.60 + .18 * K);
		for (const double S : { -1., 1. })
		{
			const FQuat Turn = About(FVector::ForwardVector, S * -38);
			M.Block(B, FVector(0, 0, Z) + Turn.RotateVector(FVector(0, S * Long * .5, 0)), FVector(Proud * .9, Long * .5, Wide), Tint, .3, Turn);
		}
	}
	for (const double Z : { .07, .21 }) M.Block(B, FVector(0, -Tall * .27, Tall * Z), FVector(Proud, Tall * .13, Wide * 1.1), Tint, .3);
	M.At = Was;
}

/** The same mark sewn to a flag. Foot is the bottom of its trunk, measured down from the flag's top. */
void SewMark(TArray<FCraft::FShape>& Out, const double Foot, const double Tall, const FTint& Tint)
{
	const auto At = [&](const double Y, const double Z) { return FVector2D(Y * Tall, Foot + Z * Tall); };
	Out.Add({ { At(-.05, 0), At(.05, 0), At(.05, .36), At(-.05, .36) }, Tint });
	for (int32 K = 0; K < 3; ++K)
	{
		const double Wide = .34 - .07 * K, Z = .30 + .20 * K;
		Out.Add({ { At(-Wide, Z), At(Wide, Z), At(0, Z + .30) }, Tint });
	}
	for (const double Z : { .0, .13 }) Out.Add({ { At(-.44, Z), At(-.16, Z), At(-.16, Z + .07), At(-.44, Z + .07) }, Tint });
}

/** Nell's work: a shield of forged copper in a hooped frame, with the crew's mark struck in it. Faces +X, about 15 cm tall at a size of 1. */
void CrewBuckle(FCraft& M, const FVector& Centre, const double Size)
{
	const FTransform Was = M.At;
	M.At = FTransform(FQuat::Identity, Centre, FVector(Size)) * Was;
	TArray<FVector> Ring;
	for (int32 K = 0; K <= 20; ++K)
	{
		const double A = UE_DOUBLE_TWO_PI * (K % 20) / 20, C = FMath::Cos(A), S = FMath::Sin(A), R = FMath::Pow(FMath::Pow(FMath::Abs(C), 3.2) + FMath::Pow(FMath::Abs(S), 3.2), -1 / 3.2);
		Ring.Add(FVector(0, C * R * 7.6, S * R * 8.6));
	}
	M.Tube(Copper, Ring, { 1.05 }, 8, Forge, false);
	M.Block(Copper, FVector(.3, 0, 0), FVector(.8, 5.8, 6.8), Dim(Forge, .8f), .7);
	M.Block(Iron, FVector(-.9, 0, 0), FVector(.6, 8.6, 1.4), Dim(White, .7f), .3);
	for (const double Y : { -1., 1. }) for (const double Z : { -1., 1. }) M.Ball(Iron, FVector(1.2, Y * 4.7, Z * 5.7), .7, White);
	TrailMark(M, Iron, Dim(White, .32f), 9.4, .45, FTransform(FVector(1.3, 0, -4.7)));
	M.At = Was;
}

/** A spoked wheel about the local Y axis. Gone is how many of its sixteen felloes have broken away. */
void SpokedWheel(FCraft& M, const FTransform& Own, const double R, const int32 Gone)
{
	const FTransform Was = M.At;
	M.At = Own * Was;
	for (int32 K = 0; K < 16 - Gone; ++K)
	{
		const FQuat Q = About(FVector::RightVector, 22.5 * K);
		const double Half = R * FMath::Tan(UE_DOUBLE_PI / 16);
		M.Block(Warm, Q.RotateVector(FVector(R - 4, 0, 0)), FVector(3.3, 3.6, Half * .95), Dim(White, M.Roll(.72f, .9f)), .5, Q);
		if (K < 14 - Gone || Gone == 0) M.Block(Iron, Q.RotateVector(FVector(R, 0, 0)), FVector(.8, 4.2, Half * 1.03), White, .2, Q);
	}
	for (int32 K = 0; K < 8; ++K)
	{
		const FVector D = About(FVector::RightVector, 45 * K + 11.25).RotateVector(FVector::ForwardVector);
		const bool bHeld = K * 2 + 1 < 16 - Gone;
		M.Pole(Grey, D * 6, D * (bHeld ? R - 6 : R * M.Roll(.35f, .7f)), 2.4, bHeld ? 1.8 : 1.1, 7, Dim(White, M.Roll(.8f, 1.f)));
	}
	M.Lathe(Grey, { { .05, -9 }, { 6.6, -9 }, { 8.6, -4 }, { 8.6, 4 }, { 6.4, 9 }, { .05, 9 } }, 12, Dim(White, .8f), FTransform(Axlewise));
	for (const double Y : { -7., 5. }) M.Lathe(Iron, { { 7.8, -1 }, { 9.2, -1 }, { 9.2, 1 }, { 7.8, 1 } }, 12, White, FTransform(Axlewise, FVector(0, Y, 0)));
	M.At = Was;
}

/** Stand-ins for the optional workshop props, at the same sizes and standing on the local origin. */
void MakeThing(FCraft& M, const EThing Thing)
{
	switch (Thing)
	{
	case EThing::Crate:
		for (int32 K = 0; K < 4; ++K) for (const double S : { -1., 1. })
		{
			const double Z = 9.5 + 18 * K;
			M.Block(Warm, FVector(S * 33, 0, Z), FVector(1.6, 33, 8.5), Dim(White, M.Roll(.7f, .9f)), .6);
			M.Block(Warm, FVector(0, S * 33, Z), FVector(33, 1.6, 8.5), Dim(White, M.Roll(.7f, .9f)), .6);
		}
		for (int32 K = 0; K < 4; ++K) M.Block(Grey, FVector(0, -26 + 17.3 * K, 71), FVector(35, 8.2, 1.8), Dim(White, M.Roll(.75f, .95f)), .6);
		for (const double X : { -1., 1. }) for (const double Y : { -1., 1. }) M.Block(Iron, FVector(X * 33.5, Y * 33.5, 36), FVector(2.6, 2.6, 36), White, .5);
		break;
	case EThing::Sack:
		M.Lathe(Ochre, { { .05, 0 }, { 22, 1 }, { 29, 12 }, { 30, 32 }, { 25, 52 }, { 12, 66 }, { 6, 71 } }, 14, Dim(White, .85f));
		M.Lathe(Ochre, { { 6, 71 }, { 10, 80 }, { 13, 85 }, { 10, 84 }, { 4, 74 } }, 12, Dim(White, .9f));
		M.Coil(FVector(0, 0, 71), FVector::UpVector, 7, 3, .9);
		break;
	case EThing::Barrel:
		M.Lathe(Grey, { { .05, 1 }, { 30, 1 }, { 33, 2 }, { 38, 26 }, { 40, 50 }, { 38, 74 }, { 33, 98 }, { 30, 98 }, { 30, 92 }, { .05, 92 } }, 18, Dim(White, .85f));
		for (const double Z : { 12., 34., 66., 88. }) M.Lathe(Iron, { { 34, -2.5 }, { 41 - FMath::Abs(Z - 50) * .13, -2.5 }, { 41 - FMath::Abs(Z - 50) * .13, 2.5 }, { 34, 2.5 } }, 18, White, FTransform(FVector(0, 0, Z)));
		break;
	case EThing::Bucket:
		M.Lathe(Grey, { { .05, 2 }, { 17, 2 }, { 17, 0 }, { 18, 0 }, { 23, 34 }, { 21, 34 }, { 16.5, 5 }, { .05, 5 } }, 14, Dim(White, .8f));
		for (const double Z : { 7., 27. }) M.Lathe(Iron, { { 17, -1.5 }, { 19.6 + Z * .1, -1.5 }, { 19.8 + Z * .1, 1.5 }, { 17, 1.5 } }, 14, White, FTransform(FVector(0, 0, Z)));
		M.Tube(Iron, { FVector(0, -22, 32), FVector(5, -17, 39), FVector(8, 0, 43), FVector(5, 17, 39), FVector(0, 22, 32) }, { .8 }, 6, White);
		break;
	default:
		M.Lathe(Copper, { { .05, 0 }, { 11, 0 }, { 12, 3 }, { 9, 7 }, { .05, 7 } }, 14, White);
		M.Lathe(Glow, { { .05, 8 }, { 6.5, 8 }, { 8, 16 }, { 6.5, 26 }, { .05, 26 } }, 12, Dim(Lamp, .7f));
		M.Lathe(Copper, { { 11, 27 }, { 11.5, 29 }, { 5, 35 }, { 3, 38 }, { .05, 39 } }, 14, White);
		for (int32 K = 0; K < 4; ++K) { const FVector D = FRotator(0, 90 * K + 45, 0).Vector() * 9; M.Pole(Iron, D + FVector(0, 0, 5), D + FVector(0, 0, 28), .8, .8, 5, White); }
		M.Coil(FVector(0, 0, 41), FVector::ForwardVector, 3, 1, .6, Iron);
		break;
	}
}

// ---------------------------------------------------------------- the depot

/**
 * A length of the fallen highway. The origin is the middle of its driving surface and Y runs along the road.
 * BreakLo and BreakHi are how ragged the two ends are. Every other piece of steel in the break has bent under its own weight.
 */
void RoadDeck(FCraft& M, const double Width, const double Long, const double Thick, const double BreakLo, const double BreakHi)
{
	constexpr int32 NU = 12;
	const int32 NV = FMath::Max(3, FMath::RoundToInt32(Long / 80));
	double Ends[2][3][NU + 1]; // low or high end, then top, middle and underside of the break
	for (int32 E = 0; E < 2; ++E)
	{
		const double Sign = E ? 1 : -1, Break = E ? BreakHi : BreakLo;
		for (int32 I = 0; I <= NU; ++I)
		{
			const double Bite = Break * (.5 + .32 * FMath::Sin(I * 1.3 + E * 2) + M.Roll(-.18f, .18f));
			Ends[E][0][I] = Sign * (Long / 2 - Bite);
			Ends[E][1][I] = Ends[E][0][I] - Sign * Break * M.Roll(-.12f, .22f);
			Ends[E][2][I] = Ends[E][1][I] - Sign * Break * M.Roll(-.05f, .32f);
		}
	}
	const auto On = [&](const int32 I, const double V, const int32 Under) { return FVector(Width * (double(I) / NU - .5), FMath::Lerp(Ends[0][Under][I], Ends[1][Under][I], V), Under ? -Thick : 0); };
	const double Seed = M.Roll(0, 1);
	const auto Point = [&](const FVector& P, const FVector& Out, const FTint& C) { FPoint Q; Q.P = P; Q.Out = Out; Q.UV = FVector2D(M.Damp, Seed); Q.C = C; return Q; };
	for (const int32 Under : { 0, 2 })
		M.Grid(Stone, NU, NV, false, [&](const int32 I, const int32 J) { return Point(On(I, double(J) / NV, Under), FVector(0, 0, Under ? -1 : 1), Dim(Road, Under ? .62f : 1.f)); });
	for (const int32 I : { 0, NU })
		M.Grid(Stone, NV, 1, false, [&](const int32 J, const int32 K) { return Point(On(I, double(J) / NV, K * 2), FVector(I ? 1 : -1, 0, 0), Dim(Road, .9f)); });
	for (int32 E = 0; E < 2; ++E)
		M.Grid(Stone, NU, 2, false, [&](const int32 I, const int32 J) { return Point(FVector(Width * (double(I) / NU - .5), Ends[E][J][I], -Thick * J / 2), FVector(0, E ? 1 : -1, 0), Dim(Broken, J == 1 ? .8f : 1.1f)); });

	// Girders beneath, each snapped at its own length
	for (int32 K = 0; K < 3; ++K)
	{
		const double A = -Long / 2 + BreakLo * M.Roll(.5f, 1.3f) + 4, Z = Long / 2 - BreakHi * M.Roll(.5f, 1.3f) - 4;
		M.Block(Concrete, FVector((K - 1) * Width * .34, (A + Z) / 2, -Thick - Girder / 2 + 1), FVector(17, (Z - A) / 2, Girder / 2), Dim(Road, M.Roll(.62f, .74f)), 3);
	}
	// Steel in the breaks
	for (int32 E = 0; E < 2; ++E)
	{
		if ((E ? BreakHi : BreakLo) < 40) continue;
		const double Sign = E ? 1 : -1;
		for (int32 I = 1; I < NU; ++I)
		{
			const FVector Foot(Width * (double(I) / NU - .5) + M.Roll(-8, 8), Ends[E][1][I] - Sign * 6, -Thick * M.Roll(.3f, .7f));
			const double Out = M.Roll(28, 86), Drop = I & 1 ? M.Roll(18, 52) : M.Roll(-14, 8), Side = M.Roll(-12, 12);
			M.Tube(Iron, { Foot, Foot + FVector(Side * .3, Sign * Out * .5, -Drop * .2), Foot + FVector(Side, Sign * Out, -Drop) }, { 1.5, 1.4, 1.2 }, 5, FTint(.62f, .36f, .22f));
		}
	}
	// What is left of the lane paint
	for (double Y = -Long / 2 + BreakLo + 30; Y < Long / 2 - BreakHi - 60; Y += 165)
		M.Block(Concrete, FVector(M.Roll(-1, 1), Y + 40, .2), FVector(6, M.Roll(28, 42), .5), FTint(.80f, .74f, .56f), .2);
}

/** Crash barrier along the road at X, from Y0 to Y1, in cast lengths that have shifted and been lost. */
void Barrier(FCraft& M, const double X, const double Y0, const double Y1, const double Lost)
{
	const TArray<FVector2D> Outline = { { X - 21, -3 }, { X + 21, -3 }, { X + 21, 9 }, { X + 10, 32 }, { X + 7.5, 80 }, { X - 7.5, 80 }, { X - 10, 32 }, { X - 21, 9 } };
	const FTransform Was = M.At;
	const int32 Num = FMath::Max(1, FMath::RoundToInt32((Y1 - Y0) / 150));
	for (int32 K = 0; K < Num; ++K)
	{
		if (M.Roll(0, 1) < Lost) continue;
		const double A = FMath::Lerp(Y0, Y1, double(K) / Num), B = FMath::Lerp(Y0, Y1, (K + 1.) / Num);
		M.At = FTransform(About(FVector::UpVector, M.Roll(-1.2f, 1.2f)), FVector(M.Roll(-1.5f, 1.5f), 0, 0)) * Was;
		M.Prism(Concrete, Outline, A + 1, B - 1, Dim(Road, M.Roll(.85f, 1.1f)));
	}
	M.At = Was;
}

void Pier(FCraft& M, const double X, const double Y, const double Top, const bool bCrown)
{
	const double Foot = Rise(ESite::Depot, X, Y);
	M.Put(FVector::ZeroVector);
	M.Floor = M.Site.GetLocation().Z + Foot;
	M.Damp = .42f;
	const double Neck = bCrown ? Top - 96 : Top;
	M.Block(Concrete, FVector(X, Y, (Foot - 60 + Neck) / 2), FVector(PierX, PierY, (Neck - Foot + 60) / 2), Dim(Road, .92f), 11);
	M.Block(Concrete, FVector(X, Y, Foot), FVector(PierX + 16, PierY + 16, 15), Dim(Road, .8f), 5); // its footing, just proud of the earth
	if (!bCrown) return;
	M.Put(FVector(X, Y, 0));
	M.Prism(Concrete, { { -226, Top }, { 226, Top }, { 226, Top - 42 }, { 74, Top - 104 }, { -74, Top - 104 }, { -226, Top - 42 } }, -PierY - 6, PierY + 6, Dim(Road, .86f));
}

void MakeHighway(FCraft& M)
{
	// The span that held
	const double Under = DeckTop - DeckThick - Girder;
	for (const double Y : PierRows) Pier(M, DeckX, Y, Under, true);
	M.Put(FVector(DeckX, DeckY, DeckTop));
	M.Damp = .30f;
	RoadDeck(M, DeckWide, DeckLong, DeckThick, 120, 70);
	Barrier(M, -DeckWide / 2 + 22, -DeckLong / 2 + 110, DeckLong / 2 - 60, .12);
	Barrier(M, DeckWide / 2 - 22, -DeckLong / 2 + 265, DeckLong / 2 - 60, .2); // open where the derrick works

	// The span that fell, one end in the meadow and the other on a broken pier
	const FTransform Ramp = RampFrame();
	const double Seat = RampTop(StumpY) - (DeckThick + Girder) / FMath::Cos(FMath::DegreesToRadians(RampPitch)) + 6;
	Pier(M, DeckX, StumpY, Seat, false);
	M.Use(Ramp);
	M.Damp = .46f;
	RoadDeck(M, DeckWide, RampLong, DeckThick, 90, 46);
	Barrier(M, -DeckWide / 2 + 22, -RampLong / 2 + 90, RampLong / 2 - 130, 0);
	Barrier(M, DeckWide / 2 - 22, -RampLong / 2 + 90, -RampLong / 2 + 390, 0);

	// What came down between them
	for (const FShard& S : Shards)
	{
		M.Use(ShardAt(S));
		M.Floor = M.At.GetLocation().Z - S.Half.Z;
		M.Block(Concrete, FVector::ZeroVector, S.Half, Dim(Broken, M.Roll(.75f, 1.f)), 4);
		for (int32 K = 0; K < 2; ++K) M.Pole(Iron, FVector(S.Half.X * .8, (K - .5) * S.Half.Y, 0), FVector(S.Half.X + M.Roll(20, 52), (K - .5) * S.Half.Y + M.Roll(-9, 9), M.Roll(4, 26)), 1.4, 1.1, 5, FTint(.62f, .36f, .22f), 5);
	}
}

/** A ring from some old engine, big enough to read against the sky, with half its guide vanes gone. Its axis is the local X and it hangs from the origin. */
void Salvage(FCraft& M, const FTransform& Hook)
{
	const FTransform Here = FTransform(About(FVector::UpVector, 17) * About(FVector::ForwardVector, -7), FVector(0, 0, -182)) * Hook;
	M.Use(Here);
	M.Damp = .2f;
	const FTransform Face(Endwise);
	M.Lathe(Plate, { { 78, -27 }, { 92, -30 }, { 98, -22 }, { 99, 16 }, { 90, 29 }, { 79, 27 }, { 74, 12 }, { 74, -18 }, { 78, -27 } }, 30, FTint(.84f, .80f, .68f), Face);
	M.Lathe(Plate, { { 99, -9 }, { 100.4, -8 }, { 100.4, 3 }, { 99, 4 } }, 30, FTint(.90f, .48f, .16f), Face); // one band of its first colour
	M.Lathe(Copper, { { 74.5, -4 }, { 71.5, -3 }, { 71.5, 3 }, { 74.5, 4 } }, 30, Dim(White, .85f), Face);
	M.Lathe(Iron, { { .05, -24 }, { 14, -23 }, { 21, -12 }, { 22, 9 }, { 15, 20 }, { .05, 23 } }, 16, Dim(White, .75f), Face);
	M.Lathe(Enamel, { { 9, 21 }, { 9.5, 24 }, { 5, 27 }, { .05, 28 } }, 14, FTint(.25f, .62f, .62f), Face); // a dead lens
	for (int32 K = 0; K < 12; ++K)
	{
		if (K == 2 || K == 3 || K == 7 || K == 10) continue;
		const FQuat Q = About(FVector::ForwardVector, 30 * K);
		M.Block(K == 5 ? Copper : Iron, Q.RotateVector(FVector(0, 47, 0)), FVector(12, K == 4 ? 20 : 27, 1.4), Dim(White, M.Roll(.75f, 1.f)), .4, Q * About(FVector::RightVector, 32));
	}
	for (int32 K = 0; K < 5; ++K) // torn leads under it
	{
		const double A = FMath::DegreesToRadians(-118. + 14 * K), R = 92;
		const FVector P(M.Roll(-14, 14), FMath::Cos(A) * R, FMath::Sin(A) * R);
		M.Tube(K & 1 ? Wire : Leather, { P, P + FVector(3, M.Roll(-5, 5), -18), P + FVector(M.Roll(-6, 6), M.Roll(-9, 9), -M.Roll(34, 62)) }, { 1.5, 1.3, .9 }, 5, White);
	}
	// Slings, in the world's own upright
	for (const double S : { -1., 1. })
	{
		const FVector Grip = Here.TransformPosition(FVector(0, S * 66, 76));
		M.Use(FTransform::Identity);
		M.Rope(Hook.GetLocation() + FVector(0, 0, -14), Grip, 0, 1.7);
		M.Use(Here);
		for (const double X : { -32., 32. }) M.Rope(FVector(X, S * 69, 68), FVector(0, S * 66, 78), 0, 1.3);
	}
	M.Use(Hook);
	M.Tube(Iron, { FVector(0, 0, 2), FVector(0, 5, -4), FVector(0, 6, -11), FVector(0, 0, -17), FVector(0, -5, -13) }, { 2, 2.1, 2.1, 1.9, 1 }, 8, White);
	M.Block(Grey, FVector(0, 0, 13), FVector(5, 9, 13), Dim(White, .85f), 2);
	M.Lathe(Copper, { { .05, -5.6 }, { 8, -5.6 }, { 8, 5.6 }, { .05, 5.6 } }, 14, White, FTransform(Endwise, FVector(0, 0, 14)));
}

void MakeDerrick(FCraft& M)
{
	const FVector Heel(-330, 330, DeckTop), Head(-330, 330, DeckTop + 540), Tip(70, 330, DeckTop + 372);
	M.Put(FVector::ZeroVector);
	M.Pole(Grey, Heel - FVector(0, 0, 4), Head, 13, 8.5, 11, Dim(White, .92f), 4);
	for (const double Y : { -92., 92. })
	{
		M.Pole(Grey, FVector(-452, 330 + Y, DeckTop - 3), FVector(-334, 330 + Y * .07, DeckTop + 318), 7.5, 6, 9, Dim(White, .86f), 3);
		M.Block(Concrete, FVector(-470, 330 + Y * 1.1, DeckTop + 13), FVector(30, 24, 15), Dim(Broken, .85f), 4, About(FVector::UpVector, Y * .2));
	}
	M.Pole(Warm, FVector(-392, 262, DeckTop + 150), FVector(-392, 398, DeckTop + 154), 5, 4.6, 8, Dim(White, .9f));
	M.Coil(FVector(-331, 330, DeckTop + 312), FVector::UpVector, 13.5, 6, 1.5);
	// the jib, with a collar of hull plate at its heel
	const FVector Root = Heel + FVector(13, 0, 62);
	M.Pole(Grey, Root, Tip, 9.5, 6, 10, White, 3);
	M.Block(Plate, Heel + FVector(8, 0, 58), FVector(15, 17, 13), FTint(.58f, .34f, .18f), 2);
	for (const double T : { .18, .5, .93 }) M.Coil(FMath::Lerp(Root, Tip, T), Tip - Root, 9.6 - 3.3 * T, 4, 1.2);
	M.Rope(Head - FVector(0, 0, 14), Tip + FVector(-5, 0, 7), 0, 1.8);
	M.Rope(Head - FVector(0, 0, 22), FMath::Lerp(Root, Tip, .5) + FVector(0, 0, 8), 0, 1.4);
	for (const double Y : { 262., 560. })
	{
		M.Rope(Head - FVector(0, 0, 10), FVector(-716, Y, DeckTop + 66), 5, 1.7);
		M.Coil(FVector(-716, Y, DeckTop + 60), FVector::RightVector, 15, 3, 1.5);
	}
	M.Coil(Head - FVector(0, 0, 14), FVector::UpVector, 9.6, 6, 1.5);
	M.Lathe(Copper, { { 8, 0 }, { 11, 3 }, { 9, 9 }, { .05, 22 } }, 12, White, FTransform(Head - FVector(0, 0, 1)));
	// its fall: winch, heel, tip, load
	const double Ground = Rise(ESite::Depot, WinchX, WinchY);
	const FVector Drum(WinchX - 7, WinchY, Ground + 92), Turn(-262, 352, DeckTop + 44);
	M.Rope(Drum, Turn, 3, 1.5);
	M.Rope(Turn, Root + FVector(6, 0, 15), 0, 1.5);
	M.Rope(Root + FVector(6, 0, 15), Tip + FVector(4, 0, 2), 4, 1.5);
	M.Pole(Grey, FVector(-330, 352, DeckTop + 30), FVector(-246, 352, DeckTop + 42), 6, 5, 8, Dim(White, .85f));
	for (const FVector& P : { Turn, Tip + FVector(2, 0, -6) }) M.Lathe(Iron, { { 4, -4 }, { 11, -4 }, { 8, 0 }, { 11, 4 }, { 4, 4 } }, 14, White, FTransform(Axlewise, P));
	const FVector Hook(Tip.X + 8, Tip.Y, 498);
	for (const double Y : { -4., 4. }) M.Rope(Tip + FVector(8, Y, -10), Hook + FVector(0, Y, 24), 0, 1.5);
	Salvage(M, FTransform(Hook) * M.Site);

	// The crew's colours at the masthead: a hook, and a load under it
	M.Put(FVector::ZeroVector);
	const FVector Arm = Head - FVector(0, 0, 34);
	M.Pole(Warm, Arm + FVector(0, 10, 0), Arm + FVector(0, -88, 7), 3.4, 2.6, 7, White, 1);
	M.Put(Arm + FVector(0, -48, 0));
	M.Banner(70, 150, Gold, {
		{ { { -4, -24 }, { 4, -24 }, { 4, -62 }, { -4, -62 } }, Char }, { { { 4, -56 }, { 18, -66 }, { 14, -84 }, { 6, -74 } }, Char },
		{ { { 14, -84 }, { -2, -94 }, { -4, -84 }, { 6, -76 } }, Char }, { { { -2, -94 }, { -18, -82 }, { -11, -76 }, { -3, -83 } }, Char },
		{ { { -20, -106 }, { 20, -106 }, { 20, -116 }, { -20, -116 } }, Rust } }, .38f);

	// The winch on the ground, worn bright where two people lean on it
	M.Stand(WinchX, WinchY, 0);
	for (const double S : { -1., 1. })
	{
		M.Block(Grey, FVector(0, S * 37, 4), FVector(60, 7, 8), Dim(White, .8f), 1.5);
		for (const double E : { -1., 1. }) M.Pole(Grey, FVector(E * 46, S * 37, 6), FVector(E * 4, S * 35, 106), 6, 5, 8, Dim(White, M.Roll(.8f, .95f)));
		M.Block(Iron, FVector(0, S * 35, 92), FVector(10, 7, 9), White, 1);
		M.Coil(FVector(0, S * 35.5, 103), FVector::RightVector, 9, 3, 1.1);
		M.Pole(Iron, FVector(0, S * 40, 92), FVector(0, S * 58, 92), 2.2, 2.2, 7, White);
		M.Pole(Iron, FVector(0, S * 57, 92), FVector(0, S * 57, 92) + FVector(20, 0, S * 30), 2, 1.8, 7, White);
		M.Pole(Leather, FVector(20, S * 57, 92 + S * 30), FVector(20, S * 82, 92 + S * 30), 2.6, 2.4, 8, White);
		M.Lathe(Warm, { { .05, -2 }, { 20, -2 }, { 20, 2 }, { .05, 2 } }, 16, Dim(White, .85f), FTransform(Axlewise, FVector(0, S * 25, 92)));
	}
	M.Lathe(Cord, { { 11, -23 }, { 14, -19 }, { 12.5, -10 }, { 14.5, 0 }, { 13, 9 }, { 14, 18 }, { 11, 23 } }, 16, White, FTransform(Axlewise, FVector(0, 0, 92)));
	for (int32 K = 0; K < 12; ++K) { const FQuat Q = About(FVector::RightVector, 30 * K); M.Block(Copper, FVector(0, 30, 92) + Q.RotateVector(FVector(17, 0, 0)), FVector(3, 1.4, 2), White, .3, Q); } // ratchet
	M.Block(Grey, FVector(0, 0, 18), FVector(5, 36, 5), Dim(White, .8f), 1);
}

/** The body of an Old-World freight hauler, set down where the road is dry and lived in since. Its door faces the yard. */
void MakeHauler(FCraft& M)
{
	M.Use(HaulerFrame());
	M.Floor = M.At.GetLocation().Z;
	M.Damp = .34f;
	const FTint Paint(.34f, .52f, .48f), Old(.28f, .43f, .40f);
	const double X = HaulerX, Y = HaulerY, Low = 26, High = HaulerTop;
	const double Mid = (Low + High) / 2, Tall = (High - Low) / 2;
	M.Block(Plate, FVector(-X + 3, 0, Mid), FVector(3, Y - 2, Tall), Old, 1);
	for (const double S : { -1., 1. }) M.Block(Plate, FVector(0, S * (Y - 3), Mid), FVector(X - 4, 3, Tall), Dim(Paint, S < 0 ? 1.f : .85f), 1);
	M.Block(Plate, FVector(X - 4, (-Y - 38) / 2, Mid), FVector(3, (Y - 38) / 2, Tall), Paint, 1);          // either side of the door
	M.Block(Plate, FVector(X - 4, (Y + 62) / 2, Mid), FVector(3, (Y - 62) / 2, Tall), Dim(Paint, .94f), 1);
	M.Block(Plate, FVector(X - 4, 12, High - 13), FVector(3, 52, 13), Paint, 1);
	M.Block(Concrete, FVector(X - 46, 12, Mid), FVector(2, 56, Tall - 4), FTint(.05f, .045f, .04f), .2);          // the dark inside
	M.Block(Plate, FVector(0, 0, Low), FVector(X, Y, 7), FTint(.34f, .22f, .15f), 2);
	M.Block(Plate, FVector(0, 0, High + 3), FVector(X + 5, Y + 5, 4), Dim(Paint, .9f), 2);
	for (double R = -Y + 4; R <= Y; R += (2 * Y - 8) / 9) // pressed ribs
	{
		if (R > -42 && R < 66) continue;
		M.Block(Plate, FVector(X, R, Mid), FVector(3.5, 4, Tall), Dim(Paint, M.Roll(.85f, 1.1f)), 1.2);
	}
	for (const double S : { -1., 1. }) for (double R = -X + 8; R <= X; R += (2 * X - 12) / 4) M.Block(Plate, FVector(R, S * Y, Mid), FVector(4, 3.5, Tall), Dim(Paint, M.Roll(.8f, 1.05f)), 1.2);
	M.Block(Plate, FVector(X + 1.5, -Y * .58, 168), FVector(1, 58, 12), FTint(.92f, .60f, .22f), .4); // a freight line's stripe
	for (const double R : { -.68, .68 }) // it rests on sleepers now
		for (const double E : { -1., 1. }) M.Block(Grey, FVector(E * X * .72, R * Y, 2), FVector(17, 30, 19), Dim(White, M.Roll(.6f, .8f)), 2);
	M.Block(Grey, FVector(X + 34, 12, 4), FVector(24, 46, 12), Dim(White, .85f), 1.5);  // the step
	M.Block(Warm, FVector(X + 1, 12, High - 29), FVector(3, 58, 3.5), White, 1);
	const FTint Cover = Dim(White, .95f);
	M.Sheet(&Red, 10, 9, FVector::ForwardVector, Cover, [&](const double U, const double V) // a curtain drawn half across
	{
		const double Gather = 1 - .42 * FMath::Sin(V * UE_DOUBLE_PI * .9) * .6;
		return FVector(X + 1 + 4.5 * FMath::Sin(U * 27) * (.5 + .5 * V), 64 - 62 * U * Gather, High - 29 - 158 * V + 3 * FMath::Sin(U * 9));
	});
	M.Coil(FVector(X + 2, 44, 128), FVector(0, .2, 1), 9, 2, 1);
	// A lean-to of patched cloth off its near end, and washing in the shade of the deck
	const auto Lean = [&](const double U, const double V) { return FVector(FMath::Lerp(X - 2, X + 118, V), FMath::Lerp(-Y + 4, -42., U), FMath::Lerp(High + 2, High - 36, V) - 9 * FMath::Sin(V * UE_DOUBLE_PI) * (.5 + .5 * FMath::Sin(U * UE_DOUBLE_PI))); };
	M.Sheet(nullptr, 9, 7, FVector::UpVector, Cover, Lean);
	for (const double U : { 0., 1. })
	{
		const FVector Top = Lean(U, 1), Foot(Top.X + 4, Top.Y, 0);
		const double Down = WestReach::Feet(FVector2D(M.At.TransformPosition(Foot))).Z - M.At.GetLocation().Z;
		M.Pole(Grey, FVector(Foot.X, Foot.Y, Down - 30), Top + FVector(0, 0, 12), 4.6, 3.6, 8, Dim(White, .9f), 1.5);
		M.Coil(Top, FVector::UpVector, 5, 4, .9);
		M.Rope(Top + FVector(0, 0, 8), FVector(X - 2, Top.Y, High + 4), 0, .9);
	}
	TrailMark(M, Concrete, Dim(Cream, .9f), 42, .7, FTransform(FVector(X + .2, 134, 96))); // where the crew sleeps when it is home
}

void MakeShelter(FCraft& M)
{
	// Cloth stretched off the fallen span
	const auto Canopy = [](const double U, const double V)
	{
		return FVector(FMath::Lerp(-274., AwningX + 8, V), FMath::Lerp(AwningY[0] - 12., AwningY[1] + 12., U),
			FMath::Lerp(FMath::Lerp(264., 232., U), FMath::Lerp(228., 222., U), V) - 11 * FMath::Sin(UE_DOUBLE_PI * V) * (.55 + .45 * FMath::Sin(UE_DOUBLE_PI * U)) + 1.5 * FMath::Sin(U * 21) * FMath::Sin(UE_DOUBLE_PI * V));
	};
	M.Put(FVector::ZeroVector);
	M.Sheet(nullptr, 14, 9, FVector::UpVector, Dim(White, .95f), Canopy);
	const FTint Dyes[] = { Rust, Cream, Lake, Gold };
	for (int32 F = 0; F < 9; ++F) // the valance. Only these move
		M.Grid(Sway, 2, 4, false, [&](const int32 I, const int32 J)
		{
			const double Down = J / 4., Taper = J < 3 ? 1 - .06 * J : .15;
			const FTint& D = Dyes[(F * 3) % 4];
			FPoint Q;
			Q.P = Canopy((F + .5 + (I - 1) * .44 * Taper) / 9, 1) + FVector(1, 0, 1 - (18 + 4 * (F % 2)) * Down);
			Q.N = Q.Out = FVector::ForwardVector;
			Q.UV = FVector2D(.704 + .02 * I, .72 + .018 * F + .02 * Down);
			Q.C = FTint(D.R, D.G, D.B, float(.26 * Down));
			return Q;
		});
	for (const double Y : AwningY)
	{
		const double Foot = Rise(ESite::Depot, AwningX, Y);
		M.Pole(Grey, FVector(AwningX, Y, Foot - 35), FVector(AwningX, Y, 236), 5.4, 4.2, 9, Dim(White, .9f), 2);
		M.Coil(FVector(AwningX, Y, 222), FVector::UpVector, 6, 5, 1);
		M.Rope(FVector(AwningX, Y, 230), FVector(-276, Y, Y == AwningY[0] ? 268 : 236), 2, 1.2);
		M.Rope(FVector(-272, Y, Y == AwningY[0] ? 262 : 230), FVector(-264, Y, RampTop(Y) - 20), 0, 1.2);
	}
	M.Pole(Grey, FVector(AwningX + 2, AwningY[0] - 16, 226), FVector(AwningX + 2, AwningY[1] + 16, 221), 3.6, 3.2, 8, White, 2);

	// A cot where the slab keeps the rain off, made up for somebody who has not come back
	M.Stand(CotX, CotY, 4);
	for (const double X : { -1., 1. }) for (const double Y : { -1., 1. }) M.Pole(Grey, FVector(X * 29, Y * 82, -16), FVector(X * 28, Y * 80, 46), 3, 2.6, 7, Dim(White, .85f));
	for (const double X : { -1., 1. }) M.Pole(Warm, FVector(X * 29, -92, 36), FVector(X * 29, 92, 36), 2.8, 2.6, 7, White);
	M.Block(Leather, FVector(0, 0, 37), FVector(27, 80, 2), Dim(White, .9f), 1);
	M.Sheet(&Teal, 8, 10, FVector::UpVector, White, [](const double U, const double V) { const double Y = FMath::Lerp(-80., 34., V), X = U * 2 - 1; return FVector(X * 33, Y, 44.5 - 15 * FMath::Pow(FMath::Abs(X), 7) + 1.4 * FMath::Sin(V * 17 + X * 2)); });
	M.Tube(Ochre, { FVector(-22, 62, 46), FVector(0, 62.5, 46), FVector(22, 62, 46) }, { 8.5, 9, 8.3 }, 12, White);
	for (const double X : { -12., 12. }) M.Coil(FVector(X, 62, 46), FVector::ForwardVector, 9.4, 2, .6, Leather);

	// A supper fire, out in the open where the smoke can leave
	M.Stand(FireX, FireY);
	M.Damp = .15f;
	for (int32 K = 0; K < 9; ++K)
	{
		const double A = 40 * K + M.Roll(-5, 5);
		M.Block(Concrete, FRotator(0, A, 0).Vector() * 31 + FVector(0, 0, 4), FVector(M.Roll(6, 8), M.Roll(8, 10), M.Roll(7, 10)), Dim(Broken, M.Roll(.6f, .95f)), 2.2, FRotator(M.Roll(-8, 8), A, M.Roll(-8, 8)).Quaternion());
	}
	M.Lathe(Concrete, { { 29, -2 }, { 25, 1.5 }, { 14, 4 }, { .05, 5 } }, 14, Dim(Soot, .7f));
	M.Lathe(Glow, { { 11, 3.4 }, { 8, 6 }, { .05, 7.4 } }, 11, Dim(Hot, .55f));
	for (int32 K = 0; K < 5; ++K) { const FVector D = FRotator(0, 72 * K + 20, 0).Vector(); M.Pole(Grey, D * 24 + FVector(0, 0, 5), D * 2 + FVector(0, 0, 10), 3.1, 2.3, 7, FTint(.17f, .15f, .14f)); }
	for (const double S : { -1., 1. }) { M.Pole(Iron, FVector(0, S * 38, -14), FVector(0, S * 37, 74), 1.5, 1.3, 6, White); M.Coil(FVector(0, S * 37, 74), FVector::ForwardVector, 2.6, 1, .8, Iron); }
	M.Pole(Iron, FVector(0, -44, 76), FVector(0, 44, 76), 1.3, 1.3, 6, White);
	M.Pole(Iron, FVector(0, 3, 50), FVector(0, 3, 76), .6, .6, 5, White);
	M.Lathe(Copper, { { .05, 24 }, { 9, 24.5 }, { 14, 30 }, { 14.6, 37 }, { 12, 45 }, { 12.6, 46 }, { 11, 46 }, { 10, 38 }, { .05, 37 } }, 16, Dim(White, .7f), FTransform(FVector(0, 3, 0)));
	M.Tube(Iron, { FVector(0, -10, 44), FVector(0, -6, 52), FVector(0, 3, 55), FVector(0, 12, 52), FVector(0, 16, 44) }, { .7 }, 6, White);

	// Half a log to sit on, with a cup left at each end
	M.Stand(BenchX, BenchY, BenchYaw);
	for (const double X : { -44., 44. }) M.Block(Concrete, FVector(X, 0, 2), FVector(9, 15, 11), Dim(Broken, M.Roll(.65f, .85f)), 2.2);
	M.Tube(Grey, { FVector(-66, 0, 22), FVector(-20, .6, 22), FVector(22, -.4, 22), FVector(66, 0, 22) }, { 13.6, 14, 13.8, 13.2 }, 11, Dim(White, .78f));
	M.Block(Warm, FVector(0, 0, 35), FVector(67, 15, 2), Dim(White, .9f), .9);
	M.Sheet(&Ochre, 7, 6, FVector::UpVector, White, [](const double U, const double V) { const double Y = V * 2 - 1; return FVector(-34 + 32 * U, Y * 19, 38 - 13 * FMath::Pow(FMath::Abs(Y), 6)); });
	for (const double X : { 30., 54. }) M.Lathe(Clay, { { 2.8, 0 }, { 3.7, 2 }, { 4, 8 }, { 3.4, 8 }, { 3.1, 2 }, { .05, 2 } }, 10, X > 40 ? White : FTint(.5f, .6f, .58f), FTransform(FVector(X, X > 40 ? 4 : -4, 37)));

	// Hull plate, sorted and stood on edge against the first pier
	M.Stand(-408, 300, 0);
	for (int32 K = 0; K < 5; ++K)
		M.Block(K == 1 ? Copper : K == 3 ? Enamel : Plate, FVector(10 + 8.5 * K, -14 + 9 * (K % 3), 52 - 6 * K), FVector(1.5, 44 - 5 * K, 54 - 6 * K), K == 0 ? FTint(.62f, .34f, .17f) : K == 2 ? FTint(.78f, .74f, .64f) : K == 4 ? FTint(.30f, .48f, .47f) : White, .8, About(FVector::RightVector, -13 - 1.5 * K));
	for (int32 K = 0; K < 3; ++K) M.Coil(FVector(44 + 3 * K, 70 - 7 * K, 4 + 5 * K), FVector(.1, 0, 1), 23 - 2 * K, 3, 1.5, K == 1 ? Wire : Cord);
}

/** The shift board: who went out, who came home. Its face is a hand's width behind the middle of the yard, so the spot itself stays free. */
void MakeRoster(FCraft& M)
{
	M.Put(FVector::ZeroVector);
	M.Floor = M.At.GetLocation().Z;
	for (const double Y : RosterPosts)
	{
		M.Pole(Grey, FVector(RosterX, Y, -45), FVector(RosterX, Y, 186), 5, 4.3, 9, Dim(White, .92f), 1);
		for (const double Z : { 99., 157. }) M.Coil(FVector(RosterX, Y, Z), FVector::UpVector, 5.6, 4, .9);
		for (int32 K = 0; K < 3; ++K) { const FVector D = FRotator(0, 120 * K + Y, 0).Vector(); M.Block(Concrete, FVector(RosterX, Y, 1) + D * 11, FVector(7, 9, 6), Dim(Broken, M.Roll(.6f, .9f)), 2, FRotator(M.Roll(-9, 9), 120 * K + Y, 0).Quaternion()); }
	}
	// four boards, and a little roof of hull plate over them
	for (int32 K = 0; K < 4; ++K) M.Block(K == 2 ? Grey : Warm, FVector(RosterX + 8, M.Roll(-1, 1), 101 + 18.4 * K), FVector(1.8, 48, 8.9), Dim(White, M.Roll(.66f, .82f)), .7);
	for (const double S : { -1., 1. }) M.Block(Plate, FVector(RosterX + 2 + S * 15, 0, 191 - S * 2), FVector(18, 62, 1.3), S > 0 ? FTint(.34f, .52f, .48f) : FTint(.62f, .34f, .17f), .5, About(FVector::RightVector, S * 24));
	M.Pole(Warm, FVector(RosterX + 2, -64, 196), FVector(RosterX + 2, 64, 196), 3.2, 3, 8, White);
	M.Block(Carved, FVector(RosterX + 10.6, 0, 168), FVector(1.6, 47, 5.5), White, .6);

	// Name tags on pegs, three to a shift. Home is a knot of thread, and one whole shift has none
	const double Face = RosterX + 10.2;
	const FBand* Threads[] = { &Teal, &Ochre, &Red };
	for (int32 Row = 0; Row < 4; ++Row)
	{
		const bool bLost = Row == 1;
		const double Z = 155 - 15.5 * Row;
		M.Block(Carved, FVector(Face, 30, Z), FVector(.5, 12, 5), Dim(White, .9f), .3); // the shift's own sign
		if (Row == 0) M.Block(Copper, FVector(Face + .8, 30, Z), FVector(.4, 7, 1), White, .2);
		if (Row == 2) for (const double S : { -1., 1. }) M.Block(Enamel, FVector(Face + .8, 30 + S * 4, Z), FVector(.4, 2.4, 2.4), FTint(.25f, .75f, .72f), .2, About(FVector::ForwardVector, 45));
		if (Row == 3) for (const double S : { -1., 0., 1. }) M.Block(Iron, FVector(Face + .8, 30 + S * 5, Z), FVector(.4, .8, 3), Dim(White, .6f), .2);
		for (int32 K = 0; K < 3; ++K)
		{
			const double Y = 9 - 14.5 * K;
			M.Pole(Iron, FVector(Face - 1, Y, Z + 5), FVector(Face + 4, Y, Z + 5.8), .55, .5, 5, White);
			if (Row == 3 && K == 2) continue; // never hung up again
			M.Block(Leather, FVector(Face + 1.6, Y, Z - .6), FVector(.5, 5.2, 4.7), Dim(White, M.Roll(.75f, 1.15f)), .5, About(FVector::ForwardVector, M.Roll(-7, 7)));
			for (int32 L = 0; L < 2; ++L) M.Block(Iron, FVector(Face + 2.3, Y + M.Roll(-.6f, .6f), Z + .4 - 2.6 * L), FVector(.15, M.Roll(2.2f, 3.8f), .35), Dim(White, .35f), .1);
			if (!bLost) M.Coil(FVector(Face + 2.7, Y, Z + 4.6), FVector::ForwardVector, 1.5, 2, .5, *Threads[(Row + K) % 3]);
		}
	}
	// The lost shift signs with its trail mark, and left a spare of the buckle Nell makes for its harness
	TrailMark(M, Concrete, Cream, 10.5, .5, FTransform(FVector(Face + .8, 30, 134.4)));
	CrewBuckle(M, FVector(Face + 2.2, -40, 139), .72);
	M.Block(Red, FVector(Face + .9, -12, 131.4), FVector(.3, 24, .9), White, .1);

	// Burnt large into the bottom board too, for anybody reading from the road
	M.Block(Warm, FVector(RosterX + 8, 0, 79), FVector(1.8, 48, 11.5), Dim(White, .62f), .7);
	TrailMark(M, Concrete, Cream, 20, .6, FTransform(FVector(RosterX + 10.2, 30, 69)));
	// A ledge for the chalk
	M.Block(Warm, FVector(RosterX + 13, -18, 92), FVector(6, 27, 1.3), White, .5);
	for (const double Y : { -30., -24., -9. }) M.Pole(Concrete, FVector(RosterX + 13, Y, 94.3), FVector(RosterX + 15, Y + 5, 94.3), .9, .8, 6, Y < -25 ? Cream : FTint(.9f, .5f, .3f));
	M.Rope(FVector(RosterX + 9, 47, 176), FVector(RosterX + 9, 50, 131), 0, .5);
	M.Ball(Copper, FVector(RosterX + 9, 50, 128), 3.6, Dim(White, .9f)); // rung when a cart comes in
}

// ---------------------------------------------------------------- the lost cart

void MakeCart(FCraft& M)
{
	const FTransform Cart = CartFrame();
	M.Use(Cart);
	// Two long timbers, cross members, and the axle that gave way
	for (const double S : { -1., 1. })
	{
		M.Block(Grey, FVector(-10, S * 31, 68), FVector(122, 5, 5.5), Dim(White, S < 0 ? .78f : .9f), 1);
		M.Block(Iron, FVector(112.5, S * 31, 68), FVector(1.3, 6, 6.5), White, .4);
	}
	for (const double X : { -118., -62., -6., 62., 104. }) M.Block(Grey, FVector(X, 0, 60), FVector(5, 50, 4), Dim(White, .72f), .8);
	M.Pole(Iron, FVector(-62, -60, 43), FVector(-62, 30, 42), 3.2, 3.2, 9, White);
	M.Pole(Iron, FVector(-62, 30, 42), FVector(-54, 57, 30), 3.2, 2.2, 9, FTint(.7f, .45f, .3f)); // sheared
	M.Pole(Iron, FVector(62, -58, 32), FVector(62, 58, 32), 2.8, 2.8, 9, White);
	for (const double S : { -1., 1. }) { M.Block(Iron, FVector(-62, S * 31, 53), FVector(20, 3.4, 4), White, .5); M.Block(Iron, FVector(62, S * 31, 47), FVector(8, 3.4, 16), White, .5); }
	SpokedWheel(M, FTransform(About(FVector::RightVector, 20), FVector(-62, -62, 43)), 43, 0);
	for (const double S : { -1., 1. }) SpokedWheel(M, FTransform(About(FVector::RightVector, 40 * S), FVector(62, S * 60, 32)), 32, 0);

	// Planks. Somebody has already been back for the good ones
	for (int32 K = 0; K < 6; ++K)
	{
		const double Y = -43 + 17.2 * K, Back = K == 2 ? -38 : K == 5 ? -92 : -130 + M.Roll(0, 4), Front = K == 4 ? 46 : 110 - M.Roll(0, 4);
		M.Block(K == 3 ? Warm : Grey, FVector((Back + Front) / 2, Y, 75), FVector((Front - Back) / 2, 8.2, 1.9), Dim(White, M.Roll(.76f, 1.f)), .6);
		for (const double X : { -118., -6., 104. }) if (X > Back && X < Front) for (const double O : { -4.5, 4.5 }) M.Block(Iron, FVector(X, Y + O, 77), FVector(.9, .9, .3), White, .1);
	}
	// Sides: whole on the high side, torn off on the low one
	const double Posts[] = { -124, -60, 4 };
	for (const double X : Posts) for (const double S : { -1., 1. })
	{
		if (S > 0 && X < -100) continue;
		M.Pole(Warm, FVector(X, S * 50, 58), FVector(X + M.Roll(-1, 1), S * 51, 112), 2.7, 2.2, 7, Dim(White, M.Roll(.75f, .95f)));
		M.Block(Iron, FVector(X, S * 52.5, 68), FVector(3.6, 1.2, 4.5), White, .4);
	}
	for (int32 K = 0; K < 2; ++K) M.Block(Warm, FVector(-60, -46.6, 88 + 15 * K), FVector(68, 1.7, 6.6), Dim(White, .8f + .1f * K), .6);
	M.Block(Warm, FVector(-22, 46.6, 88), FVector(30, 1.7, 6.6), Dim(White, .8f), .6, About(FVector::RightVector, 9));
	TrailMark(M, Concrete, Cream, 25, .5, FTransform(About(FVector::UpVector, -90), FVector(-60, -48.8, 84))); // on the uphill board, where the path comes past

	// Hoops for a cover. Two still stand and keep a torn length of it between them
	const auto Hoop = [](const double X, const double A) { return FVector(X, FMath::Cos(A) * 51, 104 + FMath::Sin(A) * 74); };
	for (const double X : { -124., -60. })
	{
		TArray<FVector> Path;
		for (int32 K = 0; K <= 12; ++K) Path.Add(Hoop(X, UE_DOUBLE_PI * K / 12));
		M.Tube(Warm, Path, { 2, 1.8 }, 7, Dim(White, .9f));
	}
	TArray<FVector> Snapped;
	for (int32 K = 0; K <= 5; ++K) Snapped.Add(Hoop(4 + K * K * .9, UE_DOUBLE_PI * (1 - K / 12.)));
	M.Tube(Warm, Snapped, { 2, 1.9, 1.8, 1.7, 1.5, .8 }, 7, Dim(White, .9f));
	M.Sheet(&Ochre, 10, 16, FVector(0, 0, 1), White, [&](const double U, const double V)
	{
		const double Tear = .10 * FMath::Sin(U * 13) + .07 * FMath::Sin(U * 31 + 1), A = UE_DOUBLE_PI * (1.02 - V * (.80 + Tear));
		const FVector P = Hoop(FMath::Lerp(-129., -52., U), A), Sag(0, -FMath::Cos(A) * 8 * FMath::Sin(U * UE_DOUBLE_PI), -11 * FMath::Sin(U * UE_DOUBLE_PI) * FMath::Sin(A));
		return P + Sag + FVector(0, FMath::Cos(A), FMath::Sin(A)) * 2.2;
	});

	// The tongue, run up into the air, and the bar the harness was still tied to
	M.Pole(Warm, FVector(56, 0, 62), CartTongue, 5.4, 4, 9, White, 1.5);
	M.Pole(Grey, FVector(92, -28, 64), FMath::Lerp(FVector(56, 0, 62), CartTongue, .6), 3, 2.8, 7, Dim(White, .85f));
	M.Pole(Grey, FVector(92, 28, 64), FMath::Lerp(FVector(56, 0, 62), CartTongue, .6), 3, 2.8, 7, Dim(White, .85f));
	M.Lathe(Iron, { { 3.6, -7 }, { 5, -6 }, { 5, 5 }, { 3.6, 6 } }, 12, White, FTransform(Endwise, CartTongue - FVector(8, 0, 0)));

	// ---- the harness itself, hanging plumb from the bar, its buckle at chest height in the middle of the clearing
	M.Put(FVector::ZeroVector);
	const double Bar = CartBar;
	M.Pole(Warm, FVector(-4, -44, Bar + 1), FVector(-4, 44, Bar - 2), 2.8, 2.6, 8, White);
	M.Coil(FVector(-4, 0, Bar), FVector::RightVector, 4.6, 6, 1);
	for (const double S : { -1., 1. }) M.Lathe(Copper, { { 2.6, -2 }, { 3.5, -1.6 }, { 3.5, 1.6 }, { 2.6, 2 } }, 10, Forge, FTransform(Axlewise, FVector(-4, S * 40, Bar - 1)));
	const double Chest = CartBuckle;
	for (const double S : { -1., 1. })
	{
		// shoulder straps to the buckle, then the girth, left hanging open
		const TArray<FVector> Strap = { FVector(-1, S * 30, Bar + 3), FVector(.5, S * 30, Bar - 6), FVector(1, S * 19, Chest + 14), FVector(1, S * 8, Chest + 3) };
		for (const double Lay : { 0., 3.4 }) M.Tube(Leather, { Strap[0] + FVector(0, 0, Lay), Strap[1] + FVector(0, 0, Lay), Strap[2] + FVector(0, 0, Lay), Strap[3] + FVector(0, 0, Lay) }, { 2 }, 7, Dim(White, Lay > 0 ? 1.05f : .85f));
		M.Tube(Leather, { FVector(.5, S * 8, Chest - 3), FVector(1, S * 21, Chest - 15), FVector(0, S * 25, Chest - 33), FVector(-2, S * 19, Chest - (S > 0 ? 52 : 44)) }, { 1.9, 1.9, 1.8, 1.4 }, 7, Dim(White, .8f));
		M.Lathe(Copper, { { 2.4, -1.4 }, { 3.2, -1 }, { 3.2, 1 }, { 2.4, 1.4 } }, 10, Forge, FTransform(About(FVector::ForwardVector, S * 35) * Axlewise, FVector(1, S * 19.5, Chest + 15)));
	}
	M.Sheet(&Red, 4, 8, FVector::ForwardVector, White, [&](const double U, const double V) { return FVector(-1.6 + 1.2 * FMath::Sin(V * 7 + U * 3), (U - .5) * (19 - 9 * V), Chest - 3 - 30 * V - 4 * FMath::Abs(U - .5) * V); }); // the pad behind it
	CrewBuckle(M, FVector(2.6, 0, Chest), 1.15);

	// ---- what it shed on the way down
	M.Stand(WheelSpot.X, WheelSpot.Y, 35);
	{
		// The wheel that broke, flat in the flowers with a stone under one side
		SpokedWheel(M, FTransform(About(FVector::ForwardVector, 81), FVector(0, 0, 13)), 43, 5);
		M.Block(Warm, FVector(62, 20, 3), FVector(15, 3.4, 3), Dim(White, .85f), .6, About(FVector::UpVector, 55));
		M.Block(Iron, FVector(75, -14, 2), FVector(21, 3.8, .7), FTint(.8f, .55f, .38f), .2, About(FVector::UpVector, -24));
	}
	for (int32 K = 0; K < 7; ++K) // planks and a side board
	{
		const FVector2D At[] = { { -150, 185 }, { -262, 150 }, { -310, 262 }, { -96, 332 }, { -205, 372 }, { -355, 120 }, { -60, 236 } };
		M.Stand(At[K].X, At[K].Y, M.Roll(0, 180));
		M.Block(K & 1 ? Warm : Grey, FVector(0, 0, 2.5), FVector(M.Roll(26, 62), 7.8, 1.9), Dim(White, M.Roll(.75f, 1.f)), .6, About(FVector::RightVector, M.Roll(-5, 5)));
	}
	// A bolt of cloth, run out down the slope
	const FBand* Bolts[] = { &Red, &Teal };
	for (int32 B = 0; B < 2; ++B)
	{
		const FVector2D From = B ? FVector2D(-285, 330) : FVector2D(-168, 262), Way = B ? FVector2D(.55, .84) : FVector2D(.28, .96);
		const double Long = B ? 105 : 150;
		M.Put(FVector::ZeroVector);
		const auto Lies = [&](const FVector2D& P, const double Up) { return FVector(P, Rise(ESite::Cart, P.X, P.Y) + Up); };
		const FVector2D Side(-Way.Y, Way.X);
		M.Sheet(Bolts[B], 6, 12, FVector::UpVector, White, [&](const double U, const double V)
		{
			const FVector2D P = From + Way * (Long * V) + Side * ((U - .5) * 44 + 7 * FMath::Sin(V * 4));
			return Lies(P, 5 + 3.2 * FMath::Sin(V * 15 + U * 2) * (1 - V * .5) + 1.2 * FMath::Sin(U * 11));
		});
		M.Tube(*Bolts[B], { Lies(From - Side * 24, 9), Lies(From, 9), Lies(From + Side * 24, 9) }, { 8.5, 9, 8.5 }, 12, White);
		M.Pole(Warm, Lies(From - Side * 29, 9), Lies(From + Side * 29, 9), 2, 2, 7, White);
	}
	// Seed grain, out of a split sack. It has started to sprout
	M.Stand(-102, 296);
	M.Lathe(Yarn, { { 46, -5 }, { 36, 1 }, { 22, 6 }, { 8, 9 }, { .05, 9.5 } }, 16, FTint(.86f, .62f, .30f));
	// Salvage nobody came back for
	M.Stand(-238, 292, 24);
	M.Lathe(Plate, { { 16, 0 }, { 21, 1 }, { 22, 11 }, { 16, 13 }, { 14, 7 }, { 16, 0 } }, 18, FTint(.78f, .74f, .64f), FTransform(About(FVector::ForwardVector, 16), FVector(0, 0, 2)));
	M.Coil(FVector(44, 22, 4), FVector::UpVector, 17, 4, 1.4, Wire);
	M.Block(Copper, FVector(-36, -14, 6), FVector(21, 15, 1.2), Dim(White, .9f), .5, FRotator(11, 20, 6).Quaternion());
}

// ---------------------------------------------------------------- the lookout

void MakeLookout(FCraft& M)
{
	const double Top = LookoutTop();
	const double X0 = Perch[0].X, X1 = Perch[1].X, Y0 = Perch[0].Y, Y1 = Perch[1].Y;
	M.Put(FVector::ZeroVector);
	// Floor on short posts, each cut to its own ground
	for (const double X : { X0 + 10, (X0 + X1) / 2, X1 - 10 })
		for (const double Y : { Y0 + 12, 0., Y1 - 12 })
			M.Pole(Grey, FVector(X, Y, Rise(ESite::Lookout, X, Y) - 30), FVector(X, Y, Top - 8), 7, 6.4, 9, Dim(White, M.Roll(.7f, .85f)));
	for (const double X : { X0 + 10, X1 - 10 }) M.Pole(Grey, FVector(X, Y0 - 9, Top - 11), FVector(X, Y1 + 9, Top - 10), 6, 5.6, 9, Dim(White, .85f));
	for (int32 K = 0; K < 15; ++K) M.Block(K % 5 == 3 ? Warm : Grey, FVector((X0 + X1) / 2 + M.Roll(-3, 3), FMath::Lerp(Y0 + 10, Y1 - 10, K / 14.), Top - 2.3), FVector((X1 - X0) / 2 + 2, 9.6, 2.3), Dim(White, M.Roll(.76f, 1.f)), .7);
	// Steps
	const FSteps S = LookoutSteps();
	for (int32 K = 1; K <= S.Count; ++K)
	{
		const double Y = Y1 + (K - .5) * StepDeep, Z = Top - K * S.Rise;
		M.Block(Grey, FVector(StepX, Y, Z - 3), FVector(StepHalf, StepDeep / 2 + 1.5, 3), Dim(White, M.Roll(.8f, 1.f)), 1);
		for (const double E : { -1., 1. }) { const double Foot = Rise(ESite::Lookout, StepX + E * (StepHalf - 9), Y); if (Z - 6 > Foot - 12) M.Pole(Grey, FVector(StepX + E * (StepHalf - 9), Y, Foot - 22), FVector(StepX + E * (StepHalf - 9), Y, Z - 5), 5, 4.6, 8, Dim(White, .75f)); }
	}
	// Rails to the front and the uphill end. A carved plank at the front one points back along the trail
	const auto Rail = [&](const FVector& A, const FVector& Z)
	{
		for (const double T : { 0., .5, 1. }) { const FVector P = FMath::Lerp(A, Z, T); M.Pole(Grey, P - FVector(0, 0, 12), P + FVector(0, 0, RailHigh), 4, 3.4, 8, Dim(White, .9f)); M.Coil(P + FVector(0, 0, RailHigh - 6), FVector::UpVector, 4.8, 4, .9); }
		M.Pole(Warm, A + FVector(0, 0, RailHigh - 3), Z + FVector(0, 0, RailHigh - 2), 3.4, 3.1, 8, White, 1.2);
		M.Rope(A + FVector(0, 0, 50), FMath::Lerp(A, Z, .5) + FVector(0, 0, 50), 6, 1.2);
		M.Rope(FMath::Lerp(A, Z, .5) + FVector(0, 0, 50), Z + FVector(0, 0, 50), 6, 1.2);
	};
	Rail(FVector(X1 - 5, Y0 + 5, Top), FVector(X1 - 5, Y1 - 5, Top));
	Rail(FVector(X1 - 5, Y0 + 5, Top), FVector(X0 + 5, Y0 + 5, Top));
	for (const double Face : { -1., 1. }) // read from the boards, or from the clearing below
	{
		const FTransform Side(About(FVector::UpVector, Face > 0 ? 0 : 180), FVector(X1 - 5 + Face * 5, 62, Top + 34));
		M.Block(Warm, Side.GetLocation() + FVector(0, 0, 21), FVector(1.5, 24, 25), Dim(White, .7f), .8);
		TrailMark(M, Concrete, Cream, 38, .6, FTransform(FVector(1.9, 0, 0)) * Side);
	}

	// Shade
	const auto Canopy = [&](const double U, const double V)
	{
		return FVector(FMath::Lerp(ShadeX[0] - 16., ShadeX[1] + 20., V), FMath::Lerp(-ShadeY - 14., ShadeY + 14., U),
			Top + FMath::Lerp(262., 222., V) - 12 * FMath::Sin(UE_DOUBLE_PI * V) * (.5 + .5 * FMath::Sin(UE_DOUBLE_PI * U)) + 1.5 * FMath::Sin(U * 21) * FMath::Sin(UE_DOUBLE_PI * V));
	};
	M.Sheet(nullptr, 14, 8, FVector::UpVector, Dim(White, .96f), Canopy);
	for (int32 E = 0; E < 2; ++E)
	{
		const double High = Top + (E ? 228 : 262);
		for (const double Y : { -ShadeY, ShadeY })
		{
			M.Pole(Grey, FVector(ShadeX[E], Y, Top - 14), FVector(ShadeX[E], Y, High + 8), 4.8, 3.8, 9, Dim(White, .92f), 1.5);
			M.Coil(FVector(ShadeX[E], Y, High - 4), FVector::UpVector, 5.4, 5, 1);
		}
		M.Pole(Grey, FVector(ShadeX[E], -ShadeY - 18, High - 2), FVector(ShadeX[E], ShadeY + 18, High - 2), 3.4, 3, 8, White, 1.5);
	}

	// A glass on a tripod, trained on the road
	const FVector Eye(X1 - 42, -52, Top + 128);
	for (int32 K = 0; K < 3; ++K) { const FVector D = FRotator(0, 120 * K + 30, 0).Vector(); M.Pole(Warm, Eye + D * 32 - FVector(0, 0, 128), Eye - FVector(0, 0, 7), 2.2, 1.6, 7, White); }
	M.Lathe(Copper, { { 4, -9 }, { 5, -7 }, { 5, -2 }, { .05, -1 } }, 12, White, FTransform(Eye));
	const FQuat Aim = FRotationMatrix::MakeFromZ(FVector(.985, -.06, -.16)).ToQuat();
	M.Lathe(Copper, { { .05, -33 }, { 3.4, -33 }, { 3.7, -30 }, { 2.9, -28 }, { 3.2, -6 }, { 4.2, -5 }, { 4.2, 14 }, { 5.2, 15 }, { 5.6, 33 }, { 6.4, 34 }, { 6.4, 38 }, { 5, 38 }, { 4.8, 33 }, { .05, 32 } }, 14, White, FTransform(Aim, Eye + FVector(0, 0, 5)));
	M.Coil(Eye + FVector(0, 0, 5) + Aim.RotateVector(FVector(0, 0, 4)), Aim.RotateVector(FVector::UpVector), 4.6, 5, .6, Leather);

	// Signal paddles, racked where a hand finds them without looking
	const FTint Dyes[] = { Rust, Gold, Lake, Cream };
	for (int32 K = 0; K < 4; ++K)
	{
		const FVector P(X0 + 42 + 29 * K, Y0 + 13, Top);
		M.Pole(Warm, P + FVector(0, 3, 2), P + FVector(0, -3, 78), 1.5, 1.4, 7, White);
		M.Lathe(Concrete, { { .05, -.8 }, { 12.5, -.8 }, { 12.5, .8 }, { .05, .8 } }, 18, Dyes[K], FTransform(Axlewise, P + FVector(0, -3.4, 88)));
		M.Lathe(Concrete, { { .05, -1.1 }, { 5, -1.1 }, { 5, 1.1 }, { .05, 1.1 } }, 12, Dyes[(K + 2) % 4], FTransform(Axlewise, P + FVector(0, -3.4, 88)));
	}
	// A blanket over the boards for the long watches
	M.Sheet(&Teal, 6, 8, FVector::UpVector, White, [&](const double U, const double V) { return FVector(X0 + 24 + 62 * U, -6 + 92 * V, Top + 1.3 + .7 * FMath::Sin(V * 11 + U * 5)); });
	M.Tube(Ochre, { FVector(X0 + 30, 96, Top + 8), FVector(X0 + 56, 97, Top + 8), FVector(X0 + 82, 96, Top + 8) }, { 7.5, 8, 7.4 }, 12, White);

	// ---- the signal mast, a pine with its branches off
	const double Foot = Rise(ESite::Lookout, MastX, MastY);
	const FVector Mast(MastX, MastY, 0);
	M.Put(FVector::ZeroVector);
	M.Floor = M.Site.GetLocation().Z + Foot;
	M.Tube(Grey, { Mast + FVector(0, 0, Foot - 50), Mast + FVector(1, 2, Foot + 300), Mast + FVector(-2, 0, Foot + 720), Mast + FVector(0, 0, Foot + MastHigh) }, { 16, 13.5, 11, 7 }, 12, Dim(White, .9f));
	for (int32 K = 0; K < 22; ++K) { const double Z = Foot + 60 + K * 47; const FVector D = FRotator(0, K & 1 ? 125 : -55, 0).Vector(); M.Pole(Iron, Mast + FVector(0, 0, Z), Mast + D * 27 + FVector(0, 0, Z + 2), 1.4, 1.3, 6, White); } // climbing irons
	for (int32 K = 0; K < 7; ++K) { const double A = 51 * K; M.Block(Concrete, Mast + FVector(0, 0, Foot + 2) + FRotator(0, A, 0).Vector() * 25, FVector(10, 12, 10), Dim(Broken, M.Roll(.55f, .85f)), 3, FRotator(M.Roll(-10, 10), A, 0).Quaternion()); }
	M.Block(Warm, Mast + FVector(14.5, 0, Foot + 150), FVector(1.8, 24, 32), Dim(White, .68f), .8);
	for (const double Z : { 126., 174. }) M.Coil(Mast + FVector(0, 0, Foot + Z), FVector::UpVector, 15.6, 2, 1);
	TrailMark(M, Concrete, Cream, 48, .7, FTransform(Mast + FVector(16.8, 0, Foot + 126)));

	// Flags sewn from whatever was to hand. The topmost is the lost crew's own
	struct FFlag { double Z, Side, Wide, Tall; };
	const FFlag Flags[] = { { MastHigh - 45, 1, 120, 165 }, { MastHigh - 235, -1, 92, 118 }, { MastHigh - 360, 1, 92, 118 } };
	for (int32 K = 0; K < 3; ++K)
	{
		const FFlag& F = Flags[K];
		const FVector Arm = Mast + FVector(0, 0, Foot + F.Z);
		M.Put(FVector::ZeroVector);
		M.Pole(Warm, Arm - FVector(0, F.Side * 18, 3), Arm + FVector(0, F.Side * (F.Wide + 26), 5), 4, 2.8, 8, White, 1.5);
		M.Coil(Arm, FVector::RightVector, 5.5, 5, 1.2);
		M.Rope(Arm + FVector(0, F.Side * (F.Wide + 18), 4), Arm + FVector(0, 0, 44), 0, 1.1);
		TArray<FCraft::FShape> Sewn;
		if (K == 0) SewMark(Sewn, -128, 104, Cream);
		if (K == 1) { Sewn.Add({ { { -27, -52 }, { 0, -84 }, { 27, -52 }, { 0, -20 } }, Gold }); Sewn.Add({ { { -12, -52 }, { 0, -66 }, { 12, -52 }, { 0, -38 } }, Lake }); }
		if (K == 2) for (int32 Bar = 0; Bar < 2; ++Bar) Sewn.Add({ { { -46, -30. - 34 * Bar }, { 46, -30. - 34 * Bar }, { 46, -46. - 34 * Bar }, { -46, -46. - 34 * Bar } }, Char });
		M.Put(Arm + FVector(0, F.Side * (F.Wide / 2 + 18), -2));
		M.Banner(F.Wide, F.Tall, K == 0 ? Rust : K == 1 ? Lake : Gold, Sewn, .42f);
	}
	M.Put(FVector::ZeroVector);
	M.Lathe(Copper, { { 6.5, 0 }, { 9, 3 }, { 7, 9 }, { .05, 20 } }, 12, White, FTransform(Mast + FVector(0, 0, Foot + MastHigh - 2)));
	// Small cloths down to the living pine and the far corner of the shade
	const FVector High = M.Site.TransformPosition(Mast + FVector(0, 0, Foot + MastHigh - 440));
	M.Garland(High, M.Site.TransformPosition(FVector(PineSpot.X + 32, PineSpot.Y - 28, Top + 420)), 34, 9, 1.7);
	M.Garland(M.Site.TransformPosition(Mast + FVector(0, 0, Foot + 330)), M.Site.TransformPosition(FVector(ShadeX[1], ShadeY, Top + 232)), 26, 8, 1.4);
}

// ---------------------------------------------------------------- along the road

/** A pole the crews tie cloth to at a bend, so the next one can find the road under the grass. */
void MakeWaypost(FCraft& M, const FTransform& Foot, const int32 Index)
{
	M.Use(Foot);
	M.Floor = Foot.GetLocation().Z;
	const double Lean = Index & 1 ? 13 : -9;
	M.Pole(Grey, FVector(0, 0, -45), FVector(Lean, 4, 214), 5.6, 4.2, 9, Dim(White, .88f), 2);
	for (int32 K = 0; K < 4; ++K) M.Block(Concrete, FRotator(0, 90 * K + 20, 0).Vector() * 15 + FVector(0, 0, 2), FVector(8, 11, 8), Dim(Broken, M.Roll(.6f, .9f)), 2.5, FRotator(M.Roll(-10, 10), 90 * K + 20, 0).Quaternion());
	M.Block(Warm, FVector(Lean * .8 + 5.5, 3, 168), FVector(1.6, 17, 21), Dim(White, .72f), .7);
	TrailMark(M, Concrete, Cream, 31, .5, FTransform(FVector(Lean * .8 + 7.4, 3, 152)));
	M.Coil(FVector(Lean * .9, 3.6, 194), FVector::UpVector, 5.4, 4, 1);
	const FTint Dyes[] = { Rust, Gold, Lake };
	for (int32 K = 0; K < 2; ++K)
	{
		M.Use(FTransform(FRotator(0, 35 - 70 * K, 0), FVector(Lean * .9, 4, 194)) * Foot);
		const FTint Dye = Dyes[(Index + K) % 3];
		M.Grid(Sway, 2, 6, false, [&](const int32 I, const int32 J)
		{
			const double Down = J / 6.;
			FPoint Q;
			Q.P = FVector(5 + 9 * Down, (I - 1) * (5.5 - 1.5 * Down), -58 * Down);
			Q.N = Q.Out = FVector::ForwardVector;
			Q.UV = FVector2D(.704 + .02 * I, .72 + .10 * Down);
			Q.C = FTint(Dye.R, Dye.G, Dye.B, float(.34 * Down));
			return Q;
		});
	}
}

/**
 * One bare wheel line pressed into the ground, in the ground's own earth. The edges dive under the turf, so it needs no exact border,
 * and it thins out and comes back along the way. Shift is how far it runs to the right of the path.
 */
void WheelLine(FCraft& M, const TArray<FStep>& Steps, const double Shift, const double Seed, const double Fade)
{
	if (Steps.Num() < 3) return;
	constexpr int32 NU = 6;
	const double Across[NU + 1] = { -1, -.62, -.30, 0, .30, .62, 1 }, Lift[NU + 1] = { -5, 2.0, 1.5, .8, 1.5, 2.0, -5 }, Bare[NU + 1] = { .34, .72, .95, 1, .95, .72, .34 };
	const double Long = Steps.Last().S;
	const auto Raw = [](const double V) { return FLinearColor::FromSRGBColor(FColor(uint8(FMath::Clamp(V, 0., 1.) * 255), 0, 0)).R; }; // the material reads the stored byte
	M.Use(FTransform::Identity);
	M.Grid(Earth, NU, Steps.Num() - 1, false, [&](const int32 I, const int32 J)
	{
		const FStep& Step = Steps[J];
		const double A = Step.S * .0061 + Seed, Here = .5 + .30 * FMath::Sin(A) + .28 * FMath::Sin(A * 2.7 + 1.3) + .1 * FMath::Sin(A * 7.1);
		const double Ends = FMath::Clamp(FMath::Min(Step.S, Long - Step.S) / Fade, 0., 1.), Worn = FMath::Clamp(Here * 2.6, 0., 1.) * Ends;
		const double Ragged = 1 + .22 * FMath::Sin(Step.S * .043 + Seed * 5 + I * 2.1) + .12 * FMath::Sin(Step.S * .117 + I);
		const double Side = Shift + 9 * FMath::Sin(Step.S * .0047 + Seed) + Across[I] * (16 + 15 * Worn) * Ragged;
		const FVector2D P = Step.P + FVector2D(-Step.Way.Y, Step.Way.X) * Side;
		FPoint Q;
		Q.P = WestReach::Feet(P) + FVector(0, 0, FMath::Lerp(-6., Lift[I], FMath::Clamp(Worn * 2.2, 0., 1.)));
		Q.UV = P / 250;
		Q.C = FTint(Raw(Bare[I] * (.55 + .45 * Worn)), 0, Raw(.20 * Worn * (1 - FMath::Abs(Across[I]))), 0);
		return Q;
	});
}
