// The building kit for the western valley. Included once, inside namespace WestReachSites in WestReachArt.cpp.
// It is the camp's builder (SunreachCamp.cpp) with road concrete, old hull plate and the ground's own earth added.

enum EStuff : int32 { Frame, Cloth, Stone, Hull, Sway, Ember, Earth, StuffCount };
const TCHAR* const Materials[] = {
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopCloth.M_WorkshopCloth"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopStone.M_WorkshopStone"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCasing.M_RelayCasing"), // flaking paint with rust under it
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCloth.M_RelayCloth"),   // vertex alpha is how far it sways
	TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"),
	TEXT("/Game/Hunt/Reach/Materials/M_ReachGround.M_ReachGround"), // mapped from the world, so it meets the meadow without a seam. Red is bare earth, blue is damp
};
static_assert(UE_ARRAY_COUNT(Materials) == StuffCount);

/** One row of a texture sheet. U runs along the grain and repeats every Span cm. */
struct FBand { EStuff Stuff; float Lo, Hi, Span; };
const FBand Grey = { Frame, .005f, .212f, 130.f }, Warm = { Frame, .226f, .343f, 130.f }, Carved = { Frame, .351f, .403f, 110.f },
	Cord = { Frame, .411f, .464f, 34.f }, Wire = { Frame, .566f, .652f, 60.f }, Copper = { Frame, .661f, .729f, 110.f },
	Iron = { Frame, .739f, .777f, 80.f }, Enamel = { Frame, .786f, .855f, 210.f }, Leather = { Frame, .863f, .902f, 110.f },
	Clay = { Frame, .909f, .934f, 60.f }, Yarn = { Frame, .943f, .995f, 50.f },
	Red = { Cloth, .015f, .110f, 250.f }, Ochre = { Cloth, .150f, .225f, 250.f }, Teal = { Cloth, .385f, .428f, 250.f },
	Concrete = { Stone, 0.f, 1.f, 100.f }, Plate = { Hull, 0.f, 1.f, 100.f }, Glow = { Ember, 0.f, 1.f, 100.f };

using FTint = FLinearColor;
const FTint White(.98f, .98f, .98f), Road(.50f, .47f, .39f), Broken(.60f, .55f, .44f), Soot(.17f, .13f, .085f), Hot(1.f, .22f, .030f), Lamp(.85f, .40f, .10f);
const FTint Forge(1.f, .62f, .36f); // copper drawn from Nell's fire, warmer than anything the Old World left
const FTint Rust(.66f, .17f, .10f), Gold(.95f, .62f, .22f), Cream(.98f, .97f, .92f), Lake(.14f, .38f, .46f), Char(.07f, .07f, .08f);

FTint Dim(const FTint& C, const float K) { return FTint(FMath::Min(C.R * K, 1.f), FMath::Min(C.G * K, 1.f), FMath::Min(C.B * K, 1.f), C.A); }
FQuat About(const FVector& Axis, const double Degrees) { return FQuat(Axis, FMath::DegreesToRadians(Degrees)); }
/** Turns a lathe's upright axis to point along +Y, as an axle does, or along +X. */
const FQuat Axlewise(FVector(1, 0, 0), -UE_DOUBLE_HALF_PI), Endwise(FVector(0, 1, 0), UE_DOUBLE_HALF_PI);

struct FPoint
{
	FVector P = FVector::ZeroVector;
	FVector Out = FVector::UpVector;    // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D::ZeroVector;
	FTint C = White;
	FVector N = FVector::ZeroVector;    // zero: worked out from the neighbours
};

/** Collects the pieces of one place into a list of triangles per material. */
class FCraft
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FRandomStream Dice;
	const FTransform Site;
	FTransform At;              // the piece being made, in the world
	double Floor = -1e9;        // things darken a little where they meet this height
	float Damp = .3f;           // the aged stone's moss and stain

	FCraft(const FTransform& InSite, const int32 Seed) : Dice(Seed), Site(InSite), At(InSite) {}
	float Roll(const float A, const float B) { return float(Dice.FRandRange(A, B)); }
	FVector Origin() const { return Site.GetLocation(); }

	/** Measured from the site's ground. */
	void Put(const FVector& Where, const FQuat& Turn = FQuat::Identity) { At = FTransform(Turn, Where) * Site; Floor = -1e9; }
	void Use(const FTransform& World) { At = World; Floor = -1e9; }
	/** Standing on the ground under the piece. */
	void Stand(const double X, const double Y, const double Yaw = 0)
	{
		At = FTransform(FRotator(0, Yaw, 0), FVector(X, Y, 0)) * Site;
		const FVector P = WestReach::Feet(FVector2D(At.GetLocation()));
		Floor = P.Z;
		At.SetLocation(P);
	}

	/** A sheet of NU by NV cells. bLoop joins the last column to the first. */
	void Grid(const EStuff Stuff, const int32 NU, const int32 NV, const bool bLoop, TFunctionRef<FPoint(int32, int32)> Make)
	{
		const int32 Wide = NU + 1, Num = Wide * (NV + 1);
		TArray<FPoint, TInlineAllocator<128>> Q;
		TArray<FVector, TInlineAllocator<128>> Sum;
		Q.Reserve(Num);
		Sum.Init(FVector::ZeroVector, Num);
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
			for (int32 J = 0; J <= NV; ++J)
			{
				const FVector Both = Sum[J * Wide] + Sum[J * Wide + NU];
				Sum[J * Wide] = Sum[J * Wide + NU] = Both;
			}
		const double Flip = Facing < 0 ? -1 : 1;

		FSection& S = Sections[Stuff];
		const FVector Zero = Origin();
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FPoint& P = Q[K];
				const FVector N = (P.N.IsZero() ? Sum[K] * Flip : P.N).GetSafeNormal(UE_SMALL_NUMBER, P.Out.GetSafeNormal());
				// The normal maps need to know which way U and V run across the surface.
				const FPoint &L = Q[K - (I > 0 ? 1 : 0)], &R = Q[K + (I < NU ? 1 : 0)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
				const FVector Pi = R.P - L.P, Pj = D.P - U.P;
				const FVector2D Ui = R.UV - L.UV, Uj = D.UV - U.UV;
				const double Det = Ui.X * Uj.Y - Ui.Y * Uj.X;
				FVector T = FVector::ZeroVector, B = FVector::ZeroVector;
				if (FMath::Abs(Det) > 1e-9)
				{
					T = (Pi * Uj.Y - Pj * Ui.Y) / Det;
					B = (Pj * Ui.X - Pi * Uj.X) / Det;
				}
				T = (T - N * (N | T)).GetSafeNormal();
				if (T.IsZero()) { FVector Unused; N.FindBestAxisVectors(T, Unused); }
				FTint C = P.C;
				if (Stuff != Ember && Stuff != Sway && Stuff != Earth) C = Dim(C, FMath::Lerp(.58f, 1.f, FMath::SmoothStep(0.f, 18.f, float(P.P.Z - Floor))));
				S.V.Add({ FVector3f(P.P - Zero), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, FVector2f(P.UV), C });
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
	void Block(const FBand& B, const FVector& Centre, const FVector& Half, const FTint& Tint, const double Edge = .6, const FQuat& Turn = FQuat::Identity)
	{
		const double Bevel = FMath::Min(Edge, Half.GetMin() * .45);
		const FVector In = Half - FVector(Bevel);
		const int32 Long = Half.X >= Half.Y && Half.X >= Half.Z ? 0 : Half.Y >= Half.Z ? 1 : 2;
		const float U0 = Roll(0, 1), V0 = Roll(0, 1);
		const FTint Worn = Dim(Tint, 1.25f);
		const auto Map = [&](const FVector& P, const int32 Axis)
		{
			if (Aged(B)) return FVector2D(Damp, V0);
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			const int32 Along = Long != Axis ? Long : Half[One] >= Half[Two] ? One : Two, Across = 3 - Axis - Along;
			const double Room = B.Hi - B.Lo, Take = FMath::Min(2 * Half[Across] / B.Span, Room);
			return FVector2D(U0 + P[Along] / B.Span, B.Lo + (Room - Take) * V0 + Take * (.5 + .5 * P[Across] / Half[Across]));
		};
		const auto Corner = [&](const FVector& P, const FVector& Out, const int32 Axis, const FTint& C)
		{
			FPoint Q;
			Q.P = Centre + Turn.RotateVector(P);
			Q.Out = Turn.RotateVector(Out);
			Q.UV = Map(P, Axis);
			Q.C = C;
			return Q;
		};
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			for (const double Sign : { -1., 1. })
			{
				FVector Out = FVector::ZeroVector;
				Out[Axis] = Sign;
				Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
				{
					FVector P = FVector::ZeroVector;
					P[Axis] = Sign * Half[Axis]; P[One] = (I * 2 - 1) * In[One]; P[Two] = (J * 2 - 1) * In[Two];
					return Corner(P, Out, Axis, Tint);
				});
				for (const double Other : { -1., 1. }) // the four edges that run along Axis
				{
					FVector Lean = FVector::ZeroVector;
					Lean[One] = Sign; Lean[Two] = Other;
					Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
					{
						FVector P = FVector::ZeroVector;
						P[Axis] = (I * 2 - 1) * In[Axis]; P[One] = Sign * (J ? In : Half)[One]; P[Two] = Other * (J ? Half : In)[Two];
						return Corner(P, Lean, One, Worn);
					});
				}
			}
		}
		for (int32 K = 0; K < 8; ++K)
		{
			const FVector Sign(K & 1 ? 1 : -1, K & 2 ? 1 : -1, K & 4 ? 1 : -1);
			Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
			{
				FVector P = In;
				const int32 Tip = J ? 2 : I;
				P[Tip] = Half[Tip];
				return Corner(P * Sign, Sign, 0, Worn);
			});
		}
	}

	/** An outline in X and Z, carried from Y0 to Y1. The outline may bend inwards as long as its middle can see every corner. */
	void Prism(const FBand& B, const TArray<FVector2D>& Outline, const double Y0, const double Y1, const FTint& Tint)
	{
		const int32 Num = Outline.Num();
		FVector2D Middle = FVector2D::ZeroVector;
		for (const FVector2D& P : Outline) Middle += P / Num;
		const float V0 = Roll(0, 1);
		const auto Map = [&](const double Along, const double Across) { return Aged(B) ? FVector2D(Damp, V0) : FVector2D(V0 + Along / B.Span, B.Lo + (B.Hi - B.Lo) * FMath::Clamp(.5 + Across / 200, 0., 1.)); };
		for (int32 K = 0; K < Num; ++K)
		{
			const FVector2D A = Outline[K], Z = Outline[(K + 1) % Num], Out = (A + Z) * .5 - Middle;
			Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
			{
				const FVector2D P = J ? Z : A;
				FPoint Q;
				Q.P = FVector(P.X, I ? Y1 : Y0, P.Y);
				Q.Out = FVector(Out.X, 0, Out.Y);
				Q.UV = Map(Q.P.Y, J * (Z - A).Size());
				Q.C = Tint;
				return Q;
			});
		}
		for (const double Y : { Y0, Y1 })
			Grid(B.Stuff, Num, 1, true, [&](const int32 I, const int32 J)
			{
				const FVector2D P = J ? Outline[I % Num] : Middle;
				FPoint Q;
				Q.P = FVector(P.X, Y, P.Y);
				Q.N = Q.Out = FVector(0, Y == Y0 ? FMath::Sign(Y0 - Y1) : FMath::Sign(Y1 - Y0), 0);
				Q.UV = Map(P.X, P.Y - Middle.Y);
				Q.C = Tint;
				return Q;
			});
	}

	/** Turned round local Z. Line is radius and height, from the foot up and then down the inside if there is one. Sharp corners stay sharp. */
	void Lathe(const FBand& B, const TArray<FVector2D>& Line, const int32 Sides, const FTint& Tint, const FTransform& Own = FTransform::Identity)
	{
		double Widest = 0;
		for (const FVector2D& L : Line) Widest = FMath::Max(Widest, L.X);
		const double Turns = FMath::Max(1, FMath::RoundToInt32(UE_TWO_PI * Widest / B.Span)), U0 = Roll(0, 1), Mossy = Roll(0, 1);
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
				const double A = UE_DOUBLE_TWO_PI * (I % Sides) / Sides;
				const FVector Round(FMath::Cos(A), FMath::Sin(A), 0);
				FPoint Q;
				Q.P = Own.TransformPosition(Round * Line[K + J].X + FVector(0, 0, Line[K + J].Y));
				Q.N = Q.Out = Own.TransformVectorNoScale(Round * Ends[J].X + FVector(0, 0, Ends[J].Y));
				Q.UV = Aged(B) ? FVector2D(Damp, Mossy) : FVector2D(U0 + Turns * I / Sides, B.Hi - Take * J);
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** A round bar along a path. The grain runs along it. The last radius holds for the rest of the way. */
	void Tube(const FBand& B, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint, const bool bCaps = true)
	{
		const int32 Last = Path.Num() - 1;
		TArray<FVector, TInlineAllocator<64>> Along, Side;
		TArray<double, TInlineAllocator<64>> Length;
		double Run = 0;
		for (int32 K = 0; K <= Last; ++K)
		{
			const FVector D = (Path[FMath::Min(K + 1, Last)] - Path[FMath::Max(K - 1, 0)]).GetSafeNormal();
			FVector X = K ? Side[K - 1] : FMath::Abs(D.Z) < .9 ? FVector::UpVector : FVector::ForwardVector;
			X = (X - D * (D | X)).GetSafeNormal();
			if (K) Run += (Path[K] - Path[K - 1]).Size();
			Along.Add(D); Side.Add(X); Length.Add(Run);
		}
		const auto Radius = [&Radii](const int32 K) { return Radii[FMath::Min(K, Radii.Num() - 1)]; };
		const double U0 = Roll(0, 1), Room = B.Hi - B.Lo, Take = FMath::Min(UE_DOUBLE_TWO_PI * Radius(0) / B.Span, Room), V0 = B.Lo + (Room - Take) * Roll(0, 1);
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = UE_DOUBLE_TWO_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		Grid(B.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FPoint Q;
			Q.N = Q.Out = Spoke(I, K);
			Q.P = Path[K] + Q.N * Radius(K);
			Q.UV = Aged(B) ? FVector2D(Damp, V0) : FVector2D(U0 + Length[K] / B.Span, V0 + Take * I / Sides);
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
				const double A = UE_DOUBLE_TWO_PI * (I % Sides) / Sides, R = J * Radius(K);
				FPoint Q;
				Q.N = Q.Out = Out;
				Q.P = Path[K] + Spoke(I, K) * R;
				Q.UV = Aged(B) ? FVector2D(Damp, V0) : FVector2D(U0 + FMath::Cos(A) * R * Fit, (B.Lo + B.Hi) * .5 + FMath::Sin(A) * R * Fit);
				Q.C = Dim(Tint, 1.1f);
				return Q;
			});
		}
	}

	/** A pole or bar, with a little bend to it. */
	void Pole(const FBand& B, const FVector& A, const FVector& Z, const double R0, const double R1, const int32 Sides, const FTint& Tint, const double Bend = 0)
	{
		if (Bend == 0) { Tube(B, { A, Z }, { R0, R1 }, Sides, Tint); return; }
		const FVector D = (Z - A).GetSafeNormal();
		FVector X, Y;
		D.FindBestAxisVectors(X, Y);
		const double Turn = Roll(0, 6.28f);
		const FVector Off = X * FMath::Cos(Turn) + Y * FMath::Sin(Turn);
		TArray<FVector> Path;
		TArray<double> Radii;
		for (int32 K = 0; K <= 6; ++K)
		{
			const double T = K / 6.;
			Path.Add(FMath::Lerp(A, Z, T) + Off * (FMath::Sin(T * UE_DOUBLE_PI) * Bend));
			Radii.Add(FMath::Lerp(R0, R1, T) * (1 + .05 * FMath::Sin(T * 11 + Turn)));
		}
		Tube(B, Path, Radii, Sides, Tint);
	}

	/** A line that hangs between two points. */
	void Rope(const FVector& A, const FVector& Z, const double Sag, const double Thick, const FBand& B = Cord, const FTint& Tint = White)
	{
		TArray<FVector> Path;
		const int32 Steps = Sag > 1 ? 10 : 2;
		for (int32 K = 0; K <= Steps; ++K) { const double T = double(K) / Steps; Path.Add(FMath::Lerp(A, Z, T) - FVector(0, 0, Sag * 4 * T * (1 - T))); }
		Tube(B, Path, { Thick }, 5, Tint, false);
	}

	/** Cord wound round a joint. */
	void Coil(const FVector& Centre, const FVector& Axis, const double Radius, const int32 Turns, const double Thick = .9, const FBand& B = Cord, const FTint& Tint = White)
	{
		FVector X, Y;
		const FVector D = Axis.GetSafeNormal();
		D.FindBestAxisVectors(X, Y);
		TArray<FVector> Path;
		for (int32 K = 0; K <= Turns * 10; ++K)
		{
			const double A = UE_DOUBLE_TWO_PI * K / 10;
			Path.Add(Centre + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * Radius + D * Thick * 1.9 * (K / 10. - Turns * .5));
		}
		Tube(B, Path, { Thick }, 5, Tint, false);
	}

	void Ball(const FBand& B, const FVector& Centre, const double R, const FTint& Tint)
	{
		TArray<FVector2D> Line;
		for (int32 K = 0; K <= 5; ++K) Line.Add(FVector2D(FMath::Max(FMath::Sin(K * UE_DOUBLE_PI / 5), .002), -FMath::Cos(K * UE_DOUBLE_PI / 5)) * R);
		Lathe(B, Line, 9, Tint, FTransform(Centre));
	}

	/** A cloth hung from the local origin, facing +X and -X alike. Shapes are sewn to both sides: centimetres, Z down from the top. */
	struct FShape { TArray<FVector2D> Outline; FTint C; };
	void Banner(const double Width, const double Height, const FTint& Field, const TArray<FShape>& Sign, const float Wind = .30f)
	{
		const double Trim = 15;
		const auto Hang = [&](const double Y, const double Z, const double Lift)
		{
			const double Down = FMath::Clamp(-Z / Height, 0., 1.3);
			FPoint Q;
			// Everything sewn on shares the field's normal and sway, so the layers move as one.
			Q.P = FVector(1.7 * Down * FMath::Sin(Y * .115 + Z * .045) + Lift, Y * (1 - .05 * Down), Z);
			Q.N = Q.Out = FVector::ForwardVector;
			Q.C.A = float(Wind * Down);
			return Q;
		};
		const auto Weave = [&](const double Y, const double Z) { return FVector2D(.702 + .056 * (Y / Width + .5), .715 + .17 * FMath::Clamp(-Z / Height, 0., 1.)); };
		const auto Dyed = [](FPoint Q, const FTint& C) { Q.C = FTint(C.R, C.G, C.B, Q.C.A); return Q; };
		Grid(Sway, 4, 9, false, [&](const int32 I, const int32 J)
		{
			const double Y = Width * (I / 4. - .5), Z = -(Height - Trim) * J / 9.;
			FPoint Q = Dyed(Hang(Y, Z, 0), Dim(Field, 1.f - .12f * (I & 1)));
			Q.UV = Weave(Y, Z);
			return Q;
		});
		Grid(Sway, 4, 3, false, [&](const int32 I, const int32 J) // the relay pennants' own toothed border
		{
			FPoint Q = Dyed(Hang(Width * (I / 4. - .5), -(Height - Trim) - Trim * J / 3., 0), White);
			Q.UV = FVector2D(.196 - .190 * J / 3., .645 + .26 * I / 4.);
			return Q;
		});
		for (const double Face : { -.9, .9 })
			for (const FShape& S : Sign)
			{
				const int32 Num = S.Outline.Num();
				FVector2D Middle = FVector2D::ZeroVector;
				for (const FVector2D& P : S.Outline) Middle += P / Num;
				Grid(Sway, Num, 3, true, [&](const int32 I, const int32 J)
				{
					const FVector2D P = FMath::Lerp(Middle, S.Outline[I % Num], J / 3.);
					FPoint Q = Dyed(Hang(P.X, P.Y, Face), S.C);
					Q.UV = Weave(P.X, P.Y);
					return Q;
				});
			}
	}

	/** A cord with small cloths on it, between two places in the world. */
	void Garland(const FVector& A, const FVector& Z, const double Sag, const int32 Flags, const double Size = 1)
	{
		Use(FTransform::Identity);
		const auto Along = [&](const double T) { return FMath::Lerp(A, Z, T) - FVector(0, 0, Sag * 4 * T * (1 - T)); };
		TArray<FVector> Path;
		for (int32 K = 0; K <= 14; ++K) Path.Add(Along(K / 14.));
		Tube(Cord, Path, { .6 * Size }, 5, White, false);
		const FTint Dyes[] = { Rust, Cream, Lake, Gold };
		const FVector Out = FVector::CrossProduct(FVector::UpVector, Z - A).GetSafeNormal();
		for (int32 F = 0; F < Flags; ++F)
		{
			const double T0 = (F + 1.) / (Flags + 1), Half = 7.5 * Size / (Z - A).Size(), Tall = Roll(17, 23) * Size, U0 = .702 + .03 * (F % 2), V0 = Roll(.715f, .80f);
			const FTint Dye = Dyes[F % 4];
			Grid(Sway, 2, 4, false, [&](const int32 I, const int32 J)
			{
				const double Down = J / 4., Taper = J < 3 ? 1 - .1 * Down : .12; // squared shoulders, then a point
				FPoint Q;
				Q.P = Along(T0 + (I - 1) * Half * Taper) - FVector(0, 0, Tall * Down);
				Q.N = Q.Out = Out;
				Q.UV = FVector2D(U0 + .013 * I, V0 + .08 * Down);
				Q.C = FTint(Dye.R, Dye.G, Dye.B, float(.34 * Down));
				return Q;
			});
		}
	}

	/** A cloth that stays where it is. Shape gives a point of it for U and V from 0 to 1. Its weave is one dyed row, or the workshop's patchwork without one. */
	void Sheet(const FBand* Dye, const int32 NU, const int32 NV, const FVector& Out, const FTint& Tint, TFunctionRef<FVector(double, double)> Shape)
	{
		Grid(Cloth, NU, NV, false, [&](const int32 I, const int32 J)
		{
			const double U = double(I) / NU, V = double(J) / NV;
			FPoint Q;
			Q.P = Shape(U, V);
			Q.Out = Out;
			Q.UV = Dye ? FVector2D(.3 + U * .7, FMath::Lerp(Dye->Lo, Dye->Hi, .06 + .88 * V)) : FVector2D(.02 + U, .006 + .365 * V);
			Q.C = Tint;
			return Q;
		});
	}

	int32 Triangles() const { int32 N = 0; for (const FSection& S : Sections) N += S.I.Num() / 3; return N; }

private:
	static bool Aged(const FBand& B) { return B.Stuff == Stone || B.Stuff == Hull; } // these map themselves from the world and read UV as damp and a seed
};

UStaticMesh* Assemble(UObject* Owner, const FCraft& Craft, TConstArrayView<EStuff> Wanted, UMaterialInterface* const (&Skins)[StuffCount])
{
	FMeshDescription Shape;
	FStaticMeshAttributes Attributes(Shape);
	Attributes.Register();
	int32 Vertices = 0, Triangles = 0;
	for (const EStuff S : Wanted) { Vertices += Craft.Sections[S].V.Num(); Triangles += Craft.Sections[S].I.Num() / 3; }
	Shape.ReserveNewVertices(Vertices);
	Shape.ReserveNewVertexInstances(Vertices);
	Shape.ReserveNewTriangles(Triangles);
	Shape.ReserveNewPolygons(Triangles);
	Shape.ReserveNewEdges(Triangles * 2);
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals(), Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sides = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colours = Attributes.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();

	TArray<FStaticMaterial> Worn;
	TArray<FVertexInstanceID> Corners;
	for (const EStuff S : Wanted)
	{
		const FCraft::FSection& Section = Craft.Sections[S];
		if (!Skins[S] || Section.I.IsEmpty()) continue;
		const FName Slot(*FString::Printf(TEXT("West%d"), int32(S)));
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
