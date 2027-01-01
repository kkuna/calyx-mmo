// The salvage cart that works between Sunreach and the ford, its hoist, and the two places it stops. See design/road-cart.md.
// The blocks between >>> and <<< use nothing but maths, so cart/check compiles and measures them without Unreal.
#include "RoadCart.h"
#include "Calyx.h"
#include "ReachTraversal.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"

namespace RoadCart
{
// >>> route
// Pure maths: no world, no assets, no state beyond one table worked out on first use. check/route_test.py compiles this block on its own.
// Centimetres, seconds and radians. X forward, Y right, Z up, so a positive yaw turns right.

// ---- the machine
constexpr double Base = 120;                       // between the axles. The front one steers about a pin above its middle
constexpr double RearHalf = 60, FrontHalf = 47;    // half the track
constexpr double RearRadius = 44, FrontRadius = 31;
constexpr int32 NumPieces = 3;
const FVector Heel(30, 0, 105);                    // where the boom turns, on the mast
constexpr double Boom = 222;
/** What it fetches. Each stands on the deck at Slot and is lifted by an eye Tall above its foot. */
struct FPiece { FVector Slot; double Tall; };
const FPiece Pieces[NumPieces] = {
	{ FVector(-58, -14, 80.1), 38 },  // copper tank
	{ FVector(-97.5, -18, 80.1), 27 },  // ring gear
	{ FVector(-95, 27, 80.1), 42 },   // drum
};
// ---- the road: a closed B-spline. One turning circle round the tub by the forge, one round the mound beside the ford trail
const FVector2D Road[] = {
	// round the yard
	{ 1115, -2992 }, { 950, -2933 }, { 882, -2778 }, { 950, -2624 }, { 1115, -2565 },
	// out, past the meadow beacon
	{ 1340, -2535 }, { 1590, -2395 }, { 1820, -2150 }, { 1980, -1850 }, { 2060, -1450 }, { 2085, -1050 }, { 2095, -700 }, { 2138, -430 }, { 2116, -205 },
	// round the mound
	{ 2042, -20 }, { 2110, 145 }, { 2275, 213 }, { 2440, 145 }, { 2508, -20 },
	// back
	{ 2440, -210 }, { 2350, -450 }, { 2305, -740 }, { 2290, -1060 }, { 2260, -1420 }, { 2170, -1790 }, { 1990, -2070 }, { 1760, -2270 }, { 1525, -2405 }, { 1365, -2640 }, { 1325, -2850 }, { 1250, -2965 },
};
constexpr int32 RoadPoints = sizeof(Road) / sizeof(Road[0]);
/** What it circles: the soaking tub by the forge, and the scrap mound beside the ford trail. The hoist reaches both. */
const FVector2D Middle[2] = { { 1115, -2773 }, { 2275, -25 } };
/** It stops wherever the road passes nearest to these. */
const FVector2D StopNear[2] = { { 905, -2775 }, { 2275, 190 } };

// ---- its day
constexpr double Cruise = 138, Creep = 78;         // cm/s. Somebody walking keeps up
constexpr double Circle = 420;                     // it creeps this far before and after each stop
constexpr double Pull = 150, Gather = 300;         // distances over which it starts or stops, and changes pace
constexpr double Settle = 1.5, Hoist = 8.8, Stow = 2.4, Ready = 1.1;
constexpr double Working = Settle + NumPieces * Hoist + Stow + Ready;

// ---- whoever walks with it
constexpr double Beside = 108, Ahead = 62, AheadAtStop = 165, Catch = 420;

inline double Ease(double T) { T = FMath::Clamp(T, 0.0, 1.0); return T * T * (3 - 2 * T); }
inline double Glide(double T) { T = FMath::Clamp(T, 0.0, 1.0); return T * T * T * (T * (T * 6 - 15) + 10); }
inline double Mix(double A, double B, double T) { return A + (B - A) * T; }
inline double Wrap(double A, double Round) { const double B = A - Round * FMath::FloorToDouble(A / Round); return B < Round ? B : 0; }
inline FVector2D Toward(double Yaw) { return FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)); }
inline FVector2D RightOf(double Yaw) { return FVector2D(-FMath::Sin(Yaw), FMath::Cos(Yaw)); }

/** The floor people stand on: the walkable ground's own triangles, 75 cm across, over the valley's height. */
inline double FloorAt(const FVector2D& P)
{
	constexpr double Cell = 75;
	const double X = FMath::FloorToDouble(P.X / Cell), Y = FMath::FloorToDouble(P.Y / Cell), U = P.X / Cell - X, V = P.Y / Cell - Y;
	const auto H = [&](double I, double J) { return (double)ReachTraversal::SurfaceZ(FVector2D((X + I) * Cell, (Y + J) * Cell)); };
	const double Near = H(0, 0), Far = H(1, 1);
	if (U > V) { const double Side = H(1, 0); return Near + U * (Side - Near) + V * (Far - Side); }
	const double Side = H(0, 1);
	return Near + V * (Side - Near) + U * (Far - Side);
}

/** A place and the way it is turned, as three axes of length one. */
struct FFrame
{
	FVector O = FVector(0, 0, 0), X = FVector(1, 0, 0), Y = FVector(0, 1, 0), Z = FVector(0, 0, 1);
	FVector Out(const FVector& P) const { return O + X * P.X + Y * P.Y + Z * P.Z; }
	FVector In(const FVector& P) const { const FVector D = P - O; return FVector(D | X, D | Y, D | Z); }
};

/** One place along the road, and everything about the cart that follows from being there. */
struct FRow
{
	FVector2D At = FVector2D(0, 0);   // the pin over the front axle
	double Yaw = 0;                   // the road's, which is also the front axle's
	double Curl = 0;                  // how fast that changes, radians a cm
	double Bed = 0;                   // the deck's. It is drawn after the pin, so it cuts the corner a little
	double Z = 0, Rise = 0;           // ground under the front axle, and how much higher it is than under the back one
	double Lean = 0, Rock = 0;        // how much higher the left wheel stands than the right, back and front
	double Rolled[4] = {};            // cm each wheel has turned past the ground: back left, back right, front left, front right
};
inline FRow Blend(const FRow& A, const FRow& B, double T, double Gap)
{
	FRow R;
	const double T2 = T * T, T3 = T2 * T; // along the road's own curve, so nothing has corners
	R.At = A.At * (2 * T3 - 3 * T2 + 1) + Toward(A.Yaw) * (Gap * (T3 - 2 * T2 + T)) + B.At * (3 * T2 - 2 * T3) + Toward(B.Yaw) * (Gap * (T3 - T2));
	R.Yaw = A.Yaw * (2 * T3 - 3 * T2 + 1) + A.Curl * (Gap * (T3 - 2 * T2 + T)) + B.Yaw * (3 * T2 - 2 * T3) + B.Curl * (Gap * (T3 - T2));
	R.Curl = Mix(A.Curl, B.Curl, T); R.Bed = Mix(A.Bed, B.Bed, T);
	R.Z = Mix(A.Z, B.Z, T); R.Rise = Mix(A.Rise, B.Rise, T); R.Lean = Mix(A.Lean, B.Lean, T); R.Rock = Mix(A.Rock, B.Rock, T);
	for (int32 K = 0; K < 4; ++K) R.Rolled[K] = Mix(A.Rolled[K], B.Rolled[K], T);
	return R;
}

/** The cart standing at a row: the plane through both back wheels and the middle of the front axle. */
inline FFrame BedAt(const FRow& R)
{
	const double Level = FMath::Sqrt(Base * Base - R.Rise * R.Rise);
	const FVector2D F = Toward(R.Bed), S = RightOf(R.Bed);
	FFrame Out;
	const FVector Pin(R.At.X, R.At.Y, R.Z);
	Out.X = FVector(F.X * Level, F.Y * Level, R.Rise) * (1 / Base);
	Out.O = Pin - Out.X * (Base / 2);
	const FVector Across(S.X * 2 * RearHalf, S.Y * 2 * RearHalf, -R.Lean);
	Out.Y = Across - Out.X * (Across | Out.X);
	Out.Y = Out.Y * (1 / Out.Y.Size());
	Out.Z = FVector::CrossProduct(Out.X, Out.Y);
	return Out;
}
/** The front axle, which turns under the deck and rocks on its pin. */
inline FFrame AxleAt(const FRow& R, const FFrame& Bed)
{
	const FVector2D S = RightOf(R.Yaw);
	FFrame Out;
	Out.O = Bed.Out(FVector(Base / 2, 0, 0));
	Out.Y = FVector(S.X * 2 * FrontHalf, S.Y * 2 * FrontHalf, -R.Rock);
	Out.Y = Out.Y * (1 / Out.Y.Size());
	Out.X = FVector::CrossProduct(Out.Y, Bed.Z);
	Out.X = Out.X * (1 / Out.X.Size());
	Out.Z = FVector::CrossProduct(Out.X, Out.Y);
	return Out;
}

/** The hoist at one moment, in the cart's frame: which way the boom points, how far out its tip is and how high the hook hangs. */
struct FHoist { double Turn = UE_DOUBLE_PI, Out = 196, Hook = 146; };
struct FKey { double T; FHoist H; };
/** A stretch of road driven with one change of pace, or a stop. */
struct FPhase { double T0, Time, S0, V0, V1; int32 Stop; bool bLaden; };

struct FStop
{
	double S = 0;
	double Ground = 0;            // at the middle of its circle, in the cart's frame
	FHoist Over[NumPieces];       // the boom above each piece's place on the deck
	FHoist Target;                // and above the tub or the mound
	FKey Keys[NumPieces * 8 + 3];
	int32 NumKeys = 0;
};
/** When, within one hoist, the hook takes the piece, lifts it clear, sets it down and lets go. */
constexpr double Takes = 2.75, Lifted = 3.9, Landing = 6.8, Lands = 7.8, LetsGo = 8.05;

struct FTable
{
	TArray<FRow> Rows;            // one more than NumRows: the last is the first again, a lap later
	int32 NumRows = 0;
	double Length = 0, Gap = 0, Period = 0;
	FRow Lap;                     // what one lap adds: only Yaw, Bed and Rolled
	FStop Stops[2];
	TArray<FPhase> Phases;

	FRow At(double S) const
	{
		const double Laps = FMath::FloorToDouble(S / Length), Place = FMath::Clamp((S - Laps * Length) / Gap, 0.0, (double)NumRows);
		const int32 I = FMath::Min((int32)Place, NumRows - 1);
		FRow R = Blend(Rows[I], Rows[I + 1], Place - I, Gap);
		R.Yaw += Laps * Lap.Yaw; R.Bed += Laps * Lap.Bed;
		return R;
	}

	FTable()
	{
		// ---- the curve, finely, then again in equal steps of about 10 cm
		constexpr int32 Fine = 64;
		TArray<FVector2D> P;
		TArray<double> Run, Yaw;
		double Turned = 0;
		for (int32 K = 0; K <= RoadPoints * Fine; ++K)
		{
			const int32 I = K / Fine;
			const double T = (K % Fine) / (double)Fine, U = 1 - T;
			const FVector2D &A = Road[(I + RoadPoints - 1) % RoadPoints], &B = Road[I % RoadPoints], &C = Road[(I + 1) % RoadPoints], &D = Road[(I + 2) % RoadPoints];
			P.Add((A * (U * U * U) + B * (3 * T * T * T - 6 * T * T + 4) + C * (3 * U * U * U - 6 * U * U + 4) + D * (T * T * T)) * (1.0 / 6));
			const FVector2D G = (B - A) * (U * U) + (C - B) * (1 + 2 * U * T) + (D - C) * (T * T);
			double Way = FMath::Atan2(G.Y, G.X) + Turned;
			if (K) { while (Way - Yaw[K - 1] > UE_DOUBLE_PI) { Way -= 2 * UE_DOUBLE_PI; Turned -= 2 * UE_DOUBLE_PI; } while (Way - Yaw[K - 1] < -UE_DOUBLE_PI) { Way += 2 * UE_DOUBLE_PI; Turned += 2 * UE_DOUBLE_PI; } }
			Yaw.Add(Way);
			Run.Add(K ? Run[K - 1] + (P[K] - P[K - 1]).Size() : 0);
		}
		Length = Run[RoadPoints * Fine];
		NumRows = (int32)(Length / 10);
		Gap = Length / NumRows;
		Rows.SetNum(NumRows + 1);
		for (int32 I = 0, K = 0; I <= NumRows; ++I)
		{
			const double S = FMath::Min(I * Gap, Length);
			while (K + 2 <= RoadPoints * Fine && Run[K + 1] < S) ++K;
			const double T = (S - Run[K]) / (Run[K + 1] - Run[K]);
			Rows[I].At = P[K] * (1 - T) + P[K + 1] * T;
			Rows[I].Yaw = Mix(Yaw[K], Yaw[K + 1], T);
		}
		Lap.Yaw = Lap.Bed = Rows[NumRows].Yaw - Rows[0].Yaw;
		for (int32 I = 0; I <= NumRows; ++I)
		{
			const double Next = I < NumRows ? Rows[I + 1].Yaw : Rows[1].Yaw + Lap.Yaw, Before = I ? Rows[I - 1].Yaw : Rows[NumRows - 1].Yaw - Lap.Yaw;
			Rows[I].Curl = (Next - Before) / (2 * Gap);
		}

		// ---- the deck is drawn along behind the pin. Two laps settle it, the third is kept
		double Bed = Rows[0].Yaw;
		for (int32 Round = 0; Round < 3; ++Round)
		{
			for (int32 I = 0; I < NumRows; ++I)
			{
				Rows[I].Bed = Bed;
				const double Half = Bed + FMath::Sin(Rows[I].Yaw - Bed) * Gap / Base / 2;
				Bed += FMath::Sin((Rows[I].Yaw + Rows[I + 1].Yaw) / 2 - Half) * Gap / Base;
			}
			Rows[NumRows].Bed = Bed;
			Bed -= Lap.Bed;
		}
		// ---- what each wheel rolls, and the ground it stands on
		for (int32 I = 0; I <= NumRows; ++I)
		{
			FRow& R = Rows[I];
			if (I)
			{
				const FRow& Q = Rows[I - 1];
				const double Drawn = Gap * FMath::Cos((R.Yaw + Q.Yaw - R.Bed - Q.Bed) / 2), Swing = R.Bed - Q.Bed, Steer = R.Yaw - Q.Yaw;
				R.Rolled[0] = Q.Rolled[0] + Drawn + Swing * RearHalf; R.Rolled[1] = Q.Rolled[1] + Drawn - Swing * RearHalf;
				R.Rolled[2] = Q.Rolled[2] + Gap + Steer * FrontHalf; R.Rolled[3] = Q.Rolled[3] + Gap - Steer * FrontHalf;
			}
			const FVector2D Side = RightOf(R.Yaw) * FrontHalf, Back = RightOf(R.Bed) * RearHalf;
			const double L = FloorAt(R.At - Side), E = FloorAt(R.At + Side);
			R.Z = (L + E) / 2; R.Rock = L - E;
			for (int32 Try = 0; Try < 3; ++Try)
			{
				const FVector2D Axle = R.At - Toward(R.Bed) * FMath::Sqrt(Base * Base - R.Rise * R.Rise);
				const double BL = FloorAt(Axle - Back), BR = FloorAt(Axle + Back);
				R.Rise = R.Z - (BL + BR) / 2; R.Lean = BL - BR;
			}
		}
		for (int32 K = 0; K < 4; ++K) Lap.Rolled[K] = Rows[NumRows].Rolled[K];

		// ---- the two stops, and the hoist's work at each
		for (int32 W = 0; W < 2; ++W)
		{
			FStop& Stop = Stops[W];
			int32 Best = 0;
			for (int32 I = 1; I < NumRows; ++I) if ((Rows[I].At - StopNear[W]).SizeSquared() < (Rows[Best].At - StopNear[W]).SizeSquared()) Best = I;
			Stop.S = Best * Gap;
			const FFrame Cart = BedAt(Rows[Best]);
			const FVector Foot = Cart.In(FVector(Middle[W].X, Middle[W].Y, FloorAt(Middle[W])));
			Stop.Ground = Foot.Z;
			const auto Aim = [](const FVector& P) { FHoist H; H.Turn = Wrap(FMath::Atan2(P.Y - Heel.Y, P.X - Heel.X), 2 * UE_DOUBLE_PI); H.Out = FMath::Sqrt((P.X - Heel.X) * (P.X - Heel.X) + (P.Y - Heel.Y) * (P.Y - Heel.Y)); return H; };
			Stop.Target = Aim(Foot);
			const auto Key = [&Stop](double T, FHoist H, double Hook) { H.Hook = Hook; Stop.Keys[Stop.NumKeys++] = { T, H }; };
			const FHoist Rest;
			Key(Settle, Rest, Rest.Hook);
			for (int32 N = 0; N < NumPieces; ++N)
			{
				const int32 I = W ? N : NumPieces - 1 - N; // the last one on is the first one off
				const FPiece& Piece = Pieces[I];
				Stop.Over[I] = Aim(Piece.Slot);
				// In the mound a piece lies buried to its eye. The tub is deep and dark, and it goes under.
				const double Carry = 114 + Piece.Tall, Deck = Piece.Slot.Z + Piece.Tall, Low = Stop.Ground + (W ? 17 : 8), T = Settle + N * Hoist;
				const FHoist &From = W ? Stop.Target : Stop.Over[I], &To = W ? Stop.Over[I] : Stop.Target;
				Key(T + 1.65, From, Carry);
				Key(T + 2.5, From, W ? Low : Deck);
				Key(T + Takes, From, W ? Low : Deck);
				Key(T + Lifted, From, Carry);
				Key(T + Landing, To, Carry);
				Key(T + Lands, To, W ? Deck : Low);
				Key(T + LetsGo, To, W ? Deck : Low);
				Key(T + Hoist, To, Carry);
			}
			Key(Settle + NumPieces * Hoist + Stow, Rest, Rest.Hook);
		}

		// ---- the timetable: stop, drive, stop, drive
		double T = 0;
		for (int32 W = 0; W < 2; ++W)
		{
			const double From = Stops[W].S, Way = Wrap(Stops[1 - W].S - From, Length);
			Phases.Add({ T, Working, From, 0, 0, W, W == 1 });
			T += Working;
			double S = From;
			const auto Drive = [&](double Far, double V0, double V1) { const double Time = 2 * Far / (V0 + V1); Phases.Add({ T, Time, S, V0, V1, -1, W == 1 }); T += Time; S += Far; };
			Drive(Pull, 0, Creep);
			Drive(Circle - Pull, Creep, Creep);
			Drive(Gather, Creep, Cruise);
			Drive(Way - 2 * (Circle + Gather), Cruise, Cruise);
			Drive(Gather, Cruise, Creep);
			Drive(Circle - Pull, Creep, Creep);
			Drive(Pull, Creep, 0);
		}
		Period = T;
	}
};
inline const FTable& Table() { static const FTable Made; return Made; }

/** Everything there is to know about one moment. */
struct FMoment
{
	FFrame Cart, Front;            // the deck, and the axle that steers
	double Spin[4] = {};           // how far round each wheel is, in radians. Forward is a positive turn about +Y
	double Speed = 0, Pace = 0;    // cm/s, and its change
	double Bend = 0;               // radians the road turns in a centimetre
	int32 Stop = -1;
	double Worked = 0;             // seconds into the stop
	FHoist Hoist;
	FVector Tip, Hook;             // in the cart's frame
	struct FLoad { FVector Foot = FVector(0, 0, 0); double Turn = 0; bool bSeen = false, bHung = false; } Load[NumPieces]; // in the cart's frame
	double Cargo = 0;
	FVector2D Walker = FVector2D(0, 0);
	double WalkerYaw = 0, WalkerZ = 0;
};

inline FHoist HoistAt(const FStop& Stop, double T)
{
	const FKey* K = Stop.Keys;
	if (T <= K[0].T) return K[0].H;
	for (int32 I = 1; I < Stop.NumKeys; ++I)
		if (T < K[I].T)
		{
			const double E = Glide((T - K[I - 1].T) / (K[I].T - K[I - 1].T));
			FHoist H;
			H.Turn = Mix(K[I - 1].H.Turn, K[I].H.Turn, E); H.Out = Mix(K[I - 1].H.Out, K[I].H.Out, E); H.Hook = Mix(K[I - 1].H.Hook, K[I].H.Hook, E);
			return H;
		}
	return K[Stop.NumKeys - 1].H;
}
inline FVector TipOf(const FHoist& H) { return Heel + FVector(FMath::Cos(H.Turn) * H.Out, FMath::Sin(H.Turn) * H.Out, FMath::Sqrt(Boom * Boom - H.Out * H.Out)); }

/** Where the walker is once the cart has come to S. They draw ahead as it pulls up, out of the hoist's way, and let it catch up after. */
inline FVector2D WalkerAt(const FTable& T, double S)
{
	double Near = 1e9;
	for (const FStop& Stop : T.Stops) { const double D = Wrap(S - Stop.S, T.Length); Near = FMath::Min(Near, FMath::Min(D, T.Length - D)); }
	const FRow R = T.At(S + Mix(AheadAtStop, Ahead, Ease(Near / Catch)));
	return R.At + RightOf(R.Yaw) * Beside;
}

inline FMoment MomentAt(double ServerSeconds)
{
	const FTable& T = Table();
	FMoment M;
	const double Trips = FMath::FloorToDouble(ServerSeconds / T.Period), Now = Wrap(ServerSeconds, T.Period);
	int32 I = T.Phases.Num() - 1;
	while (I > 0 && T.Phases[I].T0 > Now) --I;
	const FPhase& Phase = T.Phases[I];
	const double U = FMath::Clamp((Now - Phase.T0) / Phase.Time, 0.0, 1.0);
	const double S = Phase.S0 + Phase.Time * (Phase.V0 * U + (Phase.V1 - Phase.V0) * (U * U * U - U * U * U * U / 2));
	M.Speed = Mix(Phase.V0, Phase.V1, Ease(U));
	M.Pace = (Phase.V1 - Phase.V0) * 6 * U * (1 - U) / Phase.Time;
	M.Stop = Phase.Stop;
	M.Worked = Phase.Stop >= 0 ? Now - Phase.T0 : 0;

	const FRow R = T.At(S);
	const double Round = 2 * UE_DOUBLE_PI * Wrap(S, T.Length) / T.Length;
	M.Bend = (T.At(S + 5).Yaw - T.At(S - 5).Yaw) / 10;
	M.Cart = BedAt(R);
	M.Front = AxleAt(R, M.Cart);
	const double Laps = Trips + FMath::FloorToDouble(S / T.Length);
	for (int32 K = 0; K < 4; ++K)
	{
		const double Radius = K < 2 ? RearRadius : FrontRadius;
		M.Spin[K] = Wrap(Laps * T.Lap.Rolled[K] + R.Rolled[K], 2 * UE_DOUBLE_PI * Radius) / Radius;
	}

	// ---- the hoist. Its hook follows the boom a moment late, which swings whatever hangs from it
	if (M.Stop >= 0)
	{
		const FStop& Stop = T.Stops[M.Stop];
		M.Hoist = HoistAt(Stop, M.Worked);
		const FVector Late = TipOf(HoistAt(Stop, M.Worked - .13));
		M.Tip = TipOf(M.Hoist);
		M.Hook = FVector(Late.X, Late.Y, M.Hoist.Hook);
	}
	else
	{
		M.Tip = TipOf(M.Hoist);
		const double Rope = M.Tip.Z - M.Hoist.Hook, Way = M.Speed / Cruise;
		M.Hook = FVector(M.Tip.X, M.Tip.Y, M.Hoist.Hook) + FVector(-M.Pace, -M.Bend * M.Speed * M.Speed, 0) * (Rope / 981)
			+ FVector(FMath::Sin(Round * 37), FMath::Sin(Round * 27 + 1), 0) * (1.3 * Way);
	}

	// ---- the salvage: on the deck, on the hook, or out of sight in the mound or the tub
	const double Sofar = (M.Worked - Settle) / Hoist;
	double Aboard = 0;
	for (int32 K = 0; K < NumPieces; ++K)
	{
		const FPiece& Piece = Pieces[K];
		const bool bLoading = M.Stop == 1;
		const double Mine = M.Stop >= 0 ? (Sofar - (bLoading ? K : NumPieces - 1 - K)) * Hoist : 0; // seconds into its own turn
		const double Moved = M.Stop >= 0 ? Ease((Mine - Takes) / (Lands - Takes)) : 0;
		const double On = M.Stop < 0 ? (Phase.bLaden ? 1 : 0) : bLoading ? Moved : 1 - Moved;
		Aboard += On;
		FMoment::FLoad& L = M.Load[K];
		L.bHung = M.Stop >= 0 && Mine > Takes && Mine < (Lands + LetsGo) / 2;
		L.bSeen = L.bHung || On >= 1;
		L.Foot = Piece.Slot;
		if (L.bHung)
		{
			L.Foot = M.Hook - FVector(0, 0, Piece.Tall);
			L.Turn = M.Hoist.Turn - T.Stops[M.Stop].Over[K].Turn; // it turns with the boom
		}
	}
	M.Cargo = Aboard / NumPieces;

	// ---- whoever walks beside it, facing the way they go. At a stop they turn to keep an eye on the valley
	const FVector2D Going = WalkerAt(T, S + 2) - WalkerAt(T, S - 2);
	M.Walker = WalkerAt(T, S);
	M.WalkerYaw = FMath::Atan2(Going.Y, Going.X);
	if (M.Stop >= 0) M.WalkerYaw += 1.15 * Ease((M.Worked - .9) / 1.5) * Ease((Working - .7 - M.Worked) / 1.5);
	M.WalkerZ = FloorAt(M.Walker);
	return M;
}
// <<< route

// >>> craft
// Every shape of the cart, in its own frame: X forward, Y right, Z up, centimetres. check/look.py compiles this block to draw it without Unreal.

enum EStuff : int32 { Frame, Cloth, Sway, Ember, StuffCount };

/** One row of the workshop's texture sheets. U runs along the grain and repeats every Span cm. The same rows as SunreachCamp.cpp. */
struct FBand { EStuff Stuff; float Lo, Hi, Span; };
const FBand Grey = { Frame, .005f, .212f, 130.f }, Warm = { Frame, .226f, .343f, 130.f }, Cord = { Frame, .411f, .464f, 34.f }, Wire = { Frame, .566f, .652f, 60.f },
	Copper = { Frame, .661f, .729f, 110.f }, Iron = { Frame, .739f, .777f, 80.f }, Enamel = { Frame, .786f, .855f, 210.f }, Leather = { Frame, .863f, .902f, 110.f },
	Clay = { Frame, .909f, .934f, 60.f }, Red = { Cloth, .015f, .110f, 250.f }, Ochre = { Cloth, .150f, .225f, 250.f }, Glow = { Ember, 0.f, 1.f, 100.f };

using FTint = FLinearColor;
// Earth and Stone are for the clay row, whose own colour is strong
const FTint White(.98f, .98f, .98f), Lamp(.85f, .40f, .10f), Earth(.20f, .33f, .42f), Stone(.46f, .96f, .98f), Rust(.66f, .17f, .10f), Gold(.95f, .62f, .22f), Cream(.98f, .97f, .92f);
inline FTint Dim(const FTint& C, const float K) { return FTint(FMath::Min(C.R * K, 1.f), FMath::Min(C.G * K, 1.f), FMath::Min(C.B * K, 1.f), C.A); }

struct FPoint
{
	FVector P = FVector(0, 0, 0);
	FVector Out = FVector(0, 0, 1);     // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D(0, 0);
	FTint C = White;
	FVector N = FVector(0, 0, 0);       // zero: worked out from the neighbours
};

/** Collects one part as triangles, a list per material. The camp's own way of building, cut down to what a cart needs. */
class FCraft
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FRandomStream Dice;
	FTransform At;                      // where the next shapes go
	double Foot = -1e9;                 // things darken a little where they meet this height

	explicit FCraft(const int32 Seed) : Dice(Seed) {}
	float Roll(const float A, const float B) { return float(Dice.FRandRange(A, B)); }
	void Put(const FVector& Where, const FQuat& Turn = FQuat::Identity) { At = FTransform(Turn, Where); }

	/** A sheet of NU by NV cells. bLoop joins the last column to the first. */
	template <class FMake> void Grid(const EStuff Stuff, const int32 NU, const int32 NV, const bool bLoop, FMake&& Make)
	{
		const int32 Wide = NU + 1, Num = Wide * (NV + 1);
		TArray<FPoint> Q;
		TArray<FVector> Sum;
		Q.Reserve(Num);
		Sum.Init(FVector(0, 0, 0), Num);
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				FPoint P = Make(I, J);
				P.P = At.TransformPosition(P.P);
				P.Out = At.TransformVectorNoScale(P.Out);
				if (!P.N.IsZero()) P.N = At.TransformVectorNoScale(P.N);
				Q.Add(P);
			}
		double Facing = 0;
		for (int32 J = 0; J < NV; ++J)
			for (int32 I = 0; I < NU; ++I)
			{
				const int32 A = J * Wide + I, B = A + 1, D = A + Wide, C = D + 1;
				const FVector Face = FVector::CrossProduct(Q[C].P - Q[A].P, Q[D].P - Q[B].P);
				Facing += Face | (Q[A].Out + Q[B].Out + Q[C].Out + Q[D].Out);
				for (const int32 K : { A, B, C, D }) Sum[K] += Face;
			}
		if (bLoop)
			for (int32 J = 0; J <= NV; ++J) { const FVector Both = Sum[J * Wide] + Sum[J * Wide + NU]; Sum[J * Wide] = Both; Sum[J * Wide + NU] = Both; }
		const double Flip = Facing < 0 ? -1 : 1;

		FSection& S = Sections[Stuff];
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FPoint& P = Q[K];
				const FVector N = (P.N.IsZero() ? Sum[K] * Flip : P.N).GetSafeNormal(UE_SMALL_NUMBER, P.Out.GetSafeNormal());
				// The normal maps need to know which way U and V run across the surface.
				const FPoint &L = Q[K - (I > 0)], &R = Q[K + (I < NU)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
				const FVector Pi = R.P - L.P, Pj = D.P - U.P;
				const FVector2D Ui = R.UV - L.UV, Uj = D.UV - U.UV;
				const double Det = Ui.X * Uj.Y - Ui.Y * Uj.X;
				FVector T = FVector(0, 0, 0), B = FVector(0, 0, 0);
				if (FMath::Abs(Det) > 1e-9)
				{
					T = (Pi * Uj.Y - Pj * Ui.Y) / Det;
					B = (Pj * Ui.X - Pi * Uj.X) / Det;
				}
				T = (T - N * (N | T)).GetSafeNormal();
				if (T.IsZero()) { FVector Unused; N.FindBestAxisVectors(T, Unused); }
				FTint C = P.C;
				if (Stuff == Frame || Stuff == Cloth)
				{
					// What faces the ground sees little sky. Moving parts get no other soft shade than the screen's.
					C = Dim(C, float(FMath::Lerp(.60, 1., Smooth(-.9, .15, N.Z)) * FMath::Lerp(.62, 1., Smooth(0, 16, P.P.Z - Foot))));
				}
				S.V.Add({ FVector3f(P.P), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, FVector2f(P.UV), C });
			}
		const auto Triangle = [&](const int32 A, const int32 B, const int32 C)
		{
			if (FVector::CrossProduct(Q[B].P - Q[A].P, Q[C].P - Q[A].P).SizeSquared() < 1e-6) return; // fans and points
			S.I.Append({ First + A, First + (Flip > 0 ? C : B), First + (Flip > 0 ? B : C) }); // Unreal's front faces wind the other way round
		};
		for (int32 J = 0; J < NV; ++J)
			for (int32 I = 0; I < NU; ++I)
			{
				const int32 A = J * Wide + I, B = A + 1, D = A + Wide, C = D + 1;
				Triangle(A, B, C);
				Triangle(A, C, D);
			}
	}

	/** A block with its edges taken off. */
	void Block(const FBand& B, const FVector& Centre, const FVector& Half, const FTint& Tint, const float Edge = .6f, const FQuat& Turn = FQuat::Identity)
	{
		const double Bevel = FMath::Min((double)Edge, Half.GetMin() * .45);
		const FVector In = Half - FVector(Bevel, Bevel, Bevel);
		const int32 Long = Half.X >= Half.Y && Half.X >= Half.Z ? 0 : Half.Y >= Half.Z ? 1 : 2;
		const float U0 = Roll(0, 1), V0 = Roll(0, 1);
		const FTint Worn = Dim(Tint, 1.25f);
		const auto Corner = [&](const FVector& P, const FVector& Out, const int32 Axis, const FTint& C)
		{
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			const int32 Along = Long != Axis ? Long : Half[One] >= Half[Two] ? One : Two, Across = 3 - Axis - Along;
			const double Room = B.Hi - B.Lo, Take = FMath::Min(2 * Half[Across] / B.Span, Room);
			FPoint Q;
			Q.P = Centre + Turn.RotateVector(P);
			Q.Out = Turn.RotateVector(Out);
			Q.UV = FVector2D(U0 + P[Along] / B.Span, B.Lo + (Room - Take) * V0 + Take * (.5 + .5 * P[Across] / Half[Across]));
			Q.C = C;
			return Q;
		};
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			for (const double Sign : { -1., 1. })
			{
				FVector Out(0, 0, 0);
				Out[Axis] = Sign;
				Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
				{
					FVector P(0, 0, 0);
					P[Axis] = Sign * Half[Axis]; P[One] = (I * 2 - 1) * In[One]; P[Two] = (J * 2 - 1) * In[Two];
					return Corner(P, Out, Axis, Tint);
				});
				if (Edge <= 0) continue;
				for (const double Other : { -1., 1. }) // the four edges that run along Axis
				{
					FVector Lean(0, 0, 0);
					Lean[One] = Sign; Lean[Two] = Other;
					Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
					{
						FVector P(0, 0, 0);
						P[Axis] = (I * 2 - 1) * In[Axis]; P[One] = Sign * (J ? In : Half)[One]; P[Two] = Other * (J ? Half : In)[Two];
						return Corner(P, Lean, One, Worn);
					});
				}
			}
		}
	}

	/** Turned round local Z. Line is radius and height, from the foot up and then down the inside if there is one. Sharp corners stay sharp. */
	void Lathe(const FBand& B, const TArray<FVector2D>& Line, const int32 Sides, const FTint& Tint, const FTransform& Own = FTransform::Identity)
	{
		double Widest = 0;
		for (const FVector2D& L : Line) Widest = FMath::Max(Widest, L.X);
		const double Turns = FMath::Max(1, FMath::RoundToInt32(2 * UE_DOUBLE_PI * Widest / B.Span)), U0 = Roll(0, 1);
		const auto Normal = [&Line](const int32 K) { const FVector2D D = Line[K + 1] - Line[K]; return FVector2D(D.Y, -D.X).GetSafeNormal(); };
		for (int32 K = 0; K + 1 < Line.Num(); ++K)
		{
			const double Long = (Line[K + 1] - Line[K]).Size();
			if (Long < .01) continue;
			const FVector2D Mine = Normal(K);
			FVector2D Ends[2] = { Mine, Mine };
			if (K > 0) { const FVector2D Other = Normal(K - 1); if ((Mine | Other) > .6) Ends[0] = (Mine + Other).GetSafeNormal(); }
			if (K + 2 < Line.Num()) { const FVector2D Other = Normal(K + 1); if ((Mine | Other) > .6) Ends[1] = (Mine + Other).GetSafeNormal(); }
			const double Take = FMath::Min(Long / B.Span, double(B.Hi - B.Lo));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = 2 * UE_DOUBLE_PI * (I % Sides) / Sides;
				const FVector Round(FMath::Cos(A), FMath::Sin(A), 0);
				FPoint Q;
				Q.P = Own.TransformPosition(Round * Line[K + J].X + FVector(0, 0, Line[K + J].Y));
				Q.N = Q.Out = Own.TransformVectorNoScale(Round * Ends[J].X + FVector(0, 0, Ends[J].Y));
				Q.UV = FVector2D(U0 + Turns * I / Sides, B.Hi - Take * J);
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** A round bar along a path. The grain runs along it. */
	void Tube(const FBand& B, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint, const bool bCaps = true)
	{
		const int32 Last = Path.Num() - 1;
		TArray<FVector> Along, Side;
		TArray<double> Length;
		double Run = 0;
		for (int32 K = 0; K <= Last; ++K)
		{
			const FVector D = (Path[FMath::Min(K + 1, Last)] - Path[FMath::Max(K - 1, 0)]).GetSafeNormal();
			FVector X = K ? Side[K - 1] : FMath::Abs(D.Z) < .9 ? FVector(0, 0, 1) : FVector(1, 0, 0);
			X = (X - D * (D | X)).GetSafeNormal();
			if (K) Run += (Path[K] - Path[K - 1]).Size();
			Along.Add(D); Side.Add(X); Length.Add(Run);
		}
		const auto Radius = [&Radii](const int32 K) { return Radii[FMath::Min(K, Radii.Num() - 1)]; };
		const double U0 = Roll(0, 1), Room = B.Hi - B.Lo, Take = FMath::Min(2 * UE_DOUBLE_PI * Radius(0) / B.Span, Room), V0 = B.Lo + (Room - Take) * Roll(0, 1);
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = 2 * UE_DOUBLE_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		Grid(B.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FPoint Q;
			Q.N = Q.Out = Spoke(I, K);
			Q.P = Path[K] + Q.N * Radius(K);
			Q.UV = FVector2D(U0 + Length[K] / B.Span, V0 + Take * I / Sides);
			Q.C = Tint;
			return Q;
		});
		if (!bCaps) return;
		for (const int32 K : { 0, Last })
		{
			if (Radius(K) < .8) continue;
			const FVector Out = Along[K] * (K ? 1. : -1.);
			const double Fit = FMath::Min(1. / B.Span, Room * .48 / Radius(K));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = 2 * UE_DOUBLE_PI * (I % Sides) / Sides, R = J * Radius(K);
				FPoint Q;
				Q.N = Q.Out = Out;
				Q.P = Path[K] + Spoke(I, K) * R;
				Q.UV = FVector2D(U0 + FMath::Cos(A) * R * Fit, (B.Lo + B.Hi) * .5 + FMath::Sin(A) * R * Fit);
				Q.C = Dim(Tint, 1.1f);
				return Q;
			});
		}
	}
	void Pole(const FBand& B, const FVector& A, const FVector& Z, const double R0, const double R1, const int32 Sides, const FTint& Tint) { Tube(B, { A, Z }, { R0, R1 }, Sides, Tint); }

	/** Cord or wire wound round something. */
	void Coil(const FVector& Centre, const FVector& Axis, const double Radius, const int32 Turns, const double Thick = .9, const FBand& B = Cord, const FTint& Tint = White, const int32 Steps = 10)
	{
		FVector X, Y;
		const FVector D = Axis.GetSafeNormal();
		D.FindBestAxisVectors(X, Y);
		TArray<FVector> Path;
		for (int32 K = 0; K <= Turns * Steps; ++K)
		{
			const double A = 2 * UE_DOUBLE_PI * K / Steps;
			Path.Add(Centre + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * Radius + D * Thick * 1.9 * (K / (double)Steps - Turns * .5));
		}
		Tube(B, Path, { Thick }, 5, Tint, false);
	}
	void Ball(const FVector& Centre, const double R, const FBand& B = Copper)
	{
		TArray<FVector2D> Line;
		for (int32 K = 0; K <= 5; ++K) Line.Add(FVector2D(FMath::Max(FMath::Sin(K * UE_DOUBLE_PI / 5), .002), -FMath::Cos(K * UE_DOUBLE_PI / 5)) * R);
		Lathe(B, Line, 9, White, FTransform(Centre));
	}
	/** An iron eye to lift by, standing on local Z. */
	void Eye(const FVector& Foot_, const double Top)
	{
		TArray<FVector> Path;
		const double R = 3.6;
		for (int32 K = 0; K <= 10; ++K) { const double A = 2 * UE_DOUBLE_PI * K / 10; Path.Add(FVector(Foot_.X, Foot_.Y + R * FMath::Sin(A), Top - R + .8 + R * FMath::Cos(A))); }
		Tube(Iron, Path, { .95 }, 6, White, false);
		Pole(Iron, Foot_, FVector(Foot_.X, Foot_.Y, Top - 2 * R + .8), 1.7, 1.3, 7, White);
	}

	int32 Triangles() const { int32 N = 0; for (const FSection& S : Sections) N += S.I.Num() / 3; return N; }

private:
	static double Smooth(const double A, const double B, const double X) { return Ease((X - A) / (B - A)); }
};

/** Turns a lathe's upright axis to point along +Y, as an axle does, or along +X. */
const FQuat Axlewise(FVector(1, 0, 0), -UE_DOUBLE_HALF_PI), Endwise(FVector(0, 1, 0), UE_DOUBLE_HALF_PI);
inline FQuat About(const FVector& Axis, const double Degrees) { return FQuat(Axis, Degrees * UE_DOUBLE_PI / 180); }

/** A back wheel, its hub at the origin and its outer face towards +Y. Ash and iron, with one spoke replaced by a bar. */
inline void MakeBackWheel(FCraft& M)
{
	const FTransform Own(Axlewise);
	M.Lathe(Iron, { { 40.6, -4.4 }, { 43, -4.6 }, { 43, 4.6 }, { 40.6, 4.4 } }, 32, White, Own);
	M.Lathe(Warm, { { 34.6, 3.5 }, { 34.6, -3.5 }, { 41, -3.7 } }, 32, Dim(White, .8f), Own);
	M.Lathe(Warm, { { 41, 3.7 }, { 34.6, 3.5 } }, 32, Dim(White, .9f), Own);
	for (int32 K = 0; K < 16; ++K) // cleats
	{
		const double A = K * 22.5;
		M.Block(Iron, About(FVector(0, 1, 0), A).RotateVector(FVector(43.2, 0, 0)), FVector(.8, 4.1, 1.5), Dim(White, M.Roll(.8f, 1.1f)), .3f, About(FVector(0, 1, 0), A) * About(FVector(1, 0, 0), K & 1 ? 14 : -14));
	}
	for (int32 K = 0; K < 8; ++K)
	{
		const FVector D = About(FVector(0, 1, 0), 45 * K + 11).RotateVector(FVector(1, 0, 0));
		if (K == 3) M.Pole(Iron, D * 7 + FVector(0, .5, 0), D * 36, 1.5, 1.5, 7, White);
		else M.Pole(Grey, D * 6, D * 36, 2.5, 1.9, 7, Dim(White, M.Roll(.8f, 1.f)));
		if (K == 6) M.Coil(D * 22, D, 2.5, 5, .7); // and one bound where it split
	}
	M.Lathe(Grey, { { .05, -9 }, { 6.6, -9 }, { 8.6, -4 }, { 8.6, 4 }, { 6.4, 8.5 } }, 12, Dim(White, .8f), Own);
	M.Lathe(Copper, { { 7.1, 5.6 }, { 7.3, 8.4 }, { 4.6, 10.6 }, { .05, 11.2 } }, 12, White, Own);
	for (const double Y : { -6.5, 4.6 }) M.Lathe(Iron, { { 8, -1 }, { 9.1, -1 }, { 9.1, 1 }, { 8, 1 } }, 12, White, FTransform(Axlewise, FVector(0, Y, 0)));
}

/** A front wheel: a machine's own, pressed from one plate, with its ribs still on it. */
inline void MakeFrontWheel(FCraft& M)
{
	const FTransform Own(Axlewise);
	M.Lathe(Iron, { { 27, -4 }, { 30, -4.2 }, { 30, 4.2 }, { 27, 4 }, { 26, 1.6 }, { 10, -.4 }, { 8, 2 } }, 26, White, Own);
	M.Lathe(Iron, { { .05, -3.4 }, { 26, -2.4 }, { 27, -4 } }, 26, Dim(White, .7f), Own);
	for (int32 K = 0; K < 13; ++K)
		M.Block(Iron, About(FVector(0, 1, 0), K * 360. / 13).RotateVector(FVector(30.2, 0, 0)), FVector(.8, 3.8, 1.6), White, .3f, About(FVector(0, 1, 0), K * 360. / 13));
	for (int32 K = 0; K < 5; ++K)
	{
		const FQuat Q = About(FVector(0, 1, 0), 72 * K);
		const bool bLost = K == 2; // one glazed rib has been replaced in copper
		M.Block(bLost ? Copper : Enamel, Q.RotateVector(FVector(17.5, 1.9, 0)), FVector(8, 1.3, 3.2), Dim(White, bLost ? .9f : 1.f), .6f, Q * About(FVector(0, 0, 1), 7));
		M.Lathe(Iron, { { 1.2, 0 }, { 1.2, 1.2 }, { .05, 1.5 } }, 6, White, FTransform(Axlewise, Q.RotateVector(FVector(22.6, 3.4, 0))));
	}
	M.Lathe(Copper, { { 7.6, 1.5 }, { 7, 6 }, { 4.4, 8 }, { .05, 8.4 } }, 12, White, Own);
}

/** The cart itself: everything that rides on the deck and never comes off. The ground is at zero, midway between the axles. */
inline void MakeBed(FCraft& M)
{
	const double Deck = 79.8, Tail = -128, Pin = Base / 2;
	// ---- two long timbers on a back axle
	for (const double S : { -1., 1. })
	{
		M.Block(Grey, FVector(-16, S * 30, 71), FVector(112, 4.6, 5.2), Dim(White, S < 0 ? .78f : .88f), 1.f);
		M.Block(Iron, FVector(97, S * 30, 71), FVector(1.2, 5.4, 6), White, .4f);
		for (int32 K = 0; K < 3; ++K) M.Block(Iron, FVector(-Pin, S * 37, 51.5 + 2.6 * K), FVector(12 + 7 * K, 3.2, 1.1), White, .3f); // leaf springs
		for (const double E : { -25., 25. }) M.Pole(Iron, FVector(-Pin + E, S * 37, 57), FVector(-Pin + E, S * 34, 67), 1.3, 1.3, 6, White);
		M.Block(Iron, FVector(-Pin, S * 37, 46), FVector(5, 3.8, 4.5), White, .6f);
		M.Coil(FVector(-Pin, S * 37, 53.5), FVector(1, 0, 0), 5.4, 3, .6, Wire);
	}
	M.Pole(Iron, FVector(-Pin, -54, RearRadius), FVector(-Pin, 54, RearRadius), 3.1, 3.1, 9, White);
	for (const double X : { -118., -84., -34., 4. }) M.Block(Grey, FVector(X, 0, 72.5), FVector(4, 48, 3.4), Dim(White, .7f), .7f);
	// ---- the pin and its turntable, over the front axle
	M.Block(Grey, FVector(Pin, 0, 71.5), FVector(9, 35, 5), Dim(White, .85f), 1.f);
	for (const double S : { -1., 1. }) M.Block(Iron, FVector(Pin, S * 21, 71.5), FVector(9.6, 2, 5.6), White, .4f);
	M.Lathe(Iron, { { 10, 62.2 }, { 21, 62.2 }, { 21, 66.4 }, { 10, 66.4 } }, 20, White, FTransform(FVector(Pin, 0, 0)));
	// ---- planks: along the back, across the front
	for (int32 K = 0; K < 6; ++K)
	{
		const double Short = K == 1 ? 7 : M.Roll(0, 2.5f), Y = -43 + 17.2 * K;
		M.Block(K == 4 ? Warm : Grey, FVector((Tail + Short + 11) / 2, Y, 78), FVector((11 - Tail - Short) / 2, 8.25, 1.8), Dim(White, M.Roll(.78f, 1.f)), .6f);
		for (const double X : { -118., -34. }) for (const double O : { -4.5, 4.5 }) M.Block(Iron, FVector(X + M.Roll(-1, 1), Y + O, 79.8), FVector(.8, .8, .2), White, 0);
	}
	for (int32 K = 0; K < 5; ++K) M.Block(K == 3 ? Warm : Grey, FVector(19.8 + 17.3 * K, M.Roll(-1, 1), 78), FVector(8.2, 36, 1.8), Dim(White, M.Roll(.8f, 1.f)), .6f);

	// ---- plates from two different machines keep the back wheels' mud off the load
	for (const double S : { -1., 1. })
		for (const double Skin : { 1., -1. })
			M.Grid(Frame, 12, 2, false, [&](const int32 I, const int32 J)
			{
				const double Long = S < 0 ? 62 : 54, A = (90 + (I / 6. - 1) * Long) * UE_DOUBLE_PI / 180, Dent = S > 0 && I == 4 && J == 1 ? -1.6 : 0;
				const double R = 50.5 + (J == 1 ? 1.1 : 0) + Dent + (Skin < 0 ? -1.1 : 0);
				FPoint Q;
				Q.P = FVector(-Pin + FMath::Cos(A) * R, S * (60.5 + (J - 1) * 7.4), RearRadius + FMath::Sin(A) * R);
				Q.Out = FVector(FMath::Cos(A), 0, FMath::Sin(A)) * Skin;
				const FBand& B = S < 0 ? Enamel : Copper;
				Q.UV = FVector2D(A * R / B.Span, FMath::Lerp(B.Lo, B.Hi, .2f + .3f * J));
				Q.C = Dim(White, Skin < 0 ? .4f : S < 0 ? 1.f : .85f);
				return Q;
			});
	for (const double S : { -1., 1. })
		for (const double D : { 40., 90., 140. })
		{
			const double A = D * UE_DOUBLE_PI / 180;
			M.Tube(Iron, { FVector(-Pin + FMath::Cos(A) * 44, S * 49, FMath::Max(76., RearRadius + FMath::Sin(A) * 36)), FVector(-Pin + FMath::Cos(A) * 49.5, S * 54, RearRadius + FMath::Sin(A) * 49.5), FVector(-Pin + FMath::Cos(A) * 49.5, S * 67, RearRadius + FMath::Sin(A) * 49.5) }, { 1. }, 6, White);
		}

	// ---- sides: a board on the left, cord on the right
	const double Posts[] = { -122, -58, 6 };
	for (const double S : { -1., 1. })
		for (const double X : Posts)
		{
			M.Pole(Warm, FVector(X, S * 47, 66), FVector(X + M.Roll(-1, 1), S * 48, 104), 2.3, 1.9, 7, Dim(White, M.Roll(.75f, .95f)));
			M.Block(Iron, FVector(X, S * 48.8, 73), FVector(3.2, 1.2, 4), White, .4f);
		}
	M.Block(Warm, FVector(-59, -45, 92), FVector(66, 1.5, 6), Dim(White, .85f), .6f, About(FVector(0, 1, 0), .8));
	for (const double X : Posts) M.Coil(FVector(X, -47, 92), FVector(0, 0, 1), 3.9, 3, .7);
	for (const double Z : { 101., 90. })
	{
		TArray<FVector> Path;
		for (int32 K = 0; K <= 16; ++K) { const double T = K / 16., Half = FMath::Abs(FMath::Sin(T * 2 * UE_DOUBLE_PI)); Path.Add(FVector(FMath::Lerp(-122., 6., T), 47.8 + .8 * Half, Z - 3.4 * Half)); }
		M.Tube(Cord, Path, { .85 }, 5, White, false);
		for (const double X : Posts) M.Coil(FVector(X, 47.9, Z), FVector(0, 0, 1), 2.7, 2, .7);
	}
	M.Block(Warm, FVector(Tail + 1.6, 0, 87.6), FVector(1.5, 46, 7.4), Dim(White, .92f), .6f);
	for (const double Y : { -28., 30. }) M.Block(Iron, FVector(Tail - .2, Y, 86), FVector(.7, 2.4, 9), White, .3f);
	// a strip of ochre on the tail, so the back is easy to see among grass
	M.Grid(Cloth, 8, 3, false, [&](const int32 I, const int32 J)
	{
		FPoint Q;
		Q.P = FVector(Tail - 1.3 - .5 * FMath::Sin(I * 1.9) * J / 3, -18 + 4.6 * I, 95.6 - 5 * J);
		Q.Out = FVector(-1, 0, 0);
		Q.UV = FVector2D(.35 + I * 4.6 / Ochre.Span, FMath::Lerp(Ochre.Lo, Ochre.Hi, .3f + .1f * J));
		return Q;
	});

	// ---- the mast, stepped through the deck and stayed to the front corners
	const double Top = 214;
	M.Tube(Grey, { FVector(Heel.X, 0, 62), FVector(Heel.X, .4, 110), FVector(Heel.X, -.3, 165), FVector(Heel.X, 0, Top) }, { 5.4, 5.2, 4.7, 4.1 }, 10, Dim(White, .92f));
	M.Block(Iron, FVector(Heel.X, 0, 81.4), FVector(9, 9, 1.6), White, .5f);
	for (int32 K = 0; K < 3; ++K) M.Block(Warm, FVector(Heel.X, 0, 85) + About(FVector(0, 0, 1), 120 * K + 60).RotateVector(FVector(8, 0, 0)), FVector(2.2, 3, 5), Dim(White, .8f), .7f, About(FVector(0, 0, 1), 120 * K + 60) * About(FVector(0, 1, 0), -18));
	M.Lathe(Iron, { { 5, -4.5 }, { 7.4, -4.5 }, { 7.4, -2.5 }, { 6, -2.5 } }, 12, White, FTransform(Heel));
	M.Coil(FVector(Heel.X, 0, 140), FVector(0, 0, 1), 5.6, 6, .8);
	M.Lathe(Iron, { { 4, -7 }, { 5.8, -7 }, { 5.8, 3 }, { 4, 3 } }, 12, White, FTransform(FVector(Heel.X, 0, Top - 4)));
	M.Lathe(Copper, { { 4.8, 0 }, { 5, 3 }, { 3, 7 }, { .05, 9 } }, 12, White, FTransform(FVector(Heel.X, 0, Top - 1)));
	for (const double S : { -1., 1. })
	{
		M.Tube(Cord, { FVector(Heel.X + 3, S * 2, Top - 8), FVector(95, S * 30, 82) }, { .8 }, 5, White, false);
		M.Coil(FVector(92.5, S * 28.8, 87), FVector(-65, -S * 28, 124), 1.3, 5, .6);
		M.Block(Iron, FVector(96, S * 30.4, 80.6), FVector(2.2, 1.6, 2), White, .4f);
	}
	M.Pole(Iron, FVector(Heel.X, 0, Top + 6), FVector(Heel.X, 0, 276), .9, .7, 6, White);   // the pennant's staff
	M.Ball(FVector(Heel.X, 0, 277), 2);
	M.Tube(Iron, { FVector(Heel.X + 4, 0, 186), FVector(Heel.X + 16, 0, 196), FVector(Heel.X + 27, 0, 196), FVector(Heel.X + 30, 0, 193) }, { 1., 1., .9, .7 }, 6, White); // the lantern's arm
	M.Block(Iron, FVector(Heel.X + 4.6, 0, 185), FVector(.9, 2.4, 6), White, .3f);

	// ---- a hand winch on the mast. Its drum pays out the hoist
	M.Lathe(Cord, { { 4.6, -6 }, { 5.2, -3 }, { 5.2, 3 }, { 4.6, 6 } }, 12, White, FTransform(Axlewise, FVector(Heel.X + 12, 0, 97)));
	for (const double S : { -1., 1. }) { M.Lathe(Iron, { { .05, -.7 }, { 7.6, -.7 }, { 7.6, .7 }, { .05, .7 } }, 14, White, FTransform(Axlewise, FVector(Heel.X + 12, S * 7, 97))); M.Block(Iron, FVector(Heel.X + 9, S * 8.6, 91), FVector(6, .9, 11), White, .3f); }

	// ---- what always rides along: tools, a tarpaulin over something lumpy, and wire
	M.Put(FVector(-13, -25, Deck), About(FVector(0, 0, 1), 3));
	for (int32 K = 0; K < 2; ++K) M.Block(Warm, FVector(0, 0, 6 + 11.2 * K), FVector(13 - .3 * K, 19, 5.5), Dim(White, .8f + .08f * K), .7f);
	M.Block(Warm, FVector(-.6, 0, 24.5), FVector(13.8, 20, 1.8), White, .6f);
	for (const double S : { -1., 1. }) { M.Block(Iron, FVector(0, S * 13, 13), FVector(13.8, 1.5, 13.4), White, .3f); for (const double E : { -1., 1. }) M.Block(Copper, FVector(E * 12.6, S * 18.6, 3), FVector(1.4, 1.4, 3), White, .3f); }
	M.Tube(Leather, { FVector(0, -7, 26), FVector(0, -4, 30), FVector(0, 4, 30), FVector(0, 7, 26) }, { 1.1 }, 6, White);
	M.Pole(Grey, FVector(10, -23, 27.5), FVector(-9, 22, 28.5), 1.5, 1.3, 7, White);   // a bar and a hammer left on the lid
	M.Block(Iron, FVector(-7, 17.5, 28.9), FVector(2, 5.4, 2.1), White, .6f, About(FVector(0, 0, 1), 23));

	M.Put(FVector(-12, 25, Deck));
	const auto Lump = [](const double U, const double V)
	{
		const double X = U * 2 - 1, Y = V * 2 - 1, Edge = FMath::Max(FMath::Abs(X), FMath::Abs(Y)), Fall = Ease((1 - Edge) / .42);
		const double High = 21 + 7 * FMath::Sin(X * 2.1 + .6) + 4 * FMath::Sin(Y * 3 - 1);
		return FVector(X * (15.5 - 1.5 * Fall) + .7 * FMath::Sin(Y * 9), Y * (20.5 - 2 * Fall) + .7 * FMath::Sin(X * 8), .8 + High * Fall - 1.5 * FMath::Square(FMath::Cos(Y * 4.7)) * Fall + .5 * FMath::Sin(X * 13 + Y * 7) * Fall);
	};
	M.Grid(Cloth, 12, 14, false, [&](const int32 I, const int32 J)
	{
		FPoint Q;
		Q.P = Lump(I / 12., J / 14.);
		Q.UV = FVector2D(.3 + J * .012, FMath::Lerp(Red.Lo, Red.Hi, .1f + .8f * I / 12.f));
		Q.C = Dim(White, .92f);
		return Q;
	});
	for (const double V : { .3, .7 })
	{
		TArray<FVector> Path;
		for (int32 K = 0; K <= 12; ++K) Path.Add(Lump(K / 12., V) + FVector(0, 0, .5));
		M.Tube(Cord, Path, { .7 }, 5, White, false);
	}
	M.Put(FVector(-44, 29, Deck + 15.5));
	M.Lathe(Wire, { { 10, -6.6 }, { 10.8, -3 }, { 10.3, 1 }, { 11, 4 }, { 10, 6.6 } }, 16, White, FTransform(Axlewise));
	for (const double S : { -1., 1. }) M.Lathe(Warm, { { .05, -1 }, { 15, -1 }, { 15, 1 }, { .05, 1 } }, 18, Dim(White, .9f), FTransform(Axlewise, FVector(0, S * 7.6, 0)));
	M.Pole(Iron, FVector(0, -11, 0), FVector(0, 11, 0), 1.6, 1.6, 7, White);
	M.Put(FVector(0, 0, 0));
	// glazed plates stood on edge behind the mast
	for (int32 K = 0; K < 2; ++K) M.Block(Enamel, FVector(9 + 3 * K, 8 + 13 * K, 93 - 3 * K), FVector(1, 17 - 3 * K, 13 - 3 * K), Dim(White, 1.f - .15f * K), .5f, About(FVector(0, 1, 0), 8) * About(FVector(1, 0, 0), 4 - 9 * K));
	// a coil of spare rope and a water bottle on the right side
	M.Coil(FVector(-30, 51.5, 90), FVector(0, 1, .12), 7.5, 4, .9);
	M.Lathe(Leather, { { .05, 0 }, { 4, .6 }, { 4.8, 6 }, { 4, 13 }, { 1.6, 16 }, { 1.6, 19 }, { .05, 19 } }, 10, White, FTransform(About(FVector(1, 0, 0), 6), FVector(-9, 51.8, 79)));
	M.Tube(Leather, { FVector(-9, 50, 97), FVector(-9, 49, 103) }, { .6 }, 5, White, false);
}

/** What steers: the front axle, and the drive taken from a machine that pulls the whole cart. The ground is at zero, under the pin. */
inline void MakeBogie(FCraft& M)
{
	M.Lathe(Iron, { { 11, 55 }, { 20, 55 }, { 20, 60 }, { 11, 60 } }, 20, Dim(White, .9f));
	M.Block(Iron, FVector(0, 0, 48), FVector(8, 13, 9), White, 1.f);
	M.Block(Grey, FVector(0, 0, 38), FVector(6.5, 35, 4.6), Dim(White, .8f), .9f);
	M.Pole(Iron, FVector(0, -43, FrontRadius), FVector(0, 43, FrontRadius), 2.7, 2.7, 9, White);
	for (const double S : { -1., 1. })
	{
		M.Block(Iron, FVector(0, S * 30, 34.5), FVector(4.6, 2.6, 6), White, .5f);
		M.Block(Iron, FVector(30, S * 13.5, 36), FVector(34, 2, 2.8), White, .5f);
		M.Pole(Iron, FVector(2, S * 29, 34), FVector(44, S * 14, 35), 1.3, 1.3, 6, White);
	}
	// ---- the drive: a barrel on its side, glazed at the nose, its windings open to the air where a shell is missing
	const auto On = [](const double X) { return FTransform(Endwise, FVector(X, 0, 47)); };
	M.Lathe(Iron, { { .05, 0 }, { 13, 0 }, { 14.6, 2 }, { 14.6, 6 }, { 12.6, 7 } }, 18, White, On(23));
	M.Lathe(Wire, { { 12.2, 0 }, { 12.9, 3 }, { 12.2, 6 }, { 12.9, 9 }, { 12.2, 12 }, { 12.9, 15 }, { 12.2, 18 } }, 18, FTint(.95f, .62f, .42f), On(30));
	for (int32 K = 0; K < 3; ++K) { const FVector D = About(FVector(1, 0, 0), 120 * K + 35).RotateVector(FVector(0, 0, 14)); M.Pole(Iron, FVector(26, 0, 47) + D, FVector(52, 0, 47) + D, 1.1, 1.1, 6, White); }
	M.Lathe(Iron, { { 12.6, 0 }, { 15, 0 }, { 15, 3 }, { 14.4, 3 } }, 18, White, On(48));
	M.Lathe(Enamel, { { 14.4, 0 }, { 15.2, 5 }, { 14.2, 12 }, { 11.2, 18 }, { 9.4, 19.5 } }, 18, White, On(51));
	M.Lathe(Copper, { { 9.4, 0 }, { 10.4, 1 }, { 10.4, 4.2 }, { 8.4, 5 }, { 7.9, 2.6 } }, 18, White, On(70));
	M.Lathe(Glow, { { 8, 2.4 }, { 5.4, 4.2 }, { .05, 4.9 } }, 16, Lamp, On(70)); // one amber eye, which was always there
	for (const double S : { -1., 1. }) // cheek plates. The left one is somebody's repair
		M.Block(S < 0 ? Copper : Enamel, FVector(59, S * 17.2, 49), FVector(12.5, 1.1, 8.6), Dim(White, S < 0 ? .85f : 1.f), .8f, About(FVector(0, 0, 1), -S * 11) * About(FVector(1, 0, 0), -S * 9));
	M.Block(Iron, FVector(68, 0, 33.5), FVector(3, 17, 2.4), White, .6f);
	// ---- a belt down to the axle, a pipe to carry off the heat, and a handle for whoever leads it
	TArray<FVector> Belt;
	for (int32 K = 0; K <= 24; ++K)
	{
		const double T = K / 24. * 2 * UE_DOUBLE_PI, Big = .5 + .5 * FMath::Cos(T), R = FMath::Lerp(5., 8., Ease(Big));
		Belt.Add(FVector(FMath::Lerp(0., 40., Ease(Big)) + R * FMath::Cos(T), 20.4, FMath::Lerp(31., 47., Ease(Big)) + R * FMath::Sin(T)));
	}
	M.Tube(Leather, Belt, { .9 }, 5, Dim(White, .8f), false);
	M.Lathe(Iron, { { .05, -1.6 }, { 5, -1.6 }, { 4.2, 0 }, { 5, 1.6 }, { .05, 1.6 } }, 12, White, FTransform(Axlewise, FVector(0, 20.4, FrontRadius)));
	M.Pole(Iron, FVector(40, 12, 47), FVector(40, 30, 47), 2, 2, 8, White);
	M.Tube(Copper, { FVector(44, -12, 52), FVector(50, -20, 54), FVector(57, -25, 60), FVector(59, -26, 72), FVector(58, -26, 92) }, { 3.2, 3, 2.8, 2.7, 2.7 }, 10, Dim(White, .9f), false);
	M.Lathe(Iron, { { 2.7, -3 }, { 3.9, -3 }, { 3.9, 3 }, { 2.9, 3 } }, 10, White, FTransform(FVector(58, -26, 90)));
	M.Lathe(Copper, { { 5, 96 }, { 5.2, 97 }, { .05, 100.5 } }, 10, Dim(White, .8f), FTransform(FVector(58, -26, 0)));
	M.Lathe(Copper, { { .05, 97.5 }, { 5, 96 } }, 10, Dim(White, .3f), FTransform(FVector(58, -26, 0)));
	for (int32 K = 0; K < 3; ++K) { const FVector D = About(FVector(0, 0, 1), 120 * K).RotateVector(FVector(2.9, 0, 0)); M.Pole(Iron, FVector(58, -26, 91) + D, FVector(58, -26, 97) + D, .5, .5, 5, White); }
	M.Coil(FVector(58, -26, 78), FVector(0, 0, 1), 3.3, 4, .6);
	M.Tube(Grey, { FVector(66, 0, 34), FVector(80, 0, 48), FVector(93, .6, 70), FVector(106, 0, 97) }, { 2.4, 2.2, 1.9, 1.7 }, 8, Dim(White, .95f));
	M.Pole(Warm, FVector(106, -11, 97), FVector(106, 11, 97), 1.7, 1.7, 8, White);
	for (const double S : { -1., 1. }) M.Coil(FVector(106, S * 7, 97), FVector(0, 1, 0), 2, 6, .55, Leather);
	M.Coil(FVector(91.5, .5, 67.5), FVector(13, 0, 22), 2.3, 5, .65);
}

/** Turns with the front wheels, and a little by itself. Its shaft is at the origin, along Y. */
inline void MakeFlywheel(FCraft& M)
{
	M.Lathe(Iron, { { 11.4, -1.6 }, { 14.6, -2 }, { 14.6, 2 }, { 11.4, 1.6 }, { 11.4, -1.6 } }, 22, White, FTransform(Axlewise));
	for (int32 K = 0; K < 4; ++K) { const FVector D = About(FVector(0, 1, 0), 90 * K).RotateVector(FVector(1, 0, 0)); M.Pole(K ? Iron : Copper, D * 2.4, D * 12, 1.5, 1.1, 6, White); }
	M.Lathe(Copper, { { .05, -3 }, { 3.6, -3 }, { 3.6, 3.4 }, { .05, 4.4 } }, 10, White, FTransform(Axlewise));
}

/** The boom, from its heel at the origin along +X. */
inline void MakeBoom(FCraft& M)
{
	M.Tube(Warm, { FVector(7, 0, 0), FVector(70, 0, .8), FVector(150, 0, .6), FVector(Boom - 3, 0, 0) }, { 3.9, 3.9, 3.4, 2.7 }, 9, Dim(White, .95f));
	for (const double S : { -1., 1. }) M.Block(Iron, FVector(5, S * 4.6, 0), FVector(8, .9, 3), White, .5f);
	M.Coil(FVector(0, 0, 0), FVector(0, 0, 1), 6.1, 1, 1.1, Iron, White, 12);
	for (const double X : { 16., 74., 146. }) M.Coil(FVector(X, 0, .5), FVector(1, 0, 0), 4.3, 4, .7);
	M.Lathe(Iron, { { 2.5, -3 }, { 3.7, -3 }, { 3.7, 3 }, { 2.5, 3 } }, 10, White, FTransform(Endwise, FVector(Boom - 5, 0, 0)));
	for (const double S : { -1., 1. }) M.Block(Iron, FVector(Boom - 1, S * 2.6, -2), FVector(4, .6, 4.4), White, .5f);
	M.Lathe(Copper, { { .05, -1.7 }, { 4, -1.7 }, { 3, 0 }, { 4, 1.7 }, { .05, 1.7 } }, 12, White, FTransform(Axlewise, FVector(Boom, 0, -2)));
	M.Tube(Cord, { FVector(8, 0, 6), FVector(Boom / 2, 0, 5.2), FVector(Boom - 1, 0, 2.6) }, { .7 }, 5, White, false); // the hoist rope's run to the sheave
}

/** A metre of rope along +X. It is stretched to whatever length is wanted. */
inline void MakeRope(FCraft& M) { M.Tube(Cord, { FVector(0, 0, 0), FVector(100, 0, 0) }, { .8 }, 6, White, false); }

/** A block and its hook. The eye it takes hold of is at the origin. */
inline void MakeHook(FCraft& M)
{
	for (const double S : { -1., 1. }) M.Block(Warm, FVector(0, S * 2.3, 13), FVector(3.6, .8, 5.2), White, .7f);
	M.Lathe(Iron, { { .05, -1.3 }, { 3.2, -1.3 }, { 3.2, 1.3 }, { .05, 1.3 } }, 12, White, FTransform(Axlewise, FVector(0, 0, 14)));
	M.Pole(Iron, FVector(0, -3.6, 14), FVector(0, 3.6, 14), .8, .8, 6, White);
	M.Tube(Iron, { FVector(0, 0, 9), FVector(0, 0, 5), FVector(2.6, 0, 2.4), FVector(2.8, 0, -.6), FVector(0, 0, -2.2), FVector(-2.6, 0, -.6), FVector(-3, 0, 1.6) }, { 1.3, 1.2, 1.2, 1.3, 1.3, 1., .5 }, 7, White);
}

/** The lantern, hung from the origin. */
inline void MakeLantern(FCraft& M)
{
	M.Tube(Iron, { FVector(0, 0, 0), FVector(0, 0, -5) }, { .5 }, 5, White, false);
	M.Lathe(Copper, { { 6.6, -12 }, { 7, -11.4 }, { 4, -7.6 }, { 1.3, -5.4 }, { .05, -4.6 } }, 12, White);
	M.Lathe(Glow, { { .05, -23.6 }, { 3.8, -23.6 }, { 4.4, -18 }, { 3.6, -12 } }, 12, Dim(Lamp, .8f));
	M.Lathe(Copper, { { .05, -27.4 }, { 5.2, -26.6 }, { 5.8, -24.4 }, { 5, -23.4 }, { .05, -23.2 } }, 12, White);
	for (int32 K = 0; K < 4; ++K) { const FVector D = About(FVector(0, 0, 1), 90 * K + 45).RotateVector(FVector(5, 0, 0)); M.Pole(Iron, D + FVector(0, 0, -24), D + FVector(0, 0, -11.4), .45, .45, 5, White); }
}

/** A swallowtail from the staff at the origin, flying back. Vertex alpha is how far the cloth's material lets it stir. */
inline void MakePennant(FCraft& M)
{
	for (int32 Tongue = 0; Tongue < 2; ++Tongue)
		M.Grid(Sway, 9, 3, false, [&](const int32 I, const int32 J)
		{
			const double T = I / 9., V = J / 3., High = Tongue ? -11. : 0., Split = FMath::Max(0., T - .55) / .45;
			const double Upper = Tongue ? FMath::Lerp(High, High - 4.5, Split) : High - 1.5 * T, Lower = Tongue ? -22 + 2.5 * T : FMath::Lerp(-11., -6.5, Split);
			FPoint Q;
			Q.P = FVector(-T * (Tongue ? 58 : 64), 1.6 * FMath::Sin(T * 5.5) * T, FMath::Lerp(Upper, Lower, V) - 4 * T * T);
			Q.N = Q.Out = FVector(0, 1, 0);
			Q.UV = FVector2D(.704 + .05 * V, .72 + .15 * T);
			const FTint Dye = Tongue ? Gold : Rust;
			Q.C = FTint(Dye.R, Dye.G, Dye.B, float(.62 * T));
			return Q;
		});
}

/** The three things it fetches. Each stands on the origin and has its eye Tall above it. */
inline void MakePiece(FCraft& M, const int32 Which)
{
	M.Foot = -4;
	const double Tall = Pieces[Which].Tall;
	if (Which == 0) // a pressure tank on two saddles
	{
		const auto On = [](const double Y) { return FTransform(Axlewise, FVector(0, Y, 15.5)); };
		M.Lathe(Copper, { { .05, -25 }, { 6, -24.4 }, { 11, -21 }, { 13.4, -16 }, { 13.8, -4 }, { 13.2, 2 }, { 13.8, 8 }, { 13.4, 16 }, { 11, 21 }, { 6, 24.4 }, { .05, 25 } }, 18, White, On(0));
		for (const double Y : { -11., 11. }) { M.Lathe(Iron, { { 13.4, -1.6 }, { 14.9, -1.6 }, { 14.9, 1.6 }, { 13.4, 1.6 } }, 18, White, On(Y)); M.Block(Warm, FVector(0, Y, 2.6), FVector(11, 2.6, 2.6), Dim(White, .8f), .6f); }
		M.Tube(Iron, { FVector(0, 24, 15.5), FVector(0, 28, 15.5), FVector(0, 30, 18), FVector(0, 30, 22) }, { 1.8, 1.7, 1.6, 1.6 }, 8, White);
		M.Lathe(Iron, { { .05, -.6 }, { 4, -.6 }, { 4, .6 }, { .05, .6 } }, 10, FTint(.75f, .25f, .16f), FTransform(FVector(0, 30, 23)));
		M.Block(Enamel, FVector(9.6, -1, 25), FVector(3, 7, .8), White, .4f, About(FVector(0, 1, 0), 42));
		M.Eye(FVector(0, 0, 28.5), Tall);
	}
	else if (Which == 1) // a ring gear, missing teeth
	{
		M.Lathe(Iron, { { 14, 1 }, { 21, 1 }, { 21, 11.5 }, { 14, 11.5 }, { 14, 1 } }, 24, White);
		for (int32 K = 0; K < 16; ++K)
		{
			if (K == 5 || K == 6) continue;
			const FQuat Q = About(FVector(0, 0, 1), 22.5 * K);
			M.Block(Iron, Q.RotateVector(FVector(22.6, 0, 6.2)), FVector(2.3, 2.1, 4.8), Dim(White, M.Roll(.85f, 1.15f)), .7f, Q);
		}
		for (int32 K = 0; K < 4; ++K) { const FQuat Q = About(FVector(0, 0, 1), 90 * K + 20); M.Block(Iron, Q.RotateVector(FVector(10, 0, 6.5)), FVector(6, 2.2, 2.6), White, .6f, Q); }
		M.Lathe(Copper, { { .05, 0 }, { 6.4, 0 }, { 6.4, 15 }, { 4.6, 17 }, { .05, 17 } }, 14, White);
		M.Coil(FVector(17.5, 0, 6.9), FVector(0, 1, 0), 6.1, 3, .7);
		M.Eye(FVector(0, 0, 16), Tall);
	}
	else // a glazed motor drum with its cable still on
	{
		const auto On = [](const double X) { return FTransform(Endwise, FVector(X, 0, 17)); };
		M.Lathe(Iron, { { .05, -23 }, { 7, -23 }, { 8, -19 }, { 14.4, -18 }, { 15, -14 } }, 18, White, On(0));
		M.Lathe(Enamel, { { 14.8, -14 }, { 15.8, -11 }, { 16, 0 }, { 15.8, 7 }, { 14.8, 10 } }, 18, White, On(0));
		M.Lathe(Wire, { { 13, 10 }, { 13.6, 12 }, { 13, 14 }, { 13.6, 16 }, { 13, 18 } }, 18, FTint(.95f, .62f, .42f), On(0));
		M.Lathe(Copper, { { 14.8, 18 }, { 15, 20 }, { 9, 23 }, { .05, 23.6 } }, 18, Dim(White, .9f), On(0));
		for (const double X : { -12., 8. }) M.Block(Iron, FVector(X, 0, 1.8), FVector(2.6, 13, 1.8), White, .5f);
		M.Tube(Leather, { FVector(-20, 6, 24), FVector(-24, 9, 30), FVector(-20, 12, 34), FVector(-8, 13, 32), FVector(3, 15, 26), FVector(12, 17, 18), FVector(16, 18, 9) }, { 1.5 }, 7, FTint(.5f, .45f, .42f));
		M.Block(Iron, FVector(-2, 0, 33.4), FVector(6, 4, 1.4), White, .5f);
		M.Eye(FVector(-2, 0, 34), Tall);
	}
}

/** The soaking tub by the forge: the end of a great tank sunk in the ground, full of something dark that lifts rust. The ground is at zero. */
inline void MakeTub(FCraft& M)
{
	M.Foot = -4;
	M.Lathe(Copper, { { 47, -24 }, { 48.5, 4 }, { 49.5, 23 } }, 30, Dim(White, .72f));
	M.Lathe(Iron, { { 49.4, 22 }, { 52.4, 22.6 }, { 53, 26 }, { 51.4, 28.4 }, { 47.6, 28.4 }, { 46.4, 26 }, { 46, 12 } }, 30, White);
	M.Lathe(Iron, { { 46.3, 18.5 }, { 25, 18.4 }, { .05, 18.5 } }, 30, FTint(.10f, .12f, .115f));
	M.Lathe(Iron, { { 48.4, 4 }, { 50.4, 4.4 }, { 50.5, 7.4 }, { 48.8, 8 } }, 30, Dim(White, .8f));
	for (int32 K = 0; K < 10; ++K) M.Lathe(Iron, { { 1.5, 0 }, { 1.5, 1.2 }, { .05, 2 } }, 6, White, FTransform(About(FVector(0, 0, 1), 36 * K) * Endwise, About(FVector(0, 0, 1), 36 * K).RotateVector(FVector(50.2, 0, 5.8))));
	// a draining board across one edge, with a hook and a rag on it
	for (int32 K = 0; K < 3; ++K) M.Block(K == 1 ? Warm : Grey, About(FVector(0, 0, 1), -32).RotateVector(FVector(46, -11 + 11 * K, 30)), FVector(18 - 2 * (K == 2), 5.1, 1.4), Dim(White, M.Roll(.75f, .95f)), .5f, About(FVector(0, 0, 1), -32) * About(FVector(0, 1, 0), -3));
	M.Tube(Iron, { FVector(26, -40, 32.4), FVector(44, -24, 32.6), FVector(60, -10, 31.8), FVector(66, -8, 30), FVector(67, -13, 28.6) }, { .9 }, 6, White);
	// stones packed round its foot
	for (int32 K = 0; K < 11; ++K)
	{
		const double A = 32.7 * K + M.Roll(-7, 7);
		M.Block(Clay, About(FVector(0, 0, 1), A).RotateVector(FVector(54 + M.Roll(-1, 2), 0, 1)), FVector(M.Roll(4, 6), M.Roll(6, 9), M.Roll(4, 6.5f)), Dim(Stone, M.Roll(.6f, 1.f)), 1.9f, About(FVector(0, 0, 1), A + M.Roll(-12, 12)) * About(FVector(0, 1, 0), M.Roll(-12, 12)));
	}
}

/** The mound beside the ford trail: turned earth with the bones of a machine in it. Loose in the middle. The ground is at zero. */
inline void MakeMound(FCraft& M)
{
	M.Foot = -4;
	const auto Height = [](const double R, const double A) { return 19 * Ease((62 - R) / 46) - 5 * Ease((16 - R) / 14) + (2.2 * FMath::Sin(A * 3 + R * .11) + 1.5 * FMath::Sin(A * 5 - R * .17)) * Ease((60 - R) / 25) * Ease(R / 14) - 4 * Ease((R - 54) / 12); };
	M.Grid(Frame, 28, 11, true, [&](const int32 I, const int32 J)
	{
		const double A = 2 * UE_DOUBLE_PI * (I % 28) / 28, Wob = 1 + .07 * FMath::Sin(A * 2 + 1) + .05 * FMath::Sin(A * 5), R = 66 * J / 11., Clod = FMath::Sin((I % 28) * 12.9898 + J * 78.233) * 43758.5453, Lump = (Clod - FMath::FloorToDouble(Clod) - .5) * 4.4 * Ease((62 - R) / 20) * (J > 0);
		FPoint Q;
		Q.P = FVector(FMath::Cos(A) * R * Wob, FMath::Sin(A) * R * Wob, Height(R, A) + Lump);
		Q.UV = FVector2D(I / 7., FMath::Lerp(Clay.Lo, Clay.Hi, .2f + .6f * (J % 2)));
		Q.C = Dim(Earth, float(1 + Lump * .14));
		return Q;
	});
	const FBand* const Kinds[] = { &Iron, &Copper, &Iron, &Enamel, &Iron, &Clay };
	for (int32 K = 0; K < 26; ++K)
	{
		const double A = K * 2.4, R = 33 + 27 * FMath::Sqrt((K + .5) / 26) - (K % 4) * 2;
		const FBand& B = *Kinds[K % 6];
		const float S = M.Roll(2.6f, 6.2f);
		M.Block(B, FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Height(R, A) + .6), FVector(S * 1.5, S, S * .5), Dim(K % 6 == 5 ? Stone : White, M.Roll(.6f, 1.f)), 1.f,
			About(FVector(0, 0, 1), M.Roll(0, 360)) * About(FVector(0, 1, 0), M.Roll(-38, 38)) * About(FVector(1, 0, 0), M.Roll(-25, 25)));
	}
	for (int32 K = 0; K < 3; ++K) // ribs, and the spar they grew from
	{
		TArray<FVector> Path;
		TArray<double> Radii;
		for (int32 J = 0; J <= 9; ++J) { const double T = J / 9., A = (-8 + (118 - 14 * K) * T) * UE_DOUBLE_PI / 180, R = 40 - 5 * K; Path.Add(FVector(-36 + 17 * K - 4 * T, 54 - R * FMath::Sin(A) * .9, -4 + R * (1 - FMath::Cos(A)) * .82)); Radii.Add(2.8 - 1.9 * T); }
		M.Tube(K == 1 ? Copper : Iron, Path, Radii, 7, Dim(White, .9f));
	}
	M.Tube(Iron, { FVector(-52, 55, 1), FVector(-20, 56, 6), FVector(14, 52, 4) }, { 3.4, 3.8, 3. }, 8, Dim(White, .85f));
	// a spade stood in the edge, with a strip of red so nobody trips over the place
	M.Put(FVector(38, -47, 4), About(FVector(1, 0, 0), 9) * About(FVector(0, 1, 0), 7));
	M.Pole(Warm, FVector(0, 0, 8), FVector(0, 0, 84), 1.5, 1.3, 7, White);
	M.Pole(Warm, FVector(0, -6, 85), FVector(0, 6, 85), 1.4, 1.4, 7, White);
	M.Block(Iron, FVector(0, 0, -1), FVector(.7, 8, 11), White, .4f);
	M.Coil(FVector(0, 0, 66), FVector(0, 0, 1), 2, 3, .8, Cord);
	M.Grid(Cloth, 2, 5, false, [&](const int32 I, const int32 J) { FPoint Q; Q.P = FVector(1.8 + .6 * FMath::Sin(J * 1.3), -2 + 3.4 * I + .5 * J, 66 - 4 * J); Q.Out = FVector(1, 0, 0); Q.UV = FVector2D(.4 + .02 * I, FMath::Lerp(Red.Lo, Red.Hi, .2f + .1f * J)); return Q; });
	M.Put(FVector(0, 0, 0));
}

/** The parts that are drawn. */
enum EPart : int32 { Bed, Bogie, BackLeft, BackRight, FrontLeft, FrontRight, Flywheel, Derrick, Lift, Fall, Hook, Lantern, Pennant, Load0, Load1, Load2, Tub, Mound, PartCount };
// <<< craft

// >>> motion
// Where each part is at a moment. check/look.py compiles this too.

struct FPlace { FFrame At; double Long = 1; bool bSeen = true; }; // Long stretches the ropes along their X

inline FFrame Within(const FFrame& Outer, const FVector& O, const FQuat& Turn = FQuat::Identity)
{
	const auto Way = [&Outer, &Turn](const FVector& V) { const FVector W = Turn.RotateVector(V); return Outer.X * W.X + Outer.Y * W.Y + Outer.Z * W.Z; };
	FFrame F;
	F.O = Outer.Out(O); F.X = Way(FVector(1, 0, 0)); F.Y = Way(FVector(0, 1, 0)); F.Z = Way(FVector(0, 0, 1));
	return F;
}
/** A rope or boom from A to B, in the cart's frame. */
inline FPlace Between(const FFrame& Cart, const FVector& A, const FVector& B, const double Length)
{
	const FVector X = (B - A).GetSafeNormal(), Flat = FMath::Abs(X.Z) < .999 ? FVector(-X.Y, X.X, 0).GetSafeNormal() : FVector(0, 1, 0), Up = FVector::CrossProduct(X, Flat);
	const auto Way = [&Cart](const FVector& W) { return Cart.X * W.X + Cart.Y * W.Y + Cart.Z * W.Z; };
	FPlace P;
	P.At.O = Cart.Out(A); P.At.X = Way(X); P.At.Y = Way(FVector::CrossProduct(Up, X)); P.At.Z = Way(Up);
	P.Long = (B - A).Size() / Length;
	return P;
}

/** Seconds only stirs what has a life of its own: the flywheel's idling, the lantern and the pennant. */
inline FPlace PlaceAt(const FMoment& M, const int32 Part, const double Seconds)
{
	const FVector Right(0, 1, 0), Up(0, 0, 1), Ahead_(1, 0, 0), Masthead(Heel.X, 0, 211);
	const double Way = M.Speed / Cruise;
	FPlace P;
	P.At = M.Cart;
	switch (Part)
	{
	case Bed: break;
	case Bogie: P.At = M.Front; break;
	case BackLeft: P.At = Within(M.Cart, FVector(-Base / 2, -RearHalf, RearRadius), FQuat(Right, M.Spin[0]) * FQuat(Up, UE_DOUBLE_PI)); break;
	case BackRight: P.At = Within(M.Cart, FVector(-Base / 2, RearHalf, RearRadius), FQuat(Right, M.Spin[1])); break;
	case FrontLeft: P.At = Within(M.Front, FVector(0, -FrontHalf, FrontRadius), FQuat(Right, M.Spin[2]) * FQuat(Up, UE_DOUBLE_PI)); break;
	case FrontRight: P.At = Within(M.Front, FVector(0, FrontHalf, FrontRadius), FQuat(Right, M.Spin[3])); break;
	case Flywheel: P.At = Within(M.Front, FVector(40, 26.5, 47), FQuat(Right, 2 * M.Spin[3] + Wrap(Seconds * 1.7, 2 * UE_DOUBLE_PI))); break; // twice the wheel, so it comes round with it
	case Derrick: P = Between(M.Cart, Heel, M.Tip, Boom); break;
	case Lift: P = Between(M.Cart, Masthead, M.Tip + (Masthead - M.Tip).GetSafeNormal() * 3, 100); break;
	case Fall: P = Between(M.Cart, M.Tip - FVector(0, 0, 4), M.Hook + (M.Tip - M.Hook).GetSafeNormal() * 17.5, 100); break;
	case Hook:
	{
		const FVector Z = (M.Tip - M.Hook).GetSafeNormal();
		P.At = Within(M.Cart, M.Hook, FQuat::FindBetweenNormals(Up, Z) * FQuat(Up, M.Hoist.Turn));
		break;
	}
	case Lantern:
		P.At = Within(M.Cart, FVector(Heel.X + 30, 0, 193), FQuat(Right, FMath::Clamp(M.Pace / 981, -.1, .1) + .05 * Way * FMath::Sin(Seconds * 5.1) + .012 * FMath::Sin(Seconds * 1.3)) * FQuat(Ahead_, .035 * Way * FMath::Sin(Seconds * 4.3 + 1)));
		break;
	case Pennant: // streams back as it rolls. Standing, the breeze lays it over to the right, away from the hoist
		P.At = Within(M.Cart, FVector(Heel.X, 0, 273), FQuat(Up, .14 * FMath::Sin(Seconds * .9) + .05 * FMath::Sin(Seconds * 2.3) - 90 * M.Bend * Way - 2.1 * (1 - Ease(Way * 1.5))) * FQuat(Right, -(.34 - .22 * Ease(Way * 1.4))));
		break;
	case Load0: case Load1: case Load2:
		P.At = Within(M.Cart, M.Load[Part - Load0].Foot, FQuat(Up, M.Load[Part - Load0].Turn));
		P.bSeen = M.Load[Part - Load0].bSeen;
		break;
	default: // the tub and the mound stay where they are
	{
		const FVector2D& Where = Middle[Part - Tub];
		P.At = FFrame();
		P.At.O = FVector(Where.X, Where.Y, FloorAt(Where)); P.At.X = Ahead_; P.At.Y = Right; P.At.Z = Up;
	}
	}
	return P;
}
/** The shape of a part, in its own frame. The wheels, and the ropes, share theirs. */
inline void MakePart(FCraft& M, const int32 Part)
{
	switch (Part)
	{
	case Bed: MakeBed(M); break;
	case Bogie: MakeBogie(M); break;
	case BackLeft: case BackRight: MakeBackWheel(M); break;
	case FrontLeft: case FrontRight: MakeFrontWheel(M); break;
	case Flywheel: MakeFlywheel(M); break;
	case Derrick: MakeBoom(M); break;
	case Lift: case Fall: MakeRope(M); break;
	case Hook: MakeHook(M); break;
	case Lantern: MakeLantern(M); break;
	case Pennant: MakePennant(M); break;
	case Load0: case Load1: case Load2: MakePiece(M, Part - Load0); break;
	case Tub: MakeTub(M); break;
	case Mound: MakeMound(M); break;
	}
}
// <<< motion

// ---------------------------------------------------------------- into the world

const TCHAR* const Materials[] = { // the camp's own
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopCloth.M_WorkshopCloth"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCloth.M_RelayCloth"), // vertex alpha is how far it sways
	TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"),   // breathes by itself, in the vertex colour
};
static_assert(UE_ARRAY_COUNT(Materials) == StuffCount);

constexpr float Far = 11000, Small = 4500; // how far off the cart, and its little things, are drawn

UStaticMesh* Assemble(UObject* Owner, const FCraft& Craft, UMaterialInterface* const (&Skins)[StuffCount])
{
	FMeshDescription Shape;
	FStaticMeshAttributes Attributes(Shape);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals(), Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sides = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colours = Attributes.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();

	TArray<FStaticMaterial> Worn;
	TArray<FVertexInstanceID> Corners;
	for (int32 S = 0; S < StuffCount; ++S)
	{
		const FCraft::FSection& Section = Craft.Sections[S];
		if (!Skins[S] || Section.I.IsEmpty()) continue;
		const FName Slot(*FString::Printf(TEXT("Cart%d"), S));
		const FPolygonGroupID Group = Shape.CreatePolygonGroup();
		Slots[Group] = Slot;
		Worn.Add(FStaticMaterial(Skins[S], Slot));
		Corners.Reset(Section.V.Num());
		for (const FCraft::FVertex& V : Section.V)
		{
			const FVertexID Point = Shape.CreateVertex();
			Positions[Point] = V.P;
			const FVertexInstanceID Corner = Shape.CreateVertexInstance(Point);
			Normals[Corner] = V.N;
			Tangents[Corner] = V.T;
			Sides[Corner] = V.Side;
			Colours[Corner] = FVector4f(V.C.R, V.C.G, V.C.B, V.C.A); // linear. The mesh stores sRGB bytes, which is what these materials read
			UVs.Set(Corner, 0, V.UV);
			Corners.Add(Corner);
		}
		for (int32 K = 0; K + 2 < Section.I.Num(); K += 3)
		{
			const FVertexInstanceID Triangle[3] = { Corners[Section.I[K]], Corners[Section.I[K + 1]], Corners[Section.I[K + 2]] };
			Shape.CreateTriangle(Group, MakeArrayView(Triangle));
		}
	}
	if (Worn.IsEmpty()) return nullptr;
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner, NAME_None, RF_Transient);
	Mesh->bSupportRayTracing = false;
	Mesh->SetStaticMaterials(Worn);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true; // the only kind a packaged game has
	Params.bCommitMeshDescription = false;
	Params.bMarkPackageDirty = false;
	TArray<const FMeshDescription*> Levels;
	Levels.Add(&Shape);
	return Mesh->BuildFromMeshDescriptions(Levels, Params) ? Mesh : nullptr;
}

FTransform ToWorld(const FPlace& P)
{
	FTransform T(P.At.X, P.At.Y, P.At.Z, P.At.O);
	T.SetScale3D(FVector(P.Long, 1, 1));
	return T;
}
} // namespace RoadCart

FRoadCartPose SampleRoadCart(const double ServerSeconds)
{
	const RoadCart::FMoment M = RoadCart::MomentAt(ServerSeconds);
	FRoadCartPose Pose;
	Pose.Cart = FTransform(M.Cart.X, M.Cart.Y, M.Cart.Z, M.Cart.O);
	Pose.Escort = FTransform(FQuat(FVector(0, 0, 1), M.WalkerYaw), FVector(M.Walker.X, M.Walker.Y, M.WalkerZ));
	Pose.Cargo01 = float(M.Cargo);
	Pose.bStopped = M.Stop >= 0;
	return Pose;
}

namespace RoadCartRoute
{
double Period() { return RoadCart::Table().Period; }
FVector Yard() { const FVector2D& P = RoadCart::Middle[0]; return FVector(P.X, P.Y, RoadCart::FloorAt(P)); }
FVector Turnround() { const FVector2D& P = RoadCart::Middle[1]; return FVector(P.X, P.Y, RoadCart::FloorAt(P)); }
bool Covers(const FVector2D& XY) { return (XY - RoadCart::Middle[0]).SizeSquared() < 56. * 56. || (XY - RoadCart::Middle[1]).SizeSquared() < 66. * 66.; }
}

URoadCartComponent::URoadCartComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetMobility(EComponentMobility::Movable);
	SetCanEverAffectNavigation(false);
	SetIsReplicatedByDefault(false);
}

void URoadCartComponent::OnRegister()
{
	Super::OnRegister();
	const UWorld* World = GetWorld();
	if (bTried || !World || !World->IsGameWorld()) return;
	bTried = true;
	// Nobody to see it: a server, or a test without a view. SampleRoadCart still answers there.
	if (!GetOwner() || World->GetNetMode() == NM_DedicatedServer || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) || !Build()) SetComponentTickEnabled(false);
}

void URoadCartComponent::OnComponentDestroyed(const bool bDestroyingHierarchy)
{
	for (UStaticMeshComponent* C : Parts) if (C) C->DestroyComponent();
	Parts.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

UStaticMeshComponent* URoadCartComponent::Add(UStaticMesh* Mesh, const FTransform& Where, const float Cull, const bool bShadow, const bool bMoves)
{
	USceneComponent* Parent = bMoves ? this : GetOwner()->GetRootComponent(); // what stands still may not hang from what moves
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
	C->SetMobility(bMoves ? EComponentMobility::Movable : EComponentMobility::Static);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	if (!bShadow) C->SetAffectDistanceFieldLighting(false);
	C->SetCullDistance(Cull);
	C->SetWorldPositionOffsetDisableDistance(3500); // only the pennant stirs
	C->SetupAttachment(Parent);
	C->SetRelativeTransform(Where.GetRelativeTransform(Parent->GetComponentTransform()));
	C->RegisterComponent();
	return C;
}

bool URoadCartComponent::Build()
{
	using namespace RoadCart;
	const double Began = FPlatformTime::Seconds();
	UMaterialInterface* Skins[StuffCount] = {};
	int32 Missing = 0, Triangles = 0;
	for (int32 S = 0; S < StuffCount; ++S)
	{
		Skins[S] = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skins[S]) ++Missing;
	}
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Road Cart: %d borrowed materials missing. Run workshop_import.py and relay_import.py in the editor."), Missing);
	if (!Skins[Frame]) return false;
	if (Skins[Ember])
	{
		UMaterialInstanceDynamic* Light = UMaterialInstanceDynamic::Create(Skins[Ember], this);
		Light->SetScalarParameterValue(TEXT("Glow"), 1.8f);
		Skins[Ember] = Light;
	}

	Clock = ServerSeconds();
	const FMoment Now = MomentAt(Clock);
	UStaticMesh* Meshes[PartCount] = {};
	Parts.Init(nullptr, PartCount);
	for (int32 K = 0; K < PartCount; ++K)
	{
		const int32 Same = K == BackRight ? BackLeft : K == FrontRight ? FrontLeft : K == Fall ? Lift : K; // pairs share a mesh
		if (Same == K)
		{
			FCraft Craft(4100 + K);
			MakePart(Craft, K);
			Triangles += Craft.Triangles();
			Meshes[K] = Assemble(this, Craft, Skins);
		}
		if (!Meshes[Same]) continue;
		const bool bLittle = K == Flywheel || K == Hook || K == Lantern || K == Lift || K == Fall;
		const FPlace Place = PlaceAt(Now, K, Clock);
		Parts[K] = Add(Meshes[Same], ToWorld(Place), bLittle ? Small : Far, K != Lantern && K != Pennant, K < Tub);
		Parts[K]->SetVisibility(Place.bSeen);
	}
	UE_LOG(LogCalyx, Display, TEXT("Road Cart: %d triangles made in %.0f ms, %.1f s a round trip"), Triangles, (FPlatformTime::Seconds() - Began) * 1000, Table().Period);
	return true;
}

double URoadCartComponent::ServerSeconds() const
{
	const AGameStateBase* State = GetWorld()->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

void URoadCartComponent::Pose()
{
	using namespace RoadCart;
	const FMoment Now = MomentAt(Clock);
	for (int32 K = 0; K < Tub && K < Parts.Num(); ++K) // the tub and the mound stay put
	{
		if (!Parts[K]) continue;
		const FPlace Place = PlaceAt(Now, K, Clock);
		Parts[K]->SetVisibility(Place.bSeen);
		if (Place.bSeen) Parts[K]->SetWorldTransform(ToWorld(Place));
	}
}

void URoadCartComponent::TickComponent(const float Dt, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	// Small corrections to the server's clock become a slightly faster or slower cart. Large ones cannot be hidden.
	const double Server = ServerSeconds(), Off = Server - (Clock + Dt);
	Clock = FMath::Abs(Off) > 1.5 ? Server : Clock + Dt + FMath::Clamp(Off * Dt, -.5 * Dt, .5 * Dt);

	// Every frame close by, thirty times a second across the meadow, and hardly ever once it is too far off to be drawn.
	double Away = 0;
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (Viewer && Viewer->PlayerCameraManager) Away = (Viewer->PlayerCameraManager->GetCameraLocation() - RoadCart::MomentAt(Clock).Cart.O).Size();
	const float Wait = Away < 4500 ? 0.f : Away < RoadCart::Far + 500 ? 1.f / 30 : .25f;
	if (PrimaryComponentTick.TickInterval != Wait) SetComponentTickInterval(Wait);
	if (Away < RoadCart::Far + 500) Pose();
}
