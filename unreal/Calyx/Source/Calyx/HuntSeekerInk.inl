// Painted shapes for the saved Seeker's HUD. Included by HuntProfileHUD.inl inside namespace CalyxHuntHUD.
// Everything here is drawn from code with FTriBatch: brush strokes with soft edges, and silhouettes of the
// five weapons, their twenty skills and the salve jar. No textures. Points live on the stack.

	namespace SeekerInk
	{
		struct FInkPalette
		{
			FLinearColor Bone         = SRGB(247, 240, 224, 1.f);
			FLinearColor BoneSoft     = SRGB(226, 215, 194, 1.f);
			FLinearColor Gold         = SRGB(226, 178, 98, 1.f);
			FLinearColor GoldBright   = SRGB(255, 226, 158, 1.f);
			FLinearColor Umber        = SRGB(26, 17, 12, 1.f);
			FLinearColor CinnabarDeep = SRGB(146, 38, 27, 1.f);
			FLinearColor Cinnabar     = SRGB(214, 74, 46, 1.f);
			FLinearColor CinnabarLit  = SRGB(246, 142, 98, 1.f);
			FLinearColor Verdigris    = SRGB(82, 172, 154, 1.f);
			FLinearColor Turquoise    = SRGB(176, 232, 220, 1.f);
		};

		static const FInkPalette& Inks()
		{
			static const FInkPalette Palette;
			return Palette;
		}

		struct FKnot { float X; float Y; float HalfW; };
		struct FDot { float X; float Y; };

		/** Repeatable value in 0..1, so a stroke keeps its shape from frame to frame. */
		static float Grain(int32 Seed, int32 Index)
		{
			const float V = FMath::Sin(static_cast<float>(Seed) * 12.9898f + static_cast<float>(Index) * 78.233f) * 43758.547f;
			return V - FMath::FloorToFloat(V);
		}

		static float SplineAt(float P0, float P1, float P2, float P3, float T)
		{
			return 0.5f * (2.f * P1 + (P2 - P0) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T * T
				+ (3.f * P1 - P0 - 3.f * P2 + P3) * T * T * T);
		}

		/** Paints in a unit square centred on Origin. +X turns with the angle and +Y points down at angle 0. */
		struct FInkPen
		{
			static constexpr int32 MaxPoints = 64;

			FTriBatch& Batch;
			FVector2D Origin;
			float Scale = 1.f;
			float CosA = 1.f;
			float SinA = 0.f;
			float GrowPx = 0.f;
			float SoftPx = 1.1f;
			float ClipTop = -1.0e6f; // nothing is painted above this screen height
			int32 Smooth = 3;
			bool bShadow = false;

			FInkPen(FTriBatch& InBatch, const FVector2D& InOrigin, float InScale, float Degrees = 0.f)
				: Batch(InBatch), Origin(InOrigin), Scale(InScale)
			{
				const float Rad = FMath::DegreesToRadians(Degrees);
				CosA = FMath::Cos(Rad);
				SinA = FMath::Sin(Rad);
				Smooth = InScale < 24.f ? 2 : 3;
			}

			FVector2D At(float X, float Y) const
			{
				return Origin + FVector2D((X * CosA - Y * SinA) * Scale, (X * SinA + Y * CosA) * Scale);
			}

			void Tri(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2,
				const FLinearColor& C0, const FLinearColor& C1, const FLinearColor& C2)
			{
				const FVector2D P[3] = { P0, P1, P2 };
				const FLinearColor C[3] = { C0, C1, C2 };
				const bool In[3] = { P0.Y >= ClipTop, P1.Y >= ClipTop, P2.Y >= ClipTop };
				if (In[0] && In[1] && In[2])
				{
					Batch.AddTri(P0, P1, P2, C0, C1, C2);
					return;
				}
				if (!In[0] && !In[1] && !In[2])
				{
					return;
				}
				FVector2D OutP[4];
				FLinearColor OutC[4];
				int32 Count = 0;
				for (int32 I = 0; I < 3; ++I)
				{
					const int32 J = (I + 1) % 3;
					if (In[I])
					{
						OutP[Count] = P[I];
						OutC[Count++] = C[I];
					}
					if (In[I] != In[J])
					{
						const float T = static_cast<float>((ClipTop - P[I].Y) / (P[J].Y - P[I].Y));
						OutP[Count] = P[I] + (P[J] - P[I]) * T;
						OutC[Count++] = FMath::Lerp(C[I], C[J], T);
					}
				}
				for (int32 I = 1; I + 1 < Count; ++I)
				{
					Batch.AddTri(OutP[0], OutP[I], OutP[I + 1], OutC[0], OutC[I], OutC[I + 1]);
				}
			}

			void Quad(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2, const FVector2D& P3,
				const FLinearColor& C0, const FLinearColor& C1, const FLinearColor& C2, const FLinearColor& C3)
			{
				Tri(P0, P1, P2, C0, C1, C2);
				Tri(P0, P2, P3, C0, C2, C3);
			}

			/** Sweeps a soft-edged stroke through Count screen points. Half-widths are in pixels. */
			void Sweep(const FVector2D* Pts, const float* HalfW, int32 Count, const FLinearColor& Color)
			{
				if (Count < 2 || Color.A <= 0.004f)
				{
					return;
				}
				const FLinearColor Clear(Color.R, Color.G, Color.B, 0.f);
				FVector2D Core[2][2];
				FVector2D Edge[2][2];
				FLinearColor Body[2];
				for (int32 I = 0; I < Count; ++I)
				{
					FVector2D Along = Pts[FMath::Min(I + 1, Count - 1)] - Pts[FMath::Max(I - 1, 0)];
					const double Len = Along.Size();
					Along = Len > 1.0e-4 ? Along / Len : FVector2D(1.0, 0.0);
					const FVector2D Side(-Along.Y, Along.X);
					const float W = FMath::Max(0.f, HalfW[I]) + GrowPx;
					const float Inner = FMath::Max(0.f, W - SoftPx * 0.5f);
					const float Outer = W + SoftPx * 0.5f;
					const int32 Now = I & 1;
					Core[Now][0] = Pts[I] - Side * Inner;
					Core[Now][1] = Pts[I] + Side * Inner;
					Edge[Now][0] = Pts[I] - Side * Outer;
					Edge[Now][1] = Pts[I] + Side * Outer;
					// Strokes thinner than the soft edge fade instead of turning into a hard hairline.
					Body[Now] = Color;
					Body[Now].A *= FMath::Clamp(W / FMath::Max(0.1f, SoftPx * 0.5f), 0.f, 1.f);
					if (I == 0)
					{
						continue;
					}
					const int32 Was = 1 - Now;
					if (bShadow)
					{
						// Shade needs no crisp core: full along the middle, clear at both sides
						Quad(Edge[Was][0], Edge[Now][0], Pts[I], Pts[I - 1], Clear, Clear, Body[Now], Body[Was]);
						Quad(Pts[I - 1], Pts[I], Edge[Now][1], Edge[Was][1], Body[Was], Body[Now], Clear, Clear);
						continue;
					}
					if (Inner > 0.05f || FVector2D::DistSquared(Core[Was][0], Core[Was][1]) > 0.01)
					{
						Quad(Core[Was][0], Core[Now][0], Core[Now][1], Core[Was][1], Body[Was], Body[Now], Body[Now], Body[Was]);
					}
					Quad(Edge[Was][0], Edge[Now][0], Core[Now][0], Core[Was][0], Clear, Clear, Body[Now], Body[Was]);
					Quad(Core[Was][1], Core[Now][1], Edge[Now][1], Edge[Was][1], Body[Was], Body[Now], Clear, Clear);
				}
			}

			/** A stroke through the knots. Zero width makes a point, and any other end is rounded. */
			void Stroke(std::initializer_list<FKnot> Knots, const FLinearColor& Color, bool bStraight = false)
			{
				const int32 Num = static_cast<int32>(Knots.size());
				if (Num < 2)
				{
					return;
				}
				const FKnot* K = Knots.begin();
				const int32 Steps = bStraight ? 1 : FMath::Min(Smooth, (MaxPoints - 4) / (Num - 1));
				FVector2D Pts[MaxPoints];
				float Wide[MaxPoints];
				int32 Count = 0;
				auto Cap = [&](const FKnot& End, const FKnot& Next)
				{
					const FVector2D Out = (At(End.X, End.Y) - At(Next.X, Next.Y)).GetSafeNormal();
					Pts[Count] = At(End.X, End.Y) + Out * (End.HalfW * Scale * 0.7f);
					Wide[Count++] = End.HalfW * Scale * 0.45f;
				};
				if (K[0].HalfW > 0.012f)
				{
					Cap(K[0], K[1]);
				}
				for (int32 I = 0; I + 1 < Num; ++I)
				{
					const FKnot& A0 = K[FMath::Max(I - 1, 0)];
					const FKnot& A1 = K[I];
					const FKnot& A2 = K[I + 1];
					const FKnot& A3 = K[FMath::Min(I + 2, Num - 1)];
					for (int32 Step = 0; Step < Steps; ++Step)
					{
						const float T = static_cast<float>(Step) / static_cast<float>(Steps);
						Pts[Count] = At(SplineAt(A0.X, A1.X, A2.X, A3.X, T), SplineAt(A0.Y, A1.Y, A2.Y, A3.Y, T));
						Wide[Count++] = FMath::Lerp(A1.HalfW, A2.HalfW, T) * Scale;
					}
				}
				Pts[Count] = At(K[Num - 1].X, K[Num - 1].Y);
				Wide[Count++] = K[Num - 1].HalfW * Scale;
				if (K[Num - 1].HalfW > 0.012f)
				{
					Cap(K[Num - 1], K[Num - 2]);
				}
				Sweep(Pts, Wide, Count, Color);
			}

			/** An arc that swells in the middle and thins at both ends, like one turn of the wrist. */
			void Arc(float X, float Y, float Radius, float FromDeg, float ToDeg, float HalfW, const FLinearColor& Color,
				float Squash = 1.f, float EndPart = 0.12f)
			{
				const float Span = FMath::Abs(ToDeg - FromDeg);
				const int32 Steps = FMath::Clamp(FMath::CeilToInt(Span / (Smooth > 2 ? 15.f : (Smooth > 1 ? 21.f : 30.f))), 4, 26);
				FVector2D Pts[MaxPoints];
				float Wide[MaxPoints];
				for (int32 I = 0; I <= Steps; ++I)
				{
					const float T = static_cast<float>(I) / static_cast<float>(Steps);
					const float Rad = FMath::DegreesToRadians(FMath::Lerp(FromDeg, ToDeg, T));
					Pts[I] = At(X + FMath::Cos(Rad) * Radius, Y + FMath::Sin(Rad) * Radius * Squash);
					Wide[I] = HalfW * Scale * FMath::Lerp(EndPart, 1.f, FMath::Sin(T * PI));
				}
				Sweep(Pts, Wide, Steps + 1, Color);
			}

			/** A filled shape. Every corner must be visible from the average of the points. */
			void Shape(std::initializer_list<FDot> Dots, const FLinearColor& Color, bool bCurved = false)
			{
				const int32 Num = static_cast<int32>(Dots.size());
				if (Num < 3 || Color.A <= 0.004f)
				{
					return;
				}
				const FDot* D = Dots.begin();
				const int32 Steps = bCurved ? FMath::Min(Smooth, MaxPoints / Num) : 1;
				FVector2D Pts[MaxPoints];
				int32 Count = 0;
				for (int32 I = 0; I < Num; ++I)
				{
					const FDot& A0 = D[(I + Num - 1) % Num];
					const FDot& A1 = D[I];
					const FDot& A2 = D[(I + 1) % Num];
					const FDot& A3 = D[(I + 2) % Num];
					for (int32 Step = 0; Step < Steps; ++Step)
					{
						const float T = static_cast<float>(Step) / static_cast<float>(Steps);
						Pts[Count++] = bCurved
							? At(SplineAt(A0.X, A1.X, A2.X, A3.X, T), SplineAt(A0.Y, A1.Y, A2.Y, A3.Y, T))
							: At(A1.X, A1.Y);
					}
				}
				FVector2D Middle = FVector2D::ZeroVector;
				double Turn = 0.0;
				for (int32 I = 0; I < Count; ++I)
				{
					const FVector2D& P = Pts[I];
					const FVector2D& Q = Pts[(I + 1) % Count];
					Middle += P;
					Turn += P.X * Q.Y - Q.X * P.Y;
				}
				Middle /= static_cast<double>(Count);
				const double Out = Turn >= 0.0 ? 1.0 : -1.0;
				FVector2D Push[MaxPoints];
				for (int32 I = 0; I < Count; ++I)
				{
					const FVector2D In = (Pts[I] - Pts[(I + Count - 1) % Count]).GetSafeNormal();
					const FVector2D Away = (Pts[(I + 1) % Count] - Pts[I]).GetSafeNormal();
					const FVector2D Mean = (In + Away).GetSafeNormal();
					Push[I] = FVector2D(Mean.Y, -Mean.X) * Out;
				}
				const FLinearColor Clear(Color.R, Color.G, Color.B, 0.f);
				const double Inner = GrowPx - SoftPx * 0.5f;
				const double Outer = GrowPx + SoftPx * 0.5f;
				for (int32 I = 0; I < Count; ++I)
				{
					const int32 J = (I + 1) % Count;
					const FVector2D CoreI = Pts[I] + Push[I] * Inner;
					const FVector2D CoreJ = Pts[J] + Push[J] * Inner;
					Tri(Middle, CoreI, CoreJ, Color, Color, Color);
					Quad(CoreI, CoreJ, Pts[J] + Push[J] * Outer, Pts[I] + Push[I] * Outer, Color, Color, Clear, Clear);
				}
			}

			/** A dark line over paint already laid down. The shadow leaves these out. */
			void Cut(std::initializer_list<FKnot> Knots, float Alpha)
			{
				if (!bShadow)
				{
					Stroke(Knots, WithAlpha(Inks().Umber, Alpha));
				}
			}

			/** A leaf or blade from root to tip, with its belly BellyAt of the way along. */
			void Leaf(float X0, float Y0, float X1, float Y1, float HalfW, const FLinearColor& Color, float BellyAt = 0.42f)
			{
				const float DX = X1 - X0;
				const float DY = Y1 - Y0;
				Stroke({ { X0, Y0, 0.f }, { X0 + DX * BellyAt * 0.5f, Y0 + DY * BellyAt * 0.5f, HalfW * 0.74f },
					{ X0 + DX * BellyAt, Y0 + DY * BellyAt, HalfW },
					{ X0 + DX * (BellyAt + 1.f) * 0.5f, Y0 + DY * (BellyAt + 1.f) * 0.5f, HalfW * 0.58f }, { X1, Y1, 0.f } }, Color);
			}
		};

		// ------------------------------------------------------------------ the five weapons, foot at -X and tip at +X

		static void PaintWeapon(FInkPen& Pen, ECalyxWeapon Weapon, const FLinearColor& Ink, const FLinearColor& Accent)
		{
			switch (Weapon)
			{
			case ECalyxWeapon::Bow:
			{
				// Recurved limbs, a wrapped grip and an arrow on the string
				Pen.Stroke({ { -0.62f, -0.97f, 0.016f }, { -0.34f, -0.95f, 0.034f }, { -0.06f, -0.74f, 0.052f }, { 0.20f, -0.40f, 0.064f },
					{ 0.25f, -0.14f, 0.058f }, { 0.20f, 0.f, 0.062f }, { 0.25f, 0.14f, 0.058f }, { 0.20f, 0.40f, 0.064f },
					{ -0.06f, 0.74f, 0.052f }, { -0.34f, 0.95f, 0.034f }, { -0.62f, 0.97f, 0.016f } }, Ink);
				Pen.Stroke({ { -0.52f, -0.95f, 0.012f }, { -0.44f, 0.f, 0.010f }, { -0.52f, 0.95f, 0.012f } }, WithAlpha(Ink, 0.72f), true);
				Pen.Stroke({ { 0.235f, -0.17f, 0.082f }, { 0.20f, 0.f, 0.078f }, { 0.235f, 0.17f, 0.082f } }, Accent);
				Pen.Cut({ { 0.14f, -0.10f, 0.012f }, { 0.31f, -0.07f, 0.012f } }, 0.55f);
				Pen.Cut({ { 0.12f, 0.06f, 0.012f }, { 0.30f, 0.09f, 0.012f } }, 0.55f);
				Pen.Stroke({ { 0.03f, -0.63f, 0.070f }, { 0.08f, -0.55f, 0.072f } }, Accent);
				Pen.Stroke({ { 0.03f, 0.63f, 0.070f }, { 0.08f, 0.55f, 0.072f } }, Accent);
				Pen.Stroke({ { -0.46f, 0.f, 0.022f }, { 0.74f, 0.f, 0.022f } }, Ink, true);
				Pen.Shape({ { 0.98f, 0.f }, { 0.70f, -0.11f }, { 0.77f, 0.f }, { 0.70f, 0.11f } }, Ink);
				Pen.Leaf(-0.20f, -0.01f, -0.66f, -0.13f, 0.045f, Accent);
				Pen.Leaf(-0.20f, 0.01f, -0.66f, 0.13f, 0.045f, Accent);
				break;
			}
			case ECalyxWeapon::Maul:
			{
				// Toothed ceramic block in front, an open copper coil, and cooling fins behind
				Pen.Stroke({ { -0.96f, 0.f, 0.062f }, { -0.5f, 0.f, 0.066f }, { 0.34f, 0.f, 0.060f } }, Ink);
				Pen.Stroke({ { -0.86f, 0.f, 0.094f }, { -0.48f, 0.f, 0.090f } }, Accent);
				Pen.Cut({ { -0.80f, -0.09f, 0.014f }, { -0.74f, 0.09f, 0.014f } }, 0.55f);
				Pen.Cut({ { -0.69f, -0.09f, 0.014f }, { -0.63f, 0.09f, 0.014f } }, 0.55f);
				Pen.Cut({ { -0.58f, -0.09f, 0.014f }, { -0.52f, 0.09f, 0.014f } }, 0.55f);
				Pen.Shape({ { 0.20f, -0.70f }, { 0.90f, -0.66f }, { 0.94f, -0.30f }, { 0.16f, -0.30f } }, Ink);
				Pen.Shape({ { 0.22f, -0.68f }, { 0.36f, -0.68f }, { 0.33f, -0.76f }, { 0.25f, -0.76f } }, Ink);
				Pen.Shape({ { 0.40f, -0.67f }, { 0.54f, -0.67f }, { 0.51f, -0.75f }, { 0.43f, -0.75f } }, Ink);
				Pen.Shape({ { 0.58f, -0.66f }, { 0.72f, -0.66f }, { 0.69f, -0.74f }, { 0.61f, -0.74f } }, Ink);
				Pen.Shape({ { 0.76f, -0.65f }, { 0.89f, -0.65f }, { 0.86f, -0.72f }, { 0.78f, -0.72f } }, Ink);
				Pen.Cut({ { 0.25f, -0.44f, 0.016f }, { 0.38f, -0.57f, 0.016f }, { 0.51f, -0.44f, 0.016f }, { 0.64f, -0.57f, 0.016f },
					{ 0.77f, -0.44f, 0.016f }, { 0.86f, -0.54f, 0.016f } }, 0.55f);
				Pen.Stroke({ { 0.22f, -0.28f, 0.036f }, { 0.20f, 0.32f, 0.036f } }, Ink, true);
				Pen.Stroke({ { 0.88f, -0.28f, 0.036f }, { 0.86f, 0.32f, 0.036f } }, Ink, true);
				Pen.Stroke({ { 0.32f, -0.20f, 0.030f }, { 0.78f, -0.10f, 0.034f }, { 0.32f, 0.f, 0.034f },
					{ 0.78f, 0.10f, 0.034f }, { 0.32f, 0.20f, 0.030f } }, Accent);
				Pen.Stroke({ { 0.14f, 0.34f, 0.050f }, { 0.92f, 0.32f, 0.050f } }, Ink);
				Pen.Stroke({ { 0.22f, 0.47f, 0.032f }, { 0.84f, 0.45f, 0.032f } }, Ink);
				Pen.Stroke({ { 0.30f, 0.58f, 0.028f }, { 0.76f, 0.56f, 0.028f } }, Accent);
				break;
			}
			case ECalyxWeapon::Pulse:
			{
				// Two horns of unequal length, flared open round the crystal
				Pen.Stroke({ { -0.98f, 0.f, 0.034f }, { -0.4f, 0.01f, 0.052f }, { 0.20f, 0.f, 0.060f } }, Ink);
				Pen.Stroke({ { -0.50f, 0.01f, 0.078f }, { -0.18f, 0.005f, 0.082f } }, Accent);
				Pen.Cut({ { -0.43f, -0.07f, 0.013f }, { -0.38f, 0.08f, 0.013f } }, 0.55f);
				Pen.Cut({ { -0.32f, -0.07f, 0.013f }, { -0.27f, 0.08f, 0.013f } }, 0.55f);
				Pen.Stroke({ { 0.10f, -0.01f, 0.062f }, { 0.26f, -0.26f, 0.086f }, { 0.50f, -0.36f, 0.074f }, { 0.74f, -0.34f, 0.054f }, { 1.02f, -0.56f, 0.f } }, Ink);
				Pen.Stroke({ { 0.10f, 0.01f, 0.062f }, { 0.24f, 0.25f, 0.080f }, { 0.44f, 0.35f, 0.068f }, { 0.62f, 0.34f, 0.048f }, { 0.80f, 0.54f, 0.f } }, Ink);
				Pen.Leaf(0.22f, 0.20f, -0.10f, 0.44f, 0.058f, WithAlpha(Accent, 0.9f));
				Pen.Shape({ { 0.28f, 0.f }, { 0.54f, -0.21f }, { 0.96f, -0.02f }, { 0.54f, 0.19f } }, Accent);
				Pen.Cut({ { 0.33f, 0.f, 0.008f }, { 0.55f, -0.04f, 0.022f }, { 0.90f, -0.02f, 0.f } }, 0.45f);
				break;
			}
			case ECalyxWeapon::Mender:
			{
				// A bundle of pale reeds opening into enamel leaves round the beacon
				Pen.Stroke({ { -0.98f, 0.03f, 0.020f }, { -0.3f, 0.036f, 0.036f }, { 0.30f, 0.018f, 0.032f } }, Ink);
				Pen.Stroke({ { -0.90f, -0.04f, 0.018f }, { -0.3f, -0.032f, 0.034f }, { 0.30f, -0.018f, 0.032f } }, Ink);
				Pen.Stroke({ { -0.56f, 0.f, 0.066f }, { -0.44f, 0.f, 0.066f } }, Accent);
				Pen.Stroke({ { -0.12f, 0.f, 0.070f }, { 0.02f, 0.f, 0.070f } }, Accent);
				Pen.Leaf(0.20f, -0.02f, 0.12f, -0.62f, 0.092f, Ink, 0.55f);
				Pen.Leaf(0.20f, 0.02f, 0.12f, 0.62f, 0.092f, Ink, 0.55f);
				Pen.Leaf(0.26f, -0.04f, 0.50f, -0.68f, 0.100f, Ink, 0.55f);
				Pen.Leaf(0.26f, 0.04f, 0.50f, 0.68f, 0.100f, Ink, 0.55f);
				Pen.Leaf(0.34f, -0.06f, 0.84f, -0.46f, 0.094f, Ink, 0.58f);
				Pen.Leaf(0.34f, 0.06f, 0.84f, 0.46f, 0.094f, Ink, 0.58f);
				Pen.Cut({ { 0.19f, -0.16f, 0.006f }, { 0.14f, -0.48f, 0.014f } }, 0.5f);
				Pen.Cut({ { 0.19f, 0.16f, 0.006f }, { 0.14f, 0.48f, 0.014f } }, 0.5f);
				Pen.Cut({ { 0.33f, -0.22f, 0.006f }, { 0.45f, -0.54f, 0.014f } }, 0.5f);
				Pen.Cut({ { 0.33f, 0.22f, 0.006f }, { 0.45f, 0.54f, 0.014f } }, 0.5f);
				Pen.Leaf(0.34f, 0.f, 1.00f, 0.f, 0.118f, Accent, 0.42f);
				break;
			}
			default:
			{
				// Broad leaf blade, two swept barbs, cord wraps and a pair of streaming feathers
				Pen.Stroke({ { -1.00f, 0.f, 0.f }, { -0.86f, 0.f, 0.050f }, { -0.1f, 0.f, 0.046f }, { 0.40f, 0.f, 0.042f } }, Ink);
				Pen.Stroke({ { -0.40f, 0.f, 0.074f }, { -0.06f, 0.f, 0.074f } }, Accent);
				Pen.Cut({ { -0.33f, -0.08f, 0.015f }, { -0.27f, 0.08f, 0.015f } }, 0.55f);
				Pen.Cut({ { -0.20f, -0.08f, 0.015f }, { -0.14f, 0.08f, 0.015f } }, 0.55f);
				Pen.Leaf(0.32f, 0.03f, -0.10f, 0.36f, 0.076f, Accent);
				Pen.Leaf(0.26f, 0.04f, -0.30f, 0.23f, 0.060f, WithAlpha(Accent, 0.85f));
				Pen.Stroke({ { 0.42f, 0.f, 0.070f }, { 0.32f, -0.18f, 0.048f }, { 0.10f, -0.25f, 0.f } }, Ink);
				Pen.Stroke({ { 0.42f, 0.f, 0.070f }, { 0.32f, 0.18f, 0.048f }, { 0.10f, 0.25f, 0.f } }, Ink);
				Pen.Stroke({ { 0.30f, 0.f, 0.084f }, { 0.41f, 0.f, 0.088f } }, Accent);
				Pen.Shape({ { 0.42f, 0.f }, { 0.52f, -0.20f }, { 0.66f, -0.19f }, { 1.06f, 0.f }, { 0.66f, 0.19f }, { 0.52f, 0.20f } }, Ink);
				Pen.Cut({ { 0.49f, 0.f, 0.028f }, { 0.68f, 0.f, 0.019f }, { 0.96f, 0.f, 0.f } }, 0.5f);
				break;
			}
			}
		}

		// ------------------------------------------------------------------ parts shared by several skills

		static void PaintFlame(FInkPen& Pen, float X, float Y, float Size, const FLinearColor& Color, float Lean = 1.f)
		{
			Pen.Shape({ { X + 0.10f * Size * Lean, Y - 1.00f * Size }, { X + 0.20f * Size * Lean, Y - 0.58f * Size }, { X + 0.54f * Size, Y - 0.16f * Size },
				{ X + 0.50f * Size, Y + 0.34f * Size }, { X, Y + 0.62f * Size }, { X - 0.50f * Size, Y + 0.34f * Size },
				{ X - 0.52f * Size, Y - 0.10f * Size }, { X - 0.18f * Size, Y - 0.48f * Size } }, Color, true);
		}

		static void PaintArrow(FInkPen& Pen, float X0, float Y0, float X1, float Y1, const FLinearColor& Ink, const FLinearColor& Feather, float Size = 1.f)
		{
			const FVector2D Dir = FVector2D(X1 - X0, Y1 - Y0).GetSafeNormal();
			const float DX = static_cast<float>(Dir.X);
			const float DY = static_cast<float>(Dir.Y);
			Pen.Stroke({ { X0, Y0, 0.036f * Size }, { X1 - DX * 0.2f * Size, Y1 - DY * 0.2f * Size, 0.036f * Size } }, Ink, true);
			Pen.Shape({ { X1, Y1 }, { X1 - DX * 0.36f * Size - DY * 0.17f * Size, Y1 - DY * 0.36f * Size + DX * 0.17f * Size },
				{ X1 - DX * 0.26f * Size, Y1 - DY * 0.26f * Size },
				{ X1 - DX * 0.36f * Size + DY * 0.17f * Size, Y1 - DY * 0.36f * Size - DX * 0.17f * Size } }, Ink);
			for (float Side : { -1.f, 1.f })
			{
				Pen.Leaf(X0 + DX * 0.34f * Size, Y0 + DY * 0.34f * Size,
					X0 - DX * 0.10f * Size - DY * 0.19f * Size * Side, Y0 - DY * 0.10f * Size + DX * 0.19f * Size * Side, 0.066f * Size, Feather);
			}
		}

		// ------------------------------------------------------------------ the twenty skills

		static void PaintSkill(FInkPen& Pen, ECalAction Action, const FLinearColor& Ink, const FLinearColor& Accent)
		{
			switch (Action)
			{
			case ECalAction::Lunge:
				// Spearhead driving up and across, with the air torn behind it
				Pen.Stroke({ { -0.72f, 0.62f, 0.f }, { -0.30f, 0.26f, 0.055f }, { 0.22f, -0.18f, 0.062f } }, Ink);
				Pen.Shape({ { 0.98f, -0.84f }, { 0.70f, -0.20f }, { 0.34f, -0.06f }, { 0.12f, -0.10f }, { 0.10f, -0.34f }, { 0.28f, -0.58f } }, Ink);
				Pen.Cut({ { 0.22f, -0.20f, 0.026f }, { 0.52f, -0.45f, 0.020f }, { 0.86f, -0.74f, 0.f } }, 0.5f);
				Pen.Stroke({ { -0.94f, 0.16f, 0.f }, { -0.44f, -0.16f, 0.056f }, { -0.04f, -0.54f, 0.f } }, Accent);
				Pen.Stroke({ { -0.28f, 0.90f, 0.f }, { 0.14f, 0.50f, 0.056f }, { 0.56f, 0.06f, 0.f } }, Accent);
				break;
			case ECalAction::Taunt:
				// The folding shield, struck so that it rings
				Pen.Shape({ { 0.f, -0.74f }, { 0.34f, -0.54f }, { 0.44f, -0.02f }, { 0.30f, 0.46f }, { 0.f, 0.80f },
					{ -0.30f, 0.46f }, { -0.44f, -0.02f }, { -0.34f, -0.54f } }, Ink);
				Pen.Cut({ { 0.f, -0.60f, 0.f }, { 0.f, 0.f, 0.030f }, { 0.f, 0.64f, 0.f } }, 0.5f);
				Pen.Cut({ { -0.30f, -0.24f, 0.f }, { 0.f, 0.04f, 0.028f }, { 0.30f, -0.24f, 0.f } }, 0.5f);
				Pen.Arc(0.f, 0.f, 0.72f, -48.f, 48.f, 0.070f, Accent);
				Pen.Arc(0.f, 0.f, 0.72f, 132.f, 228.f, 0.070f, Accent);
				Pen.Arc(0.f, 0.f, 0.98f, -34.f, 34.f, 0.052f, Accent);
				Pen.Arc(0.f, 0.f, 0.98f, 146.f, 214.f, 0.052f, Accent);
				break;
			case ECalAction::Slam:
				// Blade planted point down, throwing the ground up on both sides
				Pen.Stroke({ { 0.f, -1.00f, 0.060f }, { 0.f, -0.42f, 0.066f } }, Ink);
				Pen.Stroke({ { -0.24f, -0.44f, 0.030f }, { 0.f, -0.38f, 0.072f }, { 0.24f, -0.44f, 0.030f } }, Ink);
				Pen.Shape({ { -0.24f, -0.30f }, { 0.f, -0.36f }, { 0.24f, -0.30f }, { 0.20f, 0.10f }, { 0.f, 0.58f }, { -0.20f, 0.10f } }, Ink);
				Pen.Cut({ { 0.f, -0.26f, 0.024f }, { 0.f, 0.36f, 0.f } }, 0.5f);
				Pen.Stroke({ { 0.14f, 0.64f, 0.040f }, { 0.50f, 0.42f, 0.086f }, { 0.74f, -0.08f, 0.f } }, Accent);
				Pen.Stroke({ { -0.14f, 0.64f, 0.040f }, { -0.50f, 0.42f, 0.086f }, { -0.74f, -0.08f, 0.f } }, Accent);
				Pen.Stroke({ { -0.96f, 0.76f, 0.f }, { -0.3f, 0.82f, 0.060f }, { 0.3f, 0.82f, 0.060f }, { 0.96f, 0.76f, 0.f } }, Accent);
				break;
			case ECalAction::Dome:
				// Ribbed barrier over the ground, with the hub lit inside
				Pen.Arc(0.f, 0.52f, 0.92f, 180.f, 360.f, 0.105f, Ink, 1.22f, 0.45f);
				Pen.Arc(0.f, 0.52f, 0.46f, 182.f, 358.f, 0.046f, WithAlpha(Ink, 0.80f), 2.05f, 0.5f);
				Pen.Stroke({ { -0.98f, 0.66f, 0.f }, { -0.4f, 0.74f, 0.056f }, { 0.4f, 0.74f, 0.056f }, { 0.98f, 0.66f, 0.f } }, Ink);
				Pen.Shape({ { 0.f, -0.16f }, { 0.20f, 0.18f }, { 0.f, 0.52f }, { -0.20f, 0.18f } }, Accent);
				break;
			case ECalAction::Fire:
				// Arrowhead inside its own flame
				PaintFlame(Pen, 0.f, 0.14f, 1.06f, Accent);
				Pen.Shape({ { 0.f, -0.26f }, { 0.23f, 0.22f }, { 0.07f, 0.15f }, { 0.06f, 0.70f }, { -0.06f, 0.70f }, { -0.07f, 0.15f }, { -0.23f, 0.22f } },
					Pen.bShadow ? Ink : Inks().Umber);
				Pen.Leaf(-0.56f, -0.12f, -0.66f, -0.66f, 0.078f, Accent);
				Pen.Leaf(0.62f, -0.16f, 0.66f, -0.60f, 0.066f, Accent);
				break;
			case ECalAction::Frost:
				// Six feathered ice arms
				for (int32 Arm = 0; Arm < 6; ++Arm)
				{
					const float Rad = FMath::DegreesToRadians(Arm * 60.f - 90.f);
					const float DX = FMath::Cos(Rad);
					const float DY = FMath::Sin(Rad);
					Pen.Stroke({ { DX * 0.10f, DY * 0.10f, 0.062f }, { DX * 0.62f, DY * 0.62f, 0.056f }, { DX * 0.98f, DY * 0.98f, 0.f } }, Ink, true);
					for (float Side : { -1.f, 1.f })
					{
						Pen.Stroke({ { DX * 0.48f, DY * 0.48f, 0.046f },
							{ DX * 0.74f - DY * 0.24f * Side, DY * 0.74f + DX * 0.24f * Side, 0.f } }, Accent, true);
					}
				}
				Pen.Shape({ { 0.f, -0.24f }, { 0.21f, -0.12f }, { 0.21f, 0.12f }, { 0.f, 0.24f }, { -0.21f, 0.12f }, { -0.21f, -0.12f } }, Accent);
				break;
			case ECalAction::Tear:
				// A plate split down the middle by a ringing arrowhead
				Pen.Shape({ { -0.10f, -0.80f }, { -0.22f, -0.28f }, { -0.06f, 0.04f }, { -0.22f, 0.74f }, { -0.62f, 0.50f }, { -0.66f, -0.56f } }, Ink);
				Pen.Shape({ { 0.20f, -0.80f }, { 0.08f, -0.28f }, { 0.26f, 0.04f }, { 0.08f, 0.74f }, { 0.58f, 0.50f }, { 0.66f, -0.56f } }, Ink);
				Pen.Stroke({ { 0.06f, -1.00f, 0.f }, { -0.07f, -0.28f, 0.046f }, { 0.11f, 0.04f, 0.052f }, { -0.08f, 1.00f, 0.f } }, Accent, true);
				Pen.Arc(0.f, 0.f, 0.94f, -36.f, 36.f, 0.060f, Accent);
				Pen.Arc(0.f, 0.f, 0.94f, 144.f, 216.f, 0.060f, Accent);
				break;
			case ECalAction::Volley:
				PaintArrow(Pen, -0.30f, 0.84f, -0.72f, -0.60f, Ink, Accent, 1.12f);
				PaintArrow(Pen, 0.30f, 0.84f, 0.72f, -0.60f, Ink, Accent, 1.12f);
				PaintArrow(Pen, 0.f, 0.80f, 0.f, -0.98f, Ink, Accent, 1.28f);
				break;
			case ECalAction::Cleave:
				// One wide swing and the plates it shears off
				Pen.Arc(-0.18f, 0.44f, 1.02f, -168.f, -4.f, 0.190f, Ink, 1.06f, 0.f);
				Pen.Arc(-0.14f, 0.56f, 0.70f, -158.f, -18.f, 0.064f, Accent, 1.06f, 0.f);
				Pen.Shape({ { 0.20f, 0.34f }, { 0.50f, 0.20f }, { 0.60f, 0.48f }, { 0.34f, 0.62f } }, Accent);
				Pen.Shape({ { -0.26f, 0.44f }, { -0.02f, 0.38f }, { 0.04f, 0.64f }, { -0.20f, 0.74f } }, Accent);
				break;
			case ECalAction::Whirlwind:
				// Three blades of wind turning round the hammer's hub
				for (int32 Blade = 0; Blade < 3; ++Blade)
				{
					const float Turn = Blade * 120.f;
					Pen.Arc(0.f, 0.f, 0.84f, Turn - 30.f, Turn + 74.f, 0.118f, Ink, 1.f, 0.f);
					Pen.Arc(0.f, 0.f, 0.50f, Turn + 34.f, Turn + 130.f, 0.070f, Accent, 1.f, 0.f);
				}
				Pen.Shape({ { -0.17f, -0.13f }, { 0.17f, -0.13f }, { 0.17f, 0.13f }, { -0.17f, 0.13f } }, Ink);
				break;
			case ECalAction::Leap:
				// The hammer coming straight down, with the air and the ground giving way
				Pen.Stroke({ { 0.f, -1.00f, 0.066f }, { 0.f, -0.10f, 0.072f } }, Ink);
				Pen.Shape({ { -0.54f, -0.18f }, { 0.54f, -0.18f }, { 0.48f, 0.38f }, { -0.48f, 0.38f } }, Ink);
				Pen.Cut({ { -0.40f, 0.02f, 0.030f }, { 0.40f, 0.02f, 0.030f } }, 0.5f);
				Pen.Stroke({ { -0.46f, -0.96f, 0.f }, { -0.44f, -0.62f, 0.064f }, { -0.42f, -0.34f, 0.f } }, Accent);
				Pen.Stroke({ { 0.46f, -0.96f, 0.f }, { 0.44f, -0.62f, 0.064f }, { 0.42f, -0.34f, 0.f } }, Accent);
				Pen.Stroke({ { -0.52f, 0.62f, 0.060f }, { -0.80f, 0.36f, 0.050f }, { -0.98f, 0.02f, 0.f } }, Accent);
				Pen.Stroke({ { 0.52f, 0.62f, 0.060f }, { 0.80f, 0.36f, 0.050f }, { 0.98f, 0.02f, 0.f } }, Accent);
				Pen.Stroke({ { -0.90f, 0.78f, 0.f }, { -0.3f, 0.70f, 0.070f }, { 0.f, 0.82f, 0.070f }, { 0.3f, 0.70f, 0.070f }, { 0.90f, 0.78f, 0.f } }, Accent);
				break;
			case ECalAction::Overdrive:
				Pen.Shape({ { 0.26f, -1.00f }, { -0.48f, 0.16f }, { 0.12f, 0.10f } }, Accent);
				Pen.Shape({ { -0.26f, 1.00f }, { 0.48f, -0.16f }, { -0.12f, -0.10f } }, Accent);
				Pen.Arc(0.f, 0.f, 0.86f, -62.f, 40.f, 0.086f, Ink);
				Pen.Arc(0.f, 0.f, 0.86f, 118.f, 220.f, 0.086f, Ink);
				break;
			case ECalAction::Blaze:
				// Burning pool with the bomb's shell in it
				PaintFlame(Pen, 0.f, 0.02f, 0.92f, Accent);
				PaintFlame(Pen, -0.60f, 0.34f, 0.46f, Accent, -1.f);
				PaintFlame(Pen, 0.62f, 0.32f, 0.50f, Accent);
				Pen.Shape({ { 0.f, -0.06f }, { 0.24f, 0.08f }, { 0.28f, 0.34f }, { 0.f, 0.50f }, { -0.28f, 0.34f }, { -0.24f, 0.08f } }, Ink, true);
				Pen.Stroke({ { -0.98f, 0.70f, 0.f }, { -0.4f, 0.80f, 0.070f }, { 0.4f, 0.80f, 0.070f }, { 0.98f, 0.70f, 0.f } }, Ink);
				break;
			case ECalAction::Tether:
				// Two barbed stakes joined by a live line
				Pen.Stroke({ { -0.66f, -0.50f, 0.084f }, { -0.66f, 0.30f, 0.060f }, { -0.60f, 0.88f, 0.f } }, Ink);
				Pen.Stroke({ { 0.66f, -0.76f, 0.084f }, { 0.66f, 0.06f, 0.060f }, { 0.60f, 0.64f, 0.f } }, Ink);
				Pen.Stroke({ { -0.94f, -0.30f, 0.f }, { -0.66f, -0.50f, 0.064f }, { -0.38f, -0.30f, 0.f } }, Ink, true);
				Pen.Stroke({ { 0.94f, -0.56f, 0.f }, { 0.66f, -0.76f, 0.064f }, { 0.38f, -0.56f, 0.f } }, Ink, true);
				Pen.Stroke({ { -0.62f, 0.06f, 0.040f }, { -0.26f, -0.34f, 0.058f }, { -0.12f, 0.12f, 0.058f }, { 0.16f, -0.40f, 0.058f },
					{ 0.28f, 0.06f, 0.058f }, { 0.62f, -0.18f, 0.040f } }, Accent, true);
				break;
			case ECalAction::Nova:
				// Ice shards thrown outwards
				for (int32 Shard = 0; Shard < 8; ++Shard)
				{
					const bool bLong = (Shard & 1) == 0;
					const float Rad = FMath::DegreesToRadians(Shard * 45.f - 90.f);
					const float DX = FMath::Cos(Rad);
					const float DY = FMath::Sin(Rad);
					const float Far = bLong ? 1.00f : 0.78f;
					Pen.Leaf(DX * 0.30f, DY * 0.30f, DX * Far, DY * Far, bLong ? 0.124f : 0.088f, bLong ? Ink : Accent, 0.36f);
				}
				Pen.Shape({ { 0.f, -0.20f }, { 0.18f, 0.f }, { 0.f, 0.20f }, { -0.18f, 0.f } }, Accent);
				break;
			case ECalAction::Beam:
				// The caged crystal, opened into one widening ray
				Pen.Stroke({ { -0.48f, 0.36f, 0.030f }, { 0.06f, -0.08f, 0.150f }, { 0.50f, -0.45f, 0.125f }, { 1.00f, -0.86f, 0.f } }, Accent);
				Pen.Stroke({ { -0.40f, 0.29f, 0.f }, { 0.08f, -0.10f, 0.050f }, { 0.74f, -0.64f, 0.f } }, Ink);
				Pen.Stroke({ { 0.06f, -0.60f, 0.f }, { 0.36f, -0.78f, 0.050f }, { 0.60f, -0.98f, 0.f } }, Accent);
				Pen.Stroke({ { 0.52f, 0.02f, 0.f }, { 0.76f, -0.22f, 0.050f }, { 0.98f, -0.40f, 0.f } }, Accent);
				Pen.Shape({ { -0.34f, 0.24f }, { -0.44f, 0.56f }, { -0.74f, 0.66f }, { -0.66f, 0.34f } }, Ink);
				Pen.Arc(-0.54f, 0.44f, 0.42f, 20.f, 170.f, 0.070f, Ink);
				Pen.Arc(-0.54f, 0.44f, 0.42f, 190.f, 300.f, 0.062f, Ink);
				break;
			case ECalAction::Circle:
				// New leaves standing in a ring on the ground
				Pen.Arc(0.f, 0.52f, 0.94f, -62.f, 242.f, 0.082f, Accent, 0.44f, 0.15f);
				Pen.Stroke({ { 0.f, 0.60f, 0.052f }, { 0.02f, 0.10f, 0.044f }, { 0.f, -0.30f, 0.030f } }, Ink);
				Pen.Leaf(0.f, -0.14f, 0.04f, -1.00f, 0.170f, Ink, 0.45f);
				Pen.Leaf(0.02f, 0.28f, 0.66f, -0.36f, 0.140f, Ink, 0.50f);
				Pen.Leaf(0.f, 0.36f, -0.66f, -0.24f, 0.140f, Ink, 0.50f);
				break;
			case ECalAction::Purge:
				// A clean drop, with what it washed away falling off
				Pen.Shape({ { 0.f, -0.94f }, { 0.20f, -0.46f }, { 0.46f, 0.04f }, { 0.40f, 0.46f }, { 0.f, 0.68f },
					{ -0.40f, 0.46f }, { -0.46f, 0.04f }, { -0.20f, -0.46f } }, Ink, true);
				Pen.Cut({ { -0.26f, 0.08f, 0.f }, { -0.18f, 0.36f, 0.042f }, { 0.04f, 0.50f, 0.f } }, 0.45f);
				Pen.Stroke({ { 0.52f, -0.52f, 0.f }, { 0.76f, -0.72f, 0.060f }, { 0.94f, -0.96f, 0.f } }, Accent);
				Pen.Stroke({ { -0.52f, -0.52f, 0.f }, { -0.76f, -0.72f, 0.060f }, { -0.94f, -0.96f, 0.f } }, Accent);
				Pen.Arc(0.f, 0.10f, 0.84f, 18.f, 78.f, 0.074f, Accent);
				Pen.Arc(0.f, 0.10f, 0.84f, 102.f, 162.f, 0.074f, Accent);
				break;
			case ECalAction::Mark:
				// The hunter's eye
				Pen.Stroke({ { -0.96f, 0.10f, 0.f }, { -0.48f, -0.30f, 0.080f }, { 0.f, -0.44f, 0.098f }, { 0.48f, -0.30f, 0.080f }, { 0.96f, 0.10f, 0.f } }, Ink);
				Pen.Stroke({ { -0.96f, 0.10f, 0.f }, { -0.44f, 0.42f, 0.054f }, { 0.f, 0.50f, 0.060f }, { 0.44f, 0.42f, 0.054f }, { 0.96f, 0.10f, 0.f } }, Ink);
				Pen.Shape({ { 0.f, -0.30f }, { 0.24f, 0.05f }, { 0.f, 0.40f }, { -0.24f, 0.05f } }, Accent);
				Pen.Stroke({ { 0.f, -0.96f, 0.f }, { 0.f, -0.66f, 0.060f } }, Accent);
				Pen.Stroke({ { -0.58f, -0.84f, 0.f }, { -0.42f, -0.56f, 0.054f } }, Accent);
				Pen.Stroke({ { 0.58f, -0.84f, 0.f }, { 0.42f, -0.56f, 0.054f } }, Accent);
				break;
			case ECalAction::Beacon:
				// A light standing over the fallen, held between two leaves
				Pen.Stroke({ { 0.f, -1.00f, 0.f }, { 0.f, -0.40f, 0.060f }, { 0.f, 0.62f, 0.110f } }, Accent);
				Pen.Leaf(-0.08f, 0.62f, -0.70f, -0.34f, 0.175f, Ink, 0.52f);
				Pen.Leaf(0.08f, 0.62f, 0.70f, -0.34f, 0.175f, Ink, 0.52f);
				Pen.Stroke({ { -0.92f, 0.76f, 0.f }, { 0.f, 0.86f, 0.074f }, { 0.92f, 0.76f, 0.f } }, Ink);
				Pen.Stroke({ { -0.24f, -0.60f, 0.f }, { -0.42f, -0.84f, 0.046f } }, Accent);
				Pen.Stroke({ { 0.24f, -0.60f, 0.f }, { 0.42f, -0.84f, 0.046f } }, Accent);
				break;
			default:
				Pen.Arc(0.f, 0.f, 0.62f, 0.f, 360.f, 0.07f, Ink, 1.f, 1.f);
				break;
			}
		}

		/** A squat glazed jar with a cloth cap tied down with cord, and a healing leaf on its belly. */
		static void PaintSalveJar(FInkPen& Pen, const FLinearColor& Clay, const FLinearColor& Leaf, const FLinearColor& Cord, bool bHasStock)
		{
			if (bHasStock || Pen.bShadow)
			{
				Pen.Shape({ { -0.34f, -0.34f }, { 0.34f, -0.34f }, { 0.70f, 0.06f }, { 0.68f, 0.54f }, { 0.36f, 0.88f },
					{ -0.36f, 0.88f }, { -0.68f, 0.54f }, { -0.70f, 0.06f } }, Clay, true);
			}
			else
			{
				Pen.Stroke({ { -0.34f, -0.32f, 0.050f }, { -0.66f, 0.06f, 0.054f }, { -0.62f, 0.54f, 0.054f }, { -0.34f, 0.84f, 0.054f },
					{ 0.34f, 0.84f, 0.054f }, { 0.62f, 0.54f, 0.054f }, { 0.66f, 0.06f, 0.054f }, { 0.34f, -0.32f, 0.050f } }, Clay);
			}
			Pen.Shape({ { -0.46f, -0.78f }, { -0.16f, -0.96f }, { 0.20f, -0.94f }, { 0.48f, -0.76f }, { 0.42f, -0.48f }, { -0.42f, -0.48f } }, Clay, true);
			Pen.Stroke({ { -0.58f, -0.24f, 0.f }, { -0.38f, -0.42f, 0.066f }, { 0.38f, -0.42f, 0.066f }, { 0.60f, -0.22f, 0.f } }, Cord);
			if (bHasStock && !Pen.bShadow)
			{
				Pen.Leaf(-0.28f, 0.66f, 0.32f, -0.08f, 0.205f, Leaf, 0.48f);
				Pen.Cut({ { -0.34f, 0.74f, 0.030f }, { 0.f, 0.32f, 0.022f }, { 0.22f, 0.04f, 0.f } }, 0.6f);
			}
		}

		static void PaintPadlock(FInkPen& Pen, const FLinearColor& Shackle, const FLinearColor& Body, const FLinearColor& Core)
		{
			Pen.Stroke({ { -0.42f, 0.06f, 0.110f }, { -0.42f, -0.42f, 0.105f }, { 0.f, -0.84f, 0.105f }, { 0.42f, -0.42f, 0.105f }, { 0.42f, 0.06f, 0.110f } }, Shackle);
			Pen.Shape({ { -0.66f, -0.04f }, { 0.66f, -0.04f }, { 0.60f, 0.86f }, { -0.60f, 0.86f } }, Body);
			Pen.Stroke({ { 0.f, 0.28f, 0.120f }, { 0.f, 0.62f, 0.060f } }, Core);
		}

		static void PaintShield(FInkPen& Pen, const FLinearColor& Color)
		{
			Pen.Shape({ { 0.f, -0.94f }, { 0.74f, -0.62f }, { 0.62f, 0.26f }, { 0.f, 0.96f }, { -0.62f, 0.26f }, { -0.74f, -0.62f } }, Color);
			Pen.Cut({ { 0.f, -0.66f, 0.f }, { 0.f, 0.f, 0.090f }, { 0.f, 0.62f, 0.f } }, 0.6f);
		}

		/** Lays a soft umber shadow and then the painting itself. Paint is called as Paint(Pen, bShadow). */
		template <typename TPaint>
		static void Inked(FTriBatch& B, const FVector2D& C, float R, float Degrees, float S, float Alpha, TPaint&& Paint, float ClipTop = -1.0e6f)
		{
			if (Alpha <= 0.01f || R <= 1.f)
			{
				return;
			}
			if (ClipTop < -1.0e5f)
			{
				FInkPen Under(B, C + FVector2D(0.8f * S, 1.5f * S), R, Degrees);
				Under.bShadow = true;
				Under.Smooth = 1;
				Under.GrowPx = 1.1f * S;
				Under.SoftPx = 3.6f * S;
				Paint(Under, true);
			}
			FInkPen Pen(B, C, R, Degrees);
			Pen.ClipTop = ClipTop;
			Paint(Pen, false);
		}

		static constexpr float ShadowInk = 0.50f;
		static constexpr float WeaponLean = -45.f;

		static void Weapon(FTriBatch& B, ECalyxWeapon Kind, const FVector2D& C, float R, float S,
			const FLinearColor& Ink, const FLinearColor& Accent, float Alpha, float ClipTop = -1.0e6f)
		{
			// Wide heads are drawn a little smaller and moved, so every weapon fills the same square
			FVector2D At = C;
			float Size = R;
			if (Kind == ECalyxWeapon::Bow)
			{
				At = C + FVector2D(0.17f * R, -0.17f * R);
				Size = R * 0.86f;
			}
			else if (Kind == ECalyxWeapon::Maul || Kind == ECalyxWeapon::Pulse)
			{
				At = C + FVector2D(-0.06f * R, 0.14f * R);
				Size = R * 0.90f;
			}
			Inked(B, At, Size, WeaponLean, S, Alpha, [&](FInkPen& Pen, bool bUnder)
			{
				const FLinearColor Dark = WithAlpha(Inks().Umber, Alpha * ShadowInk);
				PaintWeapon(Pen, Kind, bUnder ? Dark : WithAlpha(Ink, Alpha), bUnder ? Dark : WithAlpha(Accent, Alpha));
			}, ClipTop);
		}

		static void Skill(FTriBatch& B, ECalAction Action, const FVector2D& C, float R, float S,
			const FLinearColor& Ink, const FLinearColor& Accent, float Alpha, float ClipTop = -1.0e6f)
		{
			Inked(B, C, R, 0.f, S, Alpha, [&](FInkPen& Pen, bool bUnder)
			{
				const FLinearColor Dark = WithAlpha(Inks().Umber, Alpha * ShadowInk);
				PaintSkill(Pen, Action, bUnder ? Dark : WithAlpha(Ink, Alpha), bUnder ? Dark : WithAlpha(Accent, Alpha));
			}, ClipTop);
		}

		// ------------------------------------------------------------------ brush-worn tracks

		/**
		 * One loaded brush stroke, W long and H tall, painted only between From and To (0..1).
		 * The outline depends on the place along the whole stroke, so a fill always sits exactly on its track.
		 */
		static void Track(FTriBatch& B, float X, float Y, float W, float H, int32 Seed, float From, float To,
			const FLinearColor& Left, const FLinearColor& Right, float GrowPx = 0.f, float SoftPx = 1.1f, float Shade = 0.f)
		{
			From = FMath::Clamp(From, 0.f, 1.f);
			To = FMath::Clamp(To, 0.f, 1.f);
			if (To - From < 0.0015f || W < 2.f || H <= 0.2f)
			{
				return;
			}
			// A wide soft shadow hides detail, and a thin line has none to show.
			const int32 Columns = SoftPx > 2.5f ? 10 : (H < 6.f ? 16 : 28);
			auto Edges = [&](float T, float& Top, float& Bottom)
			{
				const float Place = 1.f + T * 10.f + 0.8f * FMath::Sin(T * 9.f + static_cast<float>(Seed));
				const int32 Cell = FMath::FloorToInt(Place);
				const float Mix = FMath::SmoothStep(0.f, 1.f, Place - static_cast<float>(Cell));
				const float WearTop = FMath::Lerp(Grain(Seed, Cell), Grain(Seed, Cell + 1), Mix);
				const float WearBottom = FMath::Lerp(Grain(Seed + 7, Cell), Grain(Seed + 7, Cell + 1), Mix);
				const float Press = FMath::Lerp(0.34f, 1.f, FMath::SmoothStep(0.f, 0.035f, T)) * FMath::Lerp(1.f, 0.26f, FMath::SmoothStep(0.84f, 1.f, T));
				const float Mid = Y + H * (0.5f + 0.05f * FMath::Sin(T * 5.1f + static_cast<float>(Seed)));
				Top = Mid - H * 0.5f * Press * (1.f - 0.24f * WearTop) - GrowPx;
				Bottom = Mid + H * 0.5f * Press * (1.f - 0.30f * WearBottom) + GrowPx;
			};
			auto Lit = [&](const FLinearColor& C, float Amount)
			{
				FLinearColor Out = Amount >= 0.f ? FMath::Lerp(C, Inks().Bone, Amount) : FMath::Lerp(C, Inks().Umber, -Amount);
				Out.A = C.A;
				return Out;
			};

			float PrevX = 0.f, PrevTop = 0.f, PrevBottom = 0.f;
			FLinearColor PrevCol = Left;
			const int32 First = FMath::FloorToInt(From * Columns);
			const int32 Last = FMath::CeilToInt(To * Columns);
			for (int32 I = First; I <= Last; ++I)
			{
				const float T = FMath::Clamp(static_cast<float>(I) / static_cast<float>(Columns), From, To);
				float Top = 0.f, Bottom = 0.f;
				Edges(T, Top, Bottom);
				const float ColX = X + W * T;
				const FLinearColor Col = FMath::Lerp(Left, Right, T);
				if (I > First)
				{
					const float Half = SoftPx * 0.5f;
					auto Band = [&](float A0, float A1, float B0, float B1, const FLinearColor& CA0, const FLinearColor& CA1, const FLinearColor& CB0, const FLinearColor& CB1)
					{
						B.AddQuad(FVector2D(PrevX, A0), FVector2D(ColX, A1), FVector2D(ColX, B1), FVector2D(PrevX, B0), CA0, CA1, CB1, CB0);
					};
					const FLinearColor TopWas = Lit(PrevCol, Shade), TopNow = Lit(Col, Shade);
					const FLinearColor LowWas = Lit(PrevCol, -Shade), LowNow = Lit(Col, -Shade);
					const float MidWas = FMath::Lerp(PrevTop, PrevBottom, 0.42f);
					const float MidNow = FMath::Lerp(Top, Bottom, 0.42f);
					Band(PrevTop - Half, Top - Half, FMath::Min(PrevTop + Half, MidWas), FMath::Min(Top + Half, MidNow),
						WithAlpha(TopWas, 0.f), WithAlpha(TopNow, 0.f), TopWas, TopNow);
					if (Shade > 0.f)
					{
						Band(FMath::Min(PrevTop + Half, MidWas), FMath::Min(Top + Half, MidNow), MidWas, MidNow, TopWas, TopNow, PrevCol, Col);
						Band(MidWas, MidNow, FMath::Max(PrevBottom - Half, MidWas), FMath::Max(Bottom - Half, MidNow), PrevCol, Col, LowWas, LowNow);
					}
					else
					{
						Band(FMath::Min(PrevTop + Half, MidWas), FMath::Min(Top + Half, MidNow),
							FMath::Max(PrevBottom - Half, MidWas), FMath::Max(Bottom - Half, MidNow), PrevCol, Col, PrevCol, Col);
					}
					Band(FMath::Max(PrevBottom - Half, MidWas), FMath::Max(Bottom - Half, MidNow), PrevBottom + Half, Bottom + Half,
						LowWas, LowNow, WithAlpha(LowWas, 0.f), WithAlpha(LowNow, 0.f));
				}
				PrevX = ColX;
				PrevTop = Top;
				PrevBottom = Bottom;
				PrevCol = Col;
			}

			// Loose hairs where the brush left the surface
			if (To > 0.995f && H > 4.f)
			{
				FInkPen Hair(B, FVector2D(X + W, Y), H);
				Hair.SoftPx = SoftPx;
				Hair.GrowPx = GrowPx * 0.5f;
				const FLinearColor Thin = WithAlpha(Right, 0.72f);
				Hair.Stroke({ { -1.5f, 0.22f, 0.085f }, { 0.25f, 0.20f + 0.06f * Grain(Seed, 41), 0.f } }, Thin, true);
				Hair.Stroke({ { -0.9f, 0.50f, 0.080f }, { 0.85f, 0.47f + 0.06f * Grain(Seed, 42), 0.f } }, Thin, true);
				Hair.Stroke({ { -1.8f, 0.78f, 0.080f }, { 0.05f, 0.80f, 0.f } }, Thin, true);
			}
		}

		/** The dark, worn stroke a fill is painted on, with its own soft shadow. */
		static void TrackBed(FTriBatch& B, float X, float Y, float W, float H, int32 Seed, float S, float Alpha)
		{
			const FLinearColor Dark = WithAlpha(Inks().Umber, 0.34f * Alpha);
			Track(B, X, Y + 1.f * S, W, H, Seed, 0.f, 1.f, Dark, Dark, 1.2f * S, 4.5f * S);
			const FLinearColor Bed = WithAlpha(Inks().Umber, 0.66f * Alpha);
			Track(B, X, Y, W, H, Seed, 0.f, 1.f, Bed, WithAlpha(Bed, 0.82f), 0.4f * S);
		}

		/** Three by three cells: the middle one Full, fading to None at the outside. */
		static void SoftGrid(FTriBatch& B, const float (&Xs)[4], const float (&Ys)[4], const FLinearColor& Full, const FLinearColor& None)
		{
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Col = 0; Col < 3; ++Col)
				{
					auto Ink = [&](int32 I, int32 J) -> const FLinearColor& { return (I == 1 || I == 2) && (J == 1 || J == 2) ? Full : None; };
					const FVector2D P00(Xs[Col], Ys[Row]), P10(Xs[Col + 1], Ys[Row]), P11(Xs[Col + 1], Ys[Row + 1]), P01(Xs[Col], Ys[Row + 1]);
					// Split each corner across, between its two clear neighbours, so no crease runs out to the tip.
					if ((Row == 0 && Col == 0) || (Row == 2 && Col == 2))
					{
						B.AddTri(P00, P10, P01, Ink(Col, Row), Ink(Col + 1, Row), Ink(Col, Row + 1));
						B.AddTri(P10, P11, P01, Ink(Col + 1, Row), Ink(Col + 1, Row + 1), Ink(Col, Row + 1));
					}
					else
					{
						B.AddQuad(P00, P10, P11, P01, Ink(Col, Row), Ink(Col + 1, Row), Ink(Col + 1, Row + 1), Ink(Col, Row + 1));
					}
				}
			}
		}

		/** A wash of umber with no outline, for words that cross bright sky. */
		static void Wash(FTriBatch& B, float X, float Y, float W, float H, float Alpha, float FadeLeft = 0.16f, float FadeRight = 0.30f)
		{
			if (Alpha <= 0.01f)
			{
				return;
			}
			const float Xs[4] = { X, X + W * FadeLeft, X + W * (1.f - FadeRight), X + W };
			const float Ys[4] = { Y, Y + H * 0.34f, Y + H * 0.66f, Y + H };
			const FLinearColor Full = WithAlpha(Inks().Umber, Alpha);
			const FLinearColor None = WithAlpha(Inks().Umber, 0.f);
			SoftGrid(B, Xs, Ys, Full, None);
		}

		/** Solid shade with soft edges, for the one page that has to be read: the F1 reference. */
		static void Sheet(FTriBatch& B, float X, float Y, float W, float H, float Alpha, float Soft)
		{
			const float Xs[4] = { X - Soft, X, X + W, X + W + Soft };
			const float Ys[4] = { Y - Soft, Y, Y + H, Y + H + Soft };
			const FLinearColor Full = WithAlpha(SRGB(19, 16, 13), Alpha);
			const FLinearColor None = WithAlpha(Full, 0.f);
			SoftGrid(B, Xs, Ys, Full, None);
		}

		/** A short tapered gold stroke, used to underline the thing that matters now. */
		static void Underline(FTriBatch& B, float X, float Y, float W, float HalfH, const FLinearColor& Color)
		{
			FInkPen Pen(B, FVector2D(X, Y), W);
			const float Thick = HalfH / FMath::Max(1.f, W);
			Pen.Stroke({ { 0.f, 0.f, 0.f }, { 0.22f, -Thick * 0.3f, Thick }, { 0.68f, Thick * 0.2f, Thick * 0.8f }, { 1.f, -Thick * 0.5f, 0.f } }, Color);
		}

		/** Largest size up to Pt at which Words fits in MaxW. */
		static float FitPt(const FTextDrawer& Text, FStringView Words, float Pt, float MaxW, EWeight Weight = EWeight::Bold)
		{
			const float Wide = static_cast<float>(Text.Measure(Words, Pt, Weight).X);
			return Wide > MaxW ? FMath::Max(6.5f, Pt * MaxW / Wide) : Pt;
		}
	}
