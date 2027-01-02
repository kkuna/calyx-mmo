// Which plant grows where in the Emerald Reach, past the first region's own ground. Rules, not a list: see design/planting.md.
// EmeraldReach.cpp includes this inside its layout block, and scripts/reach_layout.py compiles the two together, so the game, the
// ground's colours and the offline checks cannot disagree. Pure maths with fixed seeds: the same plants on every machine, every start.
// Centimetres. X is east and Y is south. What is solid here (trunks, and boulders from 0.3 up) is in the navigation that was baked, so
// after changing a tree or a stone run check_navigation.py --bake. Grass, flowers, fern and brush need nothing.
namespace Reach
{
// ---- the water, the edge and the roads of the plan. The same points as scripts/world_plan_map.py
inline const FVector2D WildRiver[] = { { 5800, -34500 }, { 7200, -28500 }, { 4800, -22500 }, { 5500, -16500 }, { 3800, -10000 }, { 2700, -7200 }, { 2300, -6000 }, { 3000, -3600 }, { 3400, -1700 },
	{ 3300, -300 }, { 3200, 700 }, { 3300, 1700 }, { 3800, 2400 }, { 4700, 3000 }, { 6000, 3300 }, { 7400, 5800 }, { 7200, 10500 }, { 8400, 15000 }, { 8500, 18500 } };
inline const FVector2D WildLake[] = { { 4000, 18500 }, { 8000, 17000 }, { 12500, 18500 }, { 14000, 22000 }, { 10500, 25000 }, { 5500, 24500 }, { 3000, 21500 } };
inline const FVector2D WildEdge[] = { { -34500, -2000 }, { -30000, -13000 }, { -21500, -18500 }, { -9000, -15000 }, { 2000, -19000 }, { 12000, -17500 }, { 22500, -13000 }, { 30000, -4500 },
	{ 30500, 6000 }, { 23500, 12500 }, { 19000, 23500 }, { 6000, 28500 }, { -8000, 21500 }, { -21500, 19000 }, { -32500, 9500 } };
/** The paved ones. They are twice as wide as a trail. */
inline const FVector2D WildEastRoad[] = { { 1700, -2300 }, { 3400, -4400 }, { 8100, -5200 }, { 10800, -5300 }, { 15000, -3000 }, { 21500, 500 }, { 29000, 2200 }, { 34500, 3500 }, { 40000, 7000 } };
inline const FVector2D WildHighRoad[] = { { -9000, 200 }, { -10700, -300 }, { -16500, -2500 }, { -22500, -7500 }, { -26800, -15000 }, { -26200, -22500 }, { -22500, -28000 } };

/** A curve through the points, as the plan draws it. */
template <int32 N> struct FCurve
{
	static constexpr int32 Steps = 5, Most = N * Steps + 1;
	FVector2D Line[Most];
	int32 Count;
	bool bClosed;
	FCurve(const FVector2D (&Points)[N], const bool bInClosed) : Count((bInClosed ? N : N - 1) * Steps + 1), bClosed(bInClosed)
	{
		for (int32 K = 0; K < Count; ++K)
		{
			const int32 I = K / Steps;
			auto At = [&Points, this](const int32 J) { return bClosed ? Points[(J + N) % N] : Points[FMath::Clamp(J, 0, N - 1)]; };
			const FVector2D A = At(I - 1), B = At(I), C = At(I + 1), D = At(I + 2);
			const double T = double(K % Steps) / Steps;
			Line[K] = (B * 2 + (C - A) * T + (A * 2 - B * 5 + C * 4 - D) * (T * T) + (B * 3 - A - C * 3 + D) * (T * T * T)) * 0.5;
		}
	}
	/** Cm to it. A closed one gives less than zero inside. */
	float Distance(const FVector2D& P) const
	{
		double Best = 1e18;
		bool bInside = false;
		for (int32 K = 1; K < Count; ++K)
		{
			const FVector2D& A = Line[K - 1], & B = Line[K];
			const double DX = B.X - A.X, DY = B.Y - A.Y, X = P.X - A.X, Y = P.Y - A.Y, T = FMath::Clamp((X * DX + Y * DY) / (DX * DX + DY * DY), 0.0, 1.0);
			Best = FMath::Min(Best, FMath::Square(X - DX * T) + FMath::Square(Y - DY * T));
			if (bClosed && (A.Y > P.Y) != (B.Y > P.Y) && P.X < DX * Y / DY + A.X) bInside = !bInside;
		}
		Best = FMath::Sqrt(Best);
		return (float)(bInside ? -Best : Best);
	}
};

// ---- places the plants make room for
/** Where machines live, with the whole group, and what stands at each landmark. Nothing taller than a knee grows inside. Calyx.Planting.Clearings compares this with Placements.json. */
struct FClearing { float X, Y, Radius; };
inline const FClearing Clearings[] = {
	{ -18600, 11800, 1700 }, { -26200, 5800, 1700 }, { -13500, 900, 1250 }, { -12200, -2200, 950 }, { -25500, -6200, 1250 }, { -6000, -11900, 950 },
	{ 19300, -2700, 950 }, { 6300, -7700, 950 }, { 13300, -11600, 1600 }, { 28500, 2600, 1500 }, { 28800, 1500, 1350 },
	{ -5600, -9600, 1500 },                                                            // the Dish
	{ -22500, -7500, 1700 }, { -19700, -9760, 1500 }, { -25000, -5480, 900 },           // the Broken Overpass and its fallen span
	{ 13000, -12900, 950 }, { 29000, 2200, 1700 },                                      // the mast on Surveyor's Hill, the Aqueduct Gate
};
/** Lines from a road to a landmark or a herd. No tree stands on one. */
struct FSight { float AX, AY, BX, BY, Half; };
inline const FSight Sights[] = {
	{ 10800, -5300, 4300, 0, 700 },                                                     // the broken ring from the East road
	{ -1500, -3400, -5400, -9500, 900 }, { -16500, -2500, -5600, -9600, 500 },          // the Dish from the town and from the High road
	{ -14500, -1700, -22500, -7500, 1000 }, { -24500, 3500, -23000, -6800, 700 },       // the Overpass from the road and from the Meadow path
	{ 10800, -5300, 13000, -12900, 800 }, { 21500, 500, 13000, -12900, 600 },           // the mast from the East road
	{ 20000, -300, 29000, 2200, 1100 },                                                 // the Gate
	{ 3000, 12000, 8500, 19500, 1100 }, { 6200, 16500, 9500, 22500, 2200 }, { 13000, 15000, 9000, 21000, 1100 }, // the lake from its path
	{ -13400, 7200, -18600, 11800, 1300 }, { -23000, 5200, -26200, 5800, 1300 },        // the two herds
	{ 2900, -6500, 13000, -11500, 500 },
};
/** Smaller than a clearing: no tree, but everything low still grows. Round what stands at a landmark. */
struct FTreeless { float X, Y, Radius; };
inline const FTreeless Treeless[] = {
	// >>> landmarks, written by scripts/landmarks_build.py
	{ -25767, -4861, 950 }, { -25301, -5238, 950 }, { -24834, -5615, 950 }, { -24367, -5992, 950 },
	{ -23900, -6369, 950 }, { -23434, -6746, 950 }, { -22967, -7123, 950 }, { -22500, -7500, 950 },
	{ -22033, -7877, 950 }, { -21566, -8254, 950 }, { -21100, -8631, 950 }, { -20633, -9008, 950 },
	{ -20166, -9385, 950 }, { -19699, -9762, 950 }, { -19233, -10139, 950 }, { -26313, -4343, 900 },
	{ -26417, -3437, 700 }, { -27259, -3605, 800 }, { -17716, -11364, 800 }, { -18655, -10220, 900 },
	{ -26500, -5529, 500 }, { -25497, -6198, 1500 }, { -23939, -4666, 900 }, { 29857, 964, 900 },
	{ 30156, -301, 800 }, { 30455, -1566, 700 }, { 28858, 625, 1000 }, { 27691, 349, 1000 },
	{ 26391, 196, 900 }, { 25103, -6, 800 }, { 23803, -159, 700 }, { 29213, 3689, 900 },
	{ 28914, 4954, 800 }, { 28615, 6219, 700 }, { 28168, 3545, 1000 }, { 27001, 3269, 1000 },
	{ 25770, 2824, 900 }, { 24528, 2427, 800 }, { 23297, 1982, 700 },
	// <<< landmarks
};
/** A Seeker's eye on a road and a point of a landmark to be seen from there. Only the trees that reach into the line give way, so the wood stays a wood. */
struct FView { float AX, AY, AZ, BX, BY, BZ; };
inline const FView Views[] = {
	// >>> landmarks, written by scripts/landmarks_build.py
	{ -10700, -300, 1069, -24367, -5992, 2379 }, { -10700, -300, 1069, -23434, -6746, 2379 }, { -10700, -300, 1069, -22500, -7500, 2379 }, { -10700, -300, 1069, -21644, -8191, 2379 },
	{ -12610, -893, 1181, -24367, -5992, 2379 }, { -12610, -893, 1181, -23434, -6746, 2379 }, { -12610, -893, 1181, -22500, -7500, 2379 }, { -12610, -893, 1181, -21644, -8191, 2379 },
	{ -14501, -1541, 1171, -24367, -5992, 2379 }, { -14501, -1541, 1171, -23434, -6746, 2379 }, { -14501, -1541, 1171, -22500, -7500, 2379 }, { -14501, -1541, 1171, -21644, -8191, 2379 },
	{ -16738, -2648, 923, -24367, -5992, 2379 }, { -16738, -2648, 923, -23434, -6746, 2379 }, { -16738, -2648, 923, -22500, -7500, 2379 }, { -16738, -2648, 923, -21644, -8191, 2379 },
	{ -22932, 6055, 865, -24367, -5992, 2379 }, { -22932, 6055, 865, -23434, -6746, 2379 }, { -22932, 6055, 865, -22500, -7500, 2379 }, { -22932, 6055, 865, -21644, -8191, 2379 },
	{ -23714, 4779, 814, -24367, -5992, 2379 }, { -23714, 4779, 814, -23434, -6746, 2379 }, { -23714, 4779, 814, -22500, -7500, 2379 }, { -23714, 4779, 814, -21644, -8191, 2379 },
	{ -24153, 2842, 776, -24367, -5992, 2379 }, { -24153, 2842, 776, -23434, -6746, 2379 }, { -24153, 2842, 776, -22500, -7500, 2379 }, { -24153, 2842, 776, -21644, -8191, 2379 },
	{ -24019, 349, 756, -24367, -5992, 2379 }, { -24019, 349, 756, -23434, -6746, 2379 }, { -24019, 349, 756, -22500, -7500, 2379 }, { -24019, 349, 756, -21644, -8191, 2379 },
	{ -3200, -7200, 1787, 29800, 1207, 3131 }, { -3200, -7200, 1787, 30018, 283, 3891 }, { -3200, -7200, 1787, 29190, 3786, 3131 }, { -3200, -7200, 1787, 28960, 4759, 3891 },
	{ -8400, -2800, 1202, 29800, 1207, 3131 }, { -8400, -2800, 1202, 30018, 283, 3891 }, { -8400, -2800, 1202, 29190, 3786, 3131 }, { -8400, -2800, 1202, 28960, 4759, 3891 },
	// <<< landmarks
};
/** True for a tree of this crown and height that a landmark does not want. */
inline bool HidesLandmark(const FVector& Foot, const float Crown, const float Height)
{
	for (const FTreeless& C : Treeless) if (FMath::Square(Foot.X - C.X) + FMath::Square(Foot.Y - C.Y) < FMath::Square(C.Radius)) return true;
	for (const FView& V : Views)
	{
		const double DX = V.BX - V.AX, DY = V.BY - V.AY, X = Foot.X - V.AX, Y = Foot.Y - V.AY, Long2 = DX * DX + DY * DY, T = (X * DX + Y * DY) / Long2;
		if (T > 0 && T < 1 && FMath::Abs(X * DY - Y * DX) / FMath::Sqrt(Long2) < Crown + 80 && Foot.Z + Height > V.AZ + (V.BZ - V.AZ) * T) return true;
	}
	return false;
}
inline const FVector2D WildAqueduct[] = { { 7000, 1500 }, { 10500, 3800 }, { 17000, 6200 }, { 24000, 5800 }, { 31000, 4200 } };
/** Under 1 inside the nearest clearing. */
inline float ClearingEdge(const FVector2D& P) { float E = 9; for (const FClearing& C : Clearings) E = FMath::Min(E, (float)(P - FVector2D(C.X, C.Y)).Size() / C.Radius); return E; }
/** True where a tree would stand before something people steer by. */
inline bool InSight(const FVector2D& P, const float Extra = 0)
{
	for (const FSight& S : Sights) if (SegmentDistance(P, FVector2D(S.AX, S.AY), FVector2D(S.BX, S.BY)) < S.Half + Extra) return true;
	for (int32 I = 0; I + 1 < 5; ++I) if (SegmentDistance(P, WildAqueduct[I], WildAqueduct[I + 1]) < 750 + Extra) return true;
	// from the hunting ground the aqueduct stays in the open, and so does the gap behind its break
	const FVector2D S = SpanFrame(P);
	const float Bearing = FMath::RadiansToDegrees(FMath::Atan2((float)P.Y, (float)P.X + 1400));
	return Bearing > -33 && Bearing < 40 && (S.Y < 0 || (Bearing > -14 && Bearing < 6 && P.Size() < 15500));
}

/** Woods the rules are asked for, or asked to leave out. Bias is added to the chance of a tree: 0.2 makes a wood, -0.2 a meadow. */
struct FStand { float X, Y, HalfX, HalfY, Yaw, Bias; };
inline const FStand Stands[] = {
	{ -14800, 4700, 1500, 800, 20, .30f },     // between the depot and the fields, so the fields open all at once
	{ -11200, 13800, 2600, 1500, -10, .30f },  // behind the fields
	{ -19500, 2200, 1700, 1000, 30, .26f },    // inside the loop of the Meadow path
	{ -30300, -1200, 1500, 2600, 0, .24f },    // dark behind the Overpass
	{ -17800, -12800, 2600, 1300, 12, .28f },  // the north wood, above the fallen span
	{ -10900, -8200, 1700, 900, -20, .26f },
	{ 9600, -14200, 1700, 1100, 10, .26f },    // the shady side of Surveyor's Hill
	{ 17800, -9300, 1500, 1300, 30, .30f }, { 24200, -6200, 1700, 900, 40, .26f },
	{ 13200, 1400, 1500, 900, -20, .24f }, { 17600, 10800, 1700, 1300, 40, .28f }, { 1000, 9200, 900, 1700, 0, .22f },
	{ -3200, 15500, 2600, 1700, 10, .24f },
	{ -27500, 4800, 2600, 2000, 10, -.24f },   // the second herd's pasture
	{ 9000, 21000, 7600, 5600, 0, -.12f },     // open water, open sky
	{ 21500, 3500, 3600, 1500, 15, -.16f },    // the last meadow before the Gate
};

/** Sower Fields: two strips of old ploughland with a hedge bank between them. U runs along the rows. */
constexpr float FieldX = -18000, FieldY = 9500, FieldCos = 0.9285f, FieldSin = -0.3714f, RowGap = 210;
inline FVector2D FieldFrame(const FVector2D& P) { const double X = P.X - FieldX, Y = P.Y - FieldY; return FVector2D(X * FieldCos + Y * FieldSin, Y * FieldCos - X * FieldSin); }
/** Cm inside the ploughland. Negative outside it, and on the bank between the strips. */
inline float FieldDepth(const FVector2D& P)
{
	const FVector2D F = FieldFrame(P);
	const float U = (float)F.X, V = (float)F.Y, Strip = FMath::Abs(U + 60) - 150; // the bank in the middle
	return FMath::Min(Strip, FMath::Min(FMath::Min(U + 5400, 5200 - U), FMath::Min(V + 2500, 4000 - V)));
}

// ---- what the land is like, worked out once on a grid of 4 m
struct FWild
{
	static constexpr int32 Cols = 196, Rows = 166;
	static constexpr double West = -42000, North = -30000, Step = 400;
	/** In: cm inside the Reach on the plan. Water: cm from the water's edge, less than zero in it. Wood: over 0.5 under trees. Slope: degrees. Main: 1 along a paved road, 0 along a trail. */
	struct FNode { float In, Water, Wood, Slope, Main; };
	FNode Nodes[Rows][Cols];
	FWild()
	{
		const FCurve River(WildRiver, false);
		const FCurve Lake(WildLake, true);
		const FCurve Edge(WildEdge, true);
		const FCurve East(WildEastRoad, false);
		const FCurve High(WildHighRoad, false);
		for (int32 J = 0; J < Rows; ++J)
			for (int32 I = 0; I < Cols; ++I)
			{
				const FVector2D P(West + I * Step, North + J * Step);
				FNode& N = Nodes[J][I];
				N.In = -Edge.Distance(P);
				if (N.In < -9500) { N.Water = 6000; N.Wood = N.Slope = N.Main = 0; continue; } // nothing grows out there
				N.Water = FMath::Min(River.Distance(P) - 570.f, Lake.Distance(P) - 160.f);
				if (Valley::InPatch(P)) N.Water = FMath::Min(N.Water, CreekDistance(P) - 380.f);
				N.Main = Smooth(1600, 900, FMath::Min(East.Distance(P), High.Distance(P)));
				const float GX = (Surface(P + FVector2D(200, 0)) - Surface(P - FVector2D(200, 0))) / 400, GY = (Surface(P + FVector2D(0, 200)) - Surface(P - FVector2D(0, 200))) / 400;
				N.Slope = FMath::RadiansToDegrees(FMath::Atan2((float)FMath::Sqrt(GX * GX + GY * GY), 1.f));
				// Woods: clumps about 50 m across with ragged edges and glades. Likelier high up, on slopes that face north, and along the foot of the banks.
				const float Z = Surface(P), Inside = Valley::Inside(P);
				float W = 0.50f * Noise(P * 0.00019 + FVector2D(14, 63)) + 0.34f * Noise(P * 0.00047 + FVector2D(71, 5)) + 0.16f * Noise(P * 0.0013 + FVector2D(8, 27));
				W += 0.10f * Smooth(900, 2200, Z) + 0.12f * Smooth(0.08f, 0.35f, GY) + 0.15f * Smooth(2600, 200, Inside);
				for (const FStand& S : Stands)
				{
					const float A = FMath::DegreesToRadians(S.Yaw), C = FMath::Cos(A), Sin = FMath::Sin(A), X = (float)P.X - S.X, Y = (float)P.Y - S.Y;
					W += S.Bias * Smooth(1.25f, 0.65f, (float)FVector2D((X * C + Y * Sin) / S.HalfX, (Y * C - X * Sin) / S.HalfY).Size());
				}
				W = Smooth(0.50f, 0.66f, W);
				W *= Smooth(200, 900, N.Water) * Smooth(1.0f, 1.35f, ClearingEdge(P)) * Smooth(0, -400, FieldDepth(P)) * Smooth(450, 900, Valley::RoadDistance(P));
				N.Wood = W <= 0 || InSight(P) ? 0.f : W;
			}
	}
};
inline FWild::FNode WildAt(const FVector2D& P)
{
	static const FWild Land;
	const double X = FMath::Clamp((P.X - FWild::West) / FWild::Step, 0.0, FWild::Cols - 1.001), Y = FMath::Clamp((P.Y - FWild::North) / FWild::Step, 0.0, FWild::Rows - 1.001);
	const int32 I = (int32)X, J = (int32)Y;
	const float U = (float)(X - I), V = (float)(Y - J);
	const FWild::FNode& A = Land.Nodes[J][I], & B = Land.Nodes[J][I + 1], & C = Land.Nodes[J + 1][I], & D = Land.Nodes[J + 1][I + 1];
	auto Mix = [U, V, &A, &B, &C, &D](float FWild::FNode::*M) { return FMath::Lerp(FMath::Lerp(A.*M, B.*M, U), FMath::Lerp(C.*M, D.*M, U), V); };
	return { Mix(&FWild::FNode::In), Mix(&FWild::FNode::Water), Mix(&FWild::FNode::Wood), Mix(&FWild::FNode::Slope), Mix(&FWild::FNode::Main) };
}
/** The Reach ends at the passes: 1 in it, 0 where the next region's own ground begins. */
inline float WildGrows(const FVector2D& P, const float In, const float Beyond) { return Smooth(-Beyond, -Beyond * 0.35f, In) * Smooth(33500, 30500, (float)P.X) * Smooth(-25500, -21500, (float)P.Y); }

// ---- trees, brush and stones
template <class F> void Wild(F&& Put)
{
	if (!Valley::Map().Z) return;
	const FVector One(1, 1, 1);
	auto Grid = [](const float Gap, const int32 Seed, auto&& Each)
	{
		for (int32 J = (int32)(-29000 / Gap); J < (int32)(35000 / Gap); ++J)
			for (int32 I = (int32)(-41000 / Gap); I < (int32)(35000 / Gap); ++I)
			{
				const int32 K = J * 4096 + I;
				const FVector2D P((I + (J & 1) * 0.5f + 0.72f * (Hash(K, Seed) - 0.5f)) * Gap, (J + 0.72f * (Hash(K, Seed + 1) - 0.5f)) * Gap);
				if (!Valley::InPatch(P)) Each(K, P); // the first region's own trees and stones are set out in Scene
			}
	};
	Grid(590, 401, [&](const int32 K, const FVector2D& P)
	{
		const FWild::FNode W = WildAt(P);
		const float Grow = WildGrows(P, W.In, 8000), Inside = Valley::Inside(P);
		if (Grow <= Hash(K, 403) || W.Slope > (Inside > -500 ? 30 : 37) || W.Water < 300) return;
		const float Road = Valley::RoadDistance(P), Edge = ClearingEdge(P);
		if (Road < FMath::Lerp(520.f, 850.f, W.Main) || Edge < 1.1f || InSight(P) || FieldDepth(P) > -350) return;
		const bool bAlone = W.Wood < 0.25f && Inside > 500 && Hash(K, 404) < 0.014f; // an oak with room round it
		if (!bAlone && Hash(K, 405) > W.Wood * 0.90f) return;
		const float Z = Surface(P), Size = bAlone ? 0.95f + 0.25f * Hash(K, 406) : 0.72f + 0.30f * W.Wood + 0.34f * Hash(K, 406);
		if (ShadesTown(P, 1650 * Size)) return;
		const float Pine = 0.30f + 0.40f * Smooth(0.40f, 0.60f, Noise(P * 0.00041 + FVector2D(33, 90))) + 0.25f * Smooth(900, 2300, Z) + (Inside < 300 ? 0.25f : 0.f);
		const bool bPine = !bAlone && Hash(K, 407) < Pine;
		const EKind Kind = bPine ? (Hash(K, 408) < 0.5f ? PineA : PineB) : (Hash(K, 408) < 0.5f ? OakA : OakB);
		const float Tall = Size * (0.92f + 0.25f * Hash(K, 410));
		if (HidesLandmark(FVector(P, Z - 15), (bPine ? 215 : 412) * Size, (Kind == PineA ? 1787 : Kind == PineB ? 1474 : Kind == OakA ? 1511 : 1400) * Tall)) return;
		Put(Kind, FVector(P, Z - 15), FRotator(0, 360 * Hash(K, 409), 0), FVector(Size, Size, Tall));
	});
	Grid(430, 421, [&](const int32 K, const FVector2D& P) // hazel: skirts round the woods, hedges round the fields, a little by the river
	{
		const FWild::FNode W = WildAt(P);
		if (WildGrows(P, W.In, 4500) <= Hash(K, 423) || W.Slope > 42 || W.Water < 60 || Valley::RoadDistance(P) < FMath::Lerp(300.f, 480.f, W.Main)) return;
		const float Field = FieldDepth(P), Broken = Noise(P * 0.0011 + FVector2D(2, 8));
		if (ClearingEdge(P) < 1.1f || Field > 0) return;
		const float Skirt = Smooth(0.04f, 0.35f, W.Wood) * Smooth(1.0f, 0.6f, W.Wood), Hedge = Field > -260 ? 1.f : 0.f, Bank = Smooth(500, -300, Valley::Inside(P));
		const float Chance = FMath::Max(0.42f * Skirt * Smooth(0.35f, 0.6f, Broken), FMath::Max(0.80f * Hedge * Smooth(0.30f, 0.42f, Broken), FMath::Max(0.20f * Bank * Smooth(0.4f, 0.65f, Broken), 0.10f * Smooth(700, 150, W.Water) * Smooth(0.45f, 0.6f, Broken)) + 0.004f));
		if (Hash(K, 424) > Chance) return;
		Put(Bush, FVector(P, Surface(P) - 10), FRotator(0, 360 * Hash(K, 425), 0), One * (0.6f + 0.65f * Hash(K, 426)));
	});
	Grid(640, 441, [&](const int32 K, const FVector2D& P) // rock on the steep ground, in falls with bare bank between them
	{
		const FWild::FNode W = WildAt(P);
		const float Fall = Smooth(0.50f, 0.62f, Noise(P * 0.00075 + FVector2D(52, 19))), Steep = Smooth(24, 40, W.Slope);
		if (WildGrows(P, W.In, 4500) <= Hash(K, 443) || Hash(K, 444) > 0.75f * Fall * Steep || Valley::RoadDistance(P) < 700 || W.Water < 0 || ClearingEdge(P) < 1.15f) return;
		const float Size = 0.35f + 1.35f * FMath::Square(Hash(K, 445));
		Put(K % 2 ? BoulderA : BoulderB, FVector(P, Surface(P) - 30 * Size), FRotator(18 * Hash(K, 446) - 9, 360 * Hash(K, 447), 0), FVector(Size, Size, Size * (0.8f + 0.4f * Hash(K, 448))));
		for (int32 I = 0; I < 4; ++I) // what has rolled off it. Too small to be solid
		{
			const float T = 2 * PI * Hash(K, 450 + I), Out = 110 * Size + 260 * Hash(K, 455 + I), Small = 0.10f + 0.19f * Hash(K, 460 + I);
			const FVector2D Q(P.X + FMath::Cos(T) * Out, P.Y + FMath::Sin(T) * Out);
			if (!Valley::InPatch(Q)) Put(I % 2 ? BoulderA : BoulderB, FVector(Q, Surface(Q) - 22 * Small), FRotator(30 * Hash(K, 465 + I), 360 * Hash(K, 470 + I), 0), One * Small);
		}
	});
	Grid(4600, 481, [&](const int32 K, const FVector2D& P) // outcrops in the open: something to steer by, and cover
	{
		const FWild::FNode W = WildAt(P);
		const float Size = 1.1f + 1.1f * Hash(K, 483);
		if (Hash(K, 484) > 0.55f || Valley::Inside(P) < 600 || W.Slope > 24 || W.Water < 500 || Valley::RoadDistance(P) < 700 || ClearingEdge(P) < 1.35f || FieldDepth(P) > -500 || WildGrows(P, W.In, 3000) < 0.9f) return;
		for (int32 I = 0; I < 6; ++I)
		{
			const float S = I ? Size * (0.20f + 0.34f * Hash(K, 490 + I)) : Size, T = 2 * PI * (I + Hash(K, 500 + I)) / 5, Out = I ? Size * (100 + 100 * Hash(K, 510 + I)) : 0.f;
			const FVector2D Q(P.X + FMath::Cos(T) * Out, P.Y + FMath::Sin(T) * Out);
			if (Valley::InPatch(Q)) continue;
			if (I == 4) Put(Bush, FVector(Q, Surface(Q) - 10), FRotator(0, 57 * T, 0), One * 0.8f);
			else Put((I + K) % 2 ? BoulderA : BoulderB, FVector(Q, Surface(Q) - 18 * S), FRotator(18 * Hash(K, 520 + I) - 9, 360 * Hash(K, 530 + I), 0), One * S);
		}
	});
}

// ---- grass and flowers, a square of 120 x 120 cells at a time. ReachMeadow.cpp draws the squares round the player
constexpr float GrassCell = 27.f;
constexpr int32 TileCells = 120;
/** Drifts of one flower, one in every other square of 38 m. Each place has its own colour. */
struct FWildDrift { EKind Kind; float X, Y, HalfX, HalfY, Cos, Sin, Fill; };
inline int32 WildDriftsNear(const FVector2D& Lo, const FVector2D& Hi, FWildDrift (&Out)[16])
{
	constexpr float Gap = 3800, Most = 900;
	int32 N = 0;
	for (int32 J = (int32)FMath::Floor((Lo.Y - Most) / Gap); J <= (int32)FMath::Floor((Hi.Y + Most) / Gap); ++J)
		for (int32 I = (int32)FMath::Floor((Lo.X - Most) / Gap); I <= (int32)FMath::Floor((Hi.X + Most) / Gap) && N < 16; ++I)
		{
			const int32 K = J * 4096 + I;
			if (Hash(K, 551) > 0.5f) continue;
			const FVector2D P((I + Hash(K, 552)) * Gap, (J + Hash(K, 553)) * Gap);
			const FWild::FNode W = WildAt(P);
			if (W.Water < 150 || W.Slope > 26) continue;
			const float Turn = 2 * PI * Hash(K, 554), Pick = Hash(K, 555), Field = FieldDepth(P);
			bool bMachine = false; // red is a machine's signal, so none of it grows where they live
			for (const FClearing& C : Clearings) bMachine |= (P - FVector2D(C.X, C.Y)).Size() < C.Radius + 1500;
			FWildDrift& D = Out[N++];
			D.Kind = W.Water < 1400 ? (Pick < 0.6f ? Bell : Daisy) : Field > -600 ? (Pick < 0.65f && !bMachine ? Poppy : Butter) : W.Wood > 0.2f ? (Pick < 0.7f ? Bell : Butter) : Pick < 0.45f ? Daisy : Pick < 0.8f || bMachine ? Butter : Poppy;
			D.X = (float)P.X; D.Y = (float)P.Y; D.HalfX = 280 + 420 * Hash(K, 556); D.HalfY = 140 + 170 * Hash(K, 557);
			D.Cos = FMath::Cos(Turn); D.Sin = FMath::Sin(Turn); D.Fill = 0.34f + 0.20f * Hash(K, 558);
		}
	return N;
}

/** One cell past the first region's meadow. At most one plant, as there. */
template <class F> void WildCell(const int32 I, const int32 J, const FWildDrift* DriftList, const int32 DriftCount, F&& Put)
{
	const int32 Id = J * 4096 + I;
	const FVector2D P((I + Hash(Id, 1)) * GrassCell, (J + Hash(Id, 2)) * GrassCell);
	const float Chance = Hash(Id, 3);
	if (Chance > 0.66f || !Valley::Covers(P)) return; // nothing is planted thicker than this
	const FWild::FNode W = WildAt(P);
	const float Grow = WildGrows(P, W.In, 3200), Way = Valley::RoadDistance(P), Verge = FMath::Lerp(130.f, 270.f, W.Main) + 90 * Hash(Id, 7);
	if (Grow <= 0 || W.Slope > 47 || W.Water < -120 || Way < Verge) return;
	const float Kind = Hash(Id, 4), Size = Hash(Id, 5), Big = Noise(P * 0.0019), Fine = Noise(P * 0.0083 + FVector2D(4, 4));
	const float Trodden = Smooth(Verge + 260, Verge, Way), Steep = Smooth(26, 42, W.Slope);
	const float Field = FieldDepth(P) + 260 * (Noise(P * 0.0023 + FVector2D(61, 2)) - 0.5f), Edge = ClearingEdge(P);
	const float Low = Smooth(1.25f, 0.85f, Edge); // 1 where machines graze and fight
	const float Uneven = 0.74f + 0.52f * Noise(P * 0.0105 + FVector2D(7, 23)), Wide0 = 1.35f; // wide clumps cover thin planting
	auto Plant = [&](const EKind Want, const float Wide, const float Tall)
	{
		// fern and clover are flat plates, which stand out of a bank like shelves
		const EKind K = (Want == Fern && W.Slope > 15) || (Want == Clover && W.Slope > 20) ? GrassA : Want;
		Put(K, FVector(P, Surface(P) - 1.5f), FRotator(0, K >= Daisy ? SunYaw + 180 + 150 * (Hash(Id, 6) - 0.5f) : 360 * Hash(Id, 6), 0), FVector(Wide * Wide0, Wide * Wide0, Tall));
	};

	// ---- reeds and lush growth at the water's edge, in stands, with open bank between them
	const float Reeds = Smooth(0.45f, 0.58f, Noise(P * 0.0021 + FVector2D(6, 77)));
	if (W.Water < 330 * Reeds && W.Slope < 40)
	{
		if (Chance > 0.58f * Grow * Reeds) return;
		const float Tall = (1.35f + 0.55f * Size) * (1 - 0.45f * Smooth(150, 330, W.Water)) * (1 - 0.5f * Low);
		if (Kind < 0.55f) Plant(GrassSeed, 0.62f + 0.2f * Size, Tall); else Plant(GrassA, 0.60f + 0.2f * Size, Tall * 1.15f);
		return;
	}
	if (W.Water < 25) return;
	const float Wet = Smooth(1100, 200, W.Water);

	// ---- old ploughland: the rows still show as lines of tall crop grass, thick in some stretches and gone in others
	if (Field > 0 && W.Slope < 20)
	{
		const double Row = FieldFrame(P).Y / RowGap;
		const float Off = (float)FMath::Abs(Row - FMath::Floor(Row) - 0.5) * 2, Crop = Smooth(0.36f, 0.58f, Noise(P * 0.00085 + FVector2D(88, 4))) * (1 - 0.75f * Low);
		const bool bRow = Off < 0.46f;
		if (Chance > Grow * (bRow ? FMath::Lerp(0.24f, 0.62f, Crop) : 0.17f)) return;
		if (bRow && Kind < 0.25f + 0.6f * Crop) Plant(GrassSeed, 0.78f + 0.3f * Size, FMath::Lerp(0.50f, 1.15f, Crop) * (0.8f + 0.3f * Size) * Uneven * (1 - 0.45f * Trodden));
		else if (Kind > 0.994f) Plant(Daisy, 0.9f, 0.7f);
		else if (bRow) Plant(GrassA, 0.8f + 0.3f * Size, 0.42f + 0.25f * Size);
		else Plant(Kind < 0.3f ? Clover : GrassShort, 1.0f + 0.4f * Size, 0.6f + 0.4f * Size);
		return;
	}

	// ---- everywhere else: deep meadow in some stretches and light sward in others
	const float Thin = FMath::Max(FMath::Lerp(0.18f, 0.33f, Smooth(0.38f, 0.62f, Noise(P * 0.00092 + FVector2D(51, 9)))), 0.36f * Wet) * (1 - 0.55f * Steep) * Grow;
	if (Chance > Thin) return;
	const float Shade = Smooth(0.30f, 0.75f, W.Wood);
	if (Kind < 0.74f * Shade) { Plant(Kind < 0.40f * Shade ? Fern : Clover, 0.9f + 0.5f * Size, 0.8f + 0.5f * Size); return; }
	for (int32 N = 0; N < DriftCount; ++N)
	{
		const FWildDrift& D = DriftList[N];
		const float X = (float)P.X - D.X, Y = (float)P.Y - D.Y;
		const float Out = FMath::Square((X * D.Cos + Y * D.Sin) / D.HalfX) + FMath::Square((Y * D.Cos - X * D.Sin) / D.HalfY) + 1.2f * (Fine - 0.5f);
		if (Kind >= D.Fill * (1 - Smooth(0.45f, 1.20f, Out))) continue;
		const bool bGuest = Hash(Id, 8) > 0.90f;
		Plant(!bGuest ? D.Kind : D.Kind == Daisy ? Butter : Daisy, 0.75f + 0.35f * Size, (1 - 0.4f * Trodden) * (0.62f + 0.45f * Size));
		return;
	}
	if (Wet > 0.2f && Kind > 1 - 0.28f * Wet) { Plant(Fern, 0.8f + 0.5f * Size, 0.8f + 0.5f * Size); return; }
	const float Grazed = FMath::Max(Smooth(0.56f, 0.70f, Noise(P * 0.00061 + FVector2D(12, 44))), FMath::Max(Low, Trodden)); // close-cropped stretches, easy to cross and to see over
	const float Tall = (0.70f + 0.55f * Big + 0.30f * Fine) * (1 - 0.52f * Grazed) * (1 - 0.3f * Steep);
	if (Kind < 0.45f * Grazed) Plant(Kind < 0.13f * Grazed ? Clover : GrassShort, 0.95f + 0.4f * Size, 0.7f + 0.5f * Size);
	else if (Kind > 0.985f) Plant(Fern, 0.7f + 0.4f * Size, 0.7f + 0.4f * Size);
	else if (Grazed < 0.5f && Kind > 0.84f - 0.42f * Smooth(0.5f, 0.75f, Big)) Plant(GrassSeed, 0.9f + 0.35f * Size, Tall * (0.8f + 0.4f * Size) * Uneven);
	else Plant(GrassA, 0.9f + 0.4f * Size, Tall * (0.8f + 0.4f * Size));
}

/** All the grass and flowers of one square. Safe on any thread. */
template <class F> void GrassTile(const int32 TX, const int32 TY, F&& Put)
{
	FWildDrift Near[16];
	const FVector2D Lo(TX * TileCells * GrassCell, TY * TileCells * GrassCell), Hi = Lo + FVector2D(TileCells * GrassCell, TileCells * GrassCell);
	const int32 Count = WildDriftsNear(Lo, Hi, Near);
	// The first region's own meadow knows nothing of the machines at West Depot. Their grass is cropped to the knee
	auto Cropped = [&Put](const EKind K, const FVector& At, const FRotator& Rot, const FVector& Scale)
	{
		const float Low = At.X > -10500 ? 0.f : Smooth(1.25f, 0.85f, ClearingEdge(FVector2D(At.X, At.Y)));
		Put(Low > 0.5f && K == GrassSeed ? GrassA : K, At, Rot, FVector(Scale.X, Scale.Y, Scale.Z * (1 - 0.5f * Low)));
	};
	for (int32 J = TY * TileCells; J < (TY + 1) * TileCells; ++J)
		for (int32 I = TX * TileCells; I < (TX + 1) * TileCells; ++I)
			if (!MeadowCell(I, J, Cropped)) WildCell(I, J, Near, Count, Put);
}
}
