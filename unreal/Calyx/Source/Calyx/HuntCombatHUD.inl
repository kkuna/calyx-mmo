// Part 3 desktop combat HUD helpers included inside namespace CalyxHuntHUD (HuntHUD.cpp).
// Reuses FPalette, FTriBatch, FTextDrawer, DrawKeycap, ProjectSafe, HorizontalBearing2D,
// IsWorldPointOnScreen, DrawSpearGlyph, DrawBowGlyph, FDamagePop, and DrawDamagePopups.

	static constexpr float DummyCrownRadiusCm = 24.5f;

	// ------------------------------------------------------------------ 20 distinct weapon skill glyphs across all 5 roles

	static FLinearColor SkillAccentColor(ECalAction Action)
	{
		const FPalette& P = Colors();
		switch (Action)
		{
		case ECalAction::Lunge:     return P.AmberBright;
		case ECalAction::Taunt:     return P.TealBright;
		case ECalAction::Slam:      return P.Amber;
		case ECalAction::Dome:      return P.TealBright;
		case ECalAction::Fire:      return P.EmberBright;
		case ECalAction::Frost:     return P.Frost;
		case ECalAction::Tear:      return P.TealBright;
		case ECalAction::Volley:    return P.AmberBright;
		case ECalAction::Cleave:    return P.AmberBright;
		case ECalAction::Whirlwind: return P.Amber;
		case ECalAction::Leap:      return P.EmberBright;
		case ECalAction::Overdrive: return P.TealBright;
		case ECalAction::Blaze:     return P.EmberBright;
		case ECalAction::Tether:    return P.AmberBright;
		case ECalAction::Nova:      return P.Frost;
		case ECalAction::Beam:      return P.TealBright;
		case ECalAction::Circle:    return P.TealBright;
		case ECalAction::Purge:     return P.Frost;
		case ECalAction::Mark:      return P.AmberBright;
		case ECalAction::Beacon:    return P.TealBright;
		default:                    return P.IvorySoft;
		}
	}

	static const TCHAR* SkillShortName(ECalAction Action)
	{
		switch (Action)
		{
		case ECalAction::Lunge:     return TEXT("Lunge");
		case ECalAction::Taunt:     return TEXT("Taunt");
		case ECalAction::Slam:      return TEXT("Slam");
		case ECalAction::Dome:      return TEXT("Dome");
		case ECalAction::Fire:      return TEXT("Fire");
		case ECalAction::Frost:     return TEXT("Frost");
		case ECalAction::Tear:      return TEXT("Tear");
		case ECalAction::Volley:    return TEXT("Volley");
		case ECalAction::Cleave:    return TEXT("Cleave");
		case ECalAction::Whirlwind: return TEXT("Whirl");
		case ECalAction::Leap:      return TEXT("Leap");
		case ECalAction::Overdrive: return TEXT("Drive");
		case ECalAction::Blaze:     return TEXT("Blaze");
		case ECalAction::Tether:    return TEXT("Tether");
		case ECalAction::Nova:      return TEXT("Nova");
		case ECalAction::Beam:      return TEXT("Beam");
		case ECalAction::Circle:    return TEXT("Circle");
		case ECalAction::Purge:     return TEXT("Purge");
		case ECalAction::Mark:      return TEXT("Mark");
		case ECalAction::Beacon:    return TEXT("Beacon");
		default:                    return TEXT("");
		}
	}

	static const TCHAR* SkillShortMeaning(ECalAction Action)
	{
		switch (Action)
		{
		case ECalAction::Lunge:     return TEXT("Gap close \u00B7 +18 charge");
		case ECalAction::Taunt:     return TEXT("AoE provoke \u00B7 2.6s shield");
		case ECalAction::Slam:      return TEXT("Expose \u00B7 30 chg empowers");
		case ECalAction::Dome:      return TEXT("3.5s ally barrier dome");
		case ECalAction::Fire:      return TEXT("Ignites target \u00B7 burn DoT");
		case ECalAction::Frost:     return TEXT("Expose +50% \u00B7 chill windup");
		case ECalAction::Tear:      return TEXT("Delayed sonic blast \u00B7 stun");
		case ECalAction::Volley:    return TEXT("3-arrow fanned barrage");
		case ECalAction::Cleave:    return TEXT("Wide arc \u00B7 armor shred");
		case ECalAction::Whirlwind: return TEXT("Spinning 4-hit AoE sweep");
		case ECalAction::Leap:      return TEXT("Leap slam \u00B7 bonus part tear");
		case ECalAction::Overdrive: return TEXT("6s haste \u00B7 bonus Shock hits");
		case ECalAction::Blaze:     return TEXT("4s fire pool \u00B7 Burn & fuse");
		case ECalAction::Tether:    return TEXT("Shock root \u00B7 stops charges");
		case ECalAction::Nova:      return TEXT("Frost burst \u00B7 Expose +50%");
		case ECalAction::Beam:      return TEXT("Piercing channeled Shock");
		case ECalAction::Circle:    return TEXT("6s ground AoE heal zone");
		case ECalAction::Purge:     return TEXT("Cleanses ailments \u00B7 burst heal");
		case ECalAction::Mark:      return TEXT("8s mark \u00B7 +20% weak dmg");
		case ECalAction::Beacon:    return TEXT("Ally shield \u00B7 2\u00D7 downed rescue");
		default:                    return TEXT("");
		}
	}

	/** Distinct geometric icon per weapon skill (all 5 roles / 20 skills), centered at C with half-extent R. */
	static void DrawSkillGlyph(FTriBatch& B, ECalAction Action, const FVector2D& C, float R,
		const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const float Thick = FMath::Max(1.25f, R * 0.14f);
		switch (Action)
		{
		case ECalAction::Lunge:
		{
			// Forward thrusting lance + twin kinetic speed streaks
			const FVector2D Dir(0.866, -0.5);
			const FVector2D Perp(-Dir.Y, Dir.X);
			B.AddStroke(C - Dir * (R * 0.85f), C + Dir * (R * 0.42f), Thick, WithAlpha(Ink, 0.90f));
			const FVector2D Tip[4] = {
				C + Dir * (R * 0.30f),
				C + Dir * (R * 0.56f) + Perp * (R * 0.28f),
				C + Dir * (R * 0.98f),
				C + Dir * (R * 0.56f) - Perp * (R * 0.28f)
			};
			B.AddConvexPoly(Tip, 4, Ink);
			B.AddStroke(C - Dir * (R * 0.88f) + Perp * (R * 0.34f), C - Dir * (R * 0.18f) + Perp * (R * 0.34f), Thick * 0.85f, Accent);
			B.AddStroke(C - Dir * (R * 0.72f) - Perp * (R * 0.36f), C - Dir * (R * 0.08f) - Perp * (R * 0.36f), Thick * 0.85f, WithAlpha(Accent, 0.80f));
			break;
		}
		case ECalAction::Taunt:
		{
			// Central shield core + concentric outward pulse arcs
			const FVector2D Shield[5] = {
				C + FVector2D(-R * 0.34f, -R * 0.34f),
				C + FVector2D( R * 0.34f, -R * 0.34f),
				C + FVector2D( R * 0.30f,  R * 0.14f),
				C + FVector2D( 0.0,        R * 0.44f),
				C + FVector2D(-R * 0.30f,  R * 0.14f)
			};
			B.AddConvexPoly(Shield, 5, Ink);
			B.AddArc(C, R * 0.64f, -45.f, 45.f, 6, Thick * 0.9f, Accent);
			B.AddArc(C, R * 0.64f, 135.f, 225.f, 6, Thick * 0.9f, Accent);
			B.AddArc(C, R * 0.92f, -38.f, 38.f, 6, Thick * 0.8f, WithAlpha(Accent, 0.72f));
			B.AddArc(C, R * 0.92f, 142.f, 218.f, 6, Thick * 0.8f, WithAlpha(Accent, 0.72f));
			break;
		}
		case ECalAction::Slam:
		{
			// Heavy downward strike wedge + fractured ground arc
			const FVector2D Wedge[3] = {
				C + FVector2D(-R * 0.32f, -R * 0.86f),
				C + FVector2D( R * 0.32f, -R * 0.86f),
				C + FVector2D( 0.0,        R * 0.24f)
			};
			B.AddConvexPoly(Wedge, 3, Ink);
			B.AddArc(C + FVector2D(0.0, R * 0.40f), R * 0.76f, -155.f, -25.f, 10, Thick * 1.05f, Accent);
			B.AddStroke(C + FVector2D(-R * 0.82f, R * 0.56f), C + FVector2D(-R * 0.22f, R * 0.36f), Thick * 0.85f, Accent);
			B.AddStroke(C + FVector2D( R * 0.82f, R * 0.56f), C + FVector2D( R * 0.22f, R * 0.36f), Thick * 0.85f, Accent);
			B.AddDiamond(C + FVector2D(0.0, R * 0.52f), R * 0.22f, Ink);
			break;
		}
		case ECalAction::Dome:
		{
			// Vaulted Aegis barrier arch + grounded base + inner crystal
			B.AddArc(C + FVector2D(0.0, R * 0.46f), R * 0.86f, -175.f, -5.f, 14, Thick * 1.15f, Ink);
			B.AddArc(C + FVector2D(0.0, R * 0.46f), R * 0.60f, -162.f, -18.f, 10, Thick * 0.80f, WithAlpha(Accent, 0.75f));
			B.AddStroke(C + FVector2D(-R * 0.90f, R * 0.48f), C + FVector2D(R * 0.90f, R * 0.48f), Thick, WithAlpha(Ink, 0.85f));
			B.AddDiamond(C + FVector2D(0.0, R * 0.14f), R * 0.26f, Accent);
			break;
		}
		case ECalAction::Fire:
		{
			// Stylized rising ember flame + inner spark + base bar
			const FVector2D Outer[5] = {
				C + FVector2D( 0.0,       -R * 0.92f),
				C + FVector2D( R * 0.56f,  R * 0.06f),
				C + FVector2D( R * 0.36f,  R * 0.68f),
				C + FVector2D(-R * 0.36f,  R * 0.68f),
				C + FVector2D(-R * 0.56f,  R * 0.06f)
			};
			B.AddConvexPoly(Outer, 5, Accent);
			const FVector2D Core[4] = {
				C + FVector2D( 0.0,       -R * 0.34f),
				C + FVector2D( R * 0.24f,  R * 0.26f),
				C + FVector2D( 0.0,        R * 0.62f),
				C + FVector2D(-R * 0.24f,  R * 0.26f)
			};
			B.AddConvexPoly(Core, 4, Ink);
			B.AddStroke(C + FVector2D(-R * 0.66f, R * 0.78f), C + FVector2D(R * 0.66f, R * 0.78f), Thick * 0.8f, WithAlpha(Ink, 0.65f));
			break;
		}
		case ECalAction::Frost:
		{
			// 6-ray crystalline frost star + faceted ice diamond
			for (int32 I = 0; I < 3; ++I)
			{
				const float Ang = FMath::DegreesToRadians(I * 60.f - 90.f);
				const FVector2D D(FMath::Cos(Ang), FMath::Sin(Ang));
				B.AddStroke(C - D * (R * 0.86f), C + D * (R * 0.86f), Thick * 0.95f, Ink);
			}
			B.AddDiamond(C, R * 0.36f, Accent);
			B.AddDiamondOutline(C, R * 0.62f, Thick * 0.75f, WithAlpha(Accent, 0.75f));
			break;
		}
		case ECalAction::Tear:
		{
			// Fractured sonic shock ring + splitting blast line
			B.AddArc(C, R * 0.68f, -72.f, 72.f, 10, Thick * 1.05f, Accent);
			B.AddArc(C, R * 0.68f, 108.f, 252.f, 10, Thick * 1.05f, Accent);
			B.AddDiamond(C, R * 0.26f, Ink);
			B.AddStroke(C + FVector2D(-R * 0.26f, -R * 0.86f), C + FVector2D(R * 0.26f, R * 0.86f), Thick * 0.95f, Ink);
			break;
		}
		case ECalAction::Volley:
		{
			// Three fanned falling arrows
			const float Offsets[3] = { -0.52f, 0.f, 0.52f };
			const float YShifts[3] = { 0.14f, -0.10f, 0.14f };
			const FVector2D Dir(0.58, 0.81);
			const FVector2D Perp(-Dir.Y, Dir.X);
			for (int32 I = 0; I < 3; ++I)
			{
				const FVector2D Mid = C + Perp * (R * Offsets[I]) + FVector2D(0.0, R * YShifts[I]);
				const FVector2D Tail = Mid - Dir * (R * 0.62f);
				const FVector2D Head = Mid + Dir * (R * 0.52f);
				B.AddStroke(Tail, Head, Thick * 0.85f, I == 1 ? Ink : WithAlpha(Ink, 0.82f));
				const FVector2D Tri[3] = {
					Head + Dir * (R * 0.18f),
					Head - Dir * (R * 0.16f) + Perp * (R * 0.17f),
					Head - Dir * (R * 0.16f) - Perp * (R * 0.17f)
				};
				B.AddConvexPoly(Tri, 3, Accent);
			}
			break;
		}
		case ECalAction::Cleave:
		{
			// Wide horizontal rending slash arc + armor-shred fracture notch
			B.AddArc(C + FVector2D(-R * 0.10f, R * 0.24f), R * 0.82f, -152.f, -24.f, 12, Thick * 1.25f, Ink);
			B.AddArc(C + FVector2D(-R * 0.10f, R * 0.24f), R * 0.56f, -142.f, -34.f, 10, Thick * 0.85f, Accent);
			B.AddStroke(C + FVector2D(-R * 0.72f, R * 0.42f), C + FVector2D(R * 0.68f, -R * 0.46f), Thick * 0.95f, Accent);
			break;
		}
		case ECalAction::Whirlwind:
		{
			// Opposing vortex blades spinning around central hub
			B.AddArc(C, R * 0.78f, -155.f, -25.f, 10, Thick * 1.1f, Ink);
			B.AddArc(C, R * 0.78f, 25.f, 155.f, 10, Thick * 1.1f, Ink);
			B.AddArc(C, R * 0.48f, -70.f, 55.f, 8, Thick * 0.85f, Accent);
			B.AddArc(C, R * 0.48f, 110.f, 235.f, 8, Thick * 0.85f, Accent);
			B.AddDiamond(C, R * 0.22f, Accent);
			break;
		}
		case ECalAction::Leap:
		{
			// High parabolic leap arc diving onto a cracked impact diamond
			B.AddArc(C + FVector2D(-R * 0.14f, R * 0.26f), R * 0.78f, -172.f, -36.f, 12, Thick * 1.05f, Ink);
			const FVector2D Impact = C + FVector2D(R * 0.42f, R * 0.36f);
			B.AddDiamond(Impact, R * 0.30f, Accent);
			B.AddStroke(Impact + FVector2D(-R * 0.46f, R * 0.30f), Impact + FVector2D(R * 0.44f, R * 0.30f), Thick * 0.9f, WithAlpha(Ink, 0.85f));
			break;
		}
		case ECalAction::Overdrive:
		{
			// Sharp kinetic lightning bolt + twin speed chevrons
			const FVector2D Bolt[4] = {
				C + FVector2D( R * 0.20f, -R * 0.90f),
				C + FVector2D(-R * 0.32f,  R * 0.04f),
				C + FVector2D( R * 0.30f, -R * 0.04f),
				C + FVector2D(-R * 0.20f,  R * 0.90f)
			};
			B.AddPolyline(Bolt, 4, false, Thick * 1.35f, Accent);
			B.AddArc(C, R * 0.82f, -35.f, 35.f, 6, Thick * 0.85f, WithAlpha(Ink, 0.82f));
			B.AddArc(C, R * 0.82f, 145.f, 215.f, 6, Thick * 0.85f, WithAlpha(Ink, 0.82f));
			break;
		}
		case ECalAction::Blaze:
		{
			// Ground fire ring pool + rising blaze plume
			const FVector2D Flame[4] = {
				C + FVector2D( 0.0,       -R * 0.88f),
				C + FVector2D( R * 0.44f, -R * 0.04f),
				C + FVector2D( 0.0,        R * 0.34f),
				C + FVector2D(-R * 0.44f, -R * 0.04f)
			};
			B.AddConvexPoly(Flame, 4, Accent);
			B.AddDiamond(C + FVector2D(0.0, -R * 0.14f), R * 0.22f, Ink);
			B.AddArc(C + FVector2D(0.0, R * 0.46f), R * 0.78f, -160.f, -20.f, 10, Thick * 0.95f, WithAlpha(Ink, 0.86f));
			B.AddStroke(C + FVector2D(-R * 0.82f, R * 0.54f), C + FVector2D(R * 0.82f, R * 0.54f), Thick * 0.95f, Accent);
			break;
		}
		case ECalAction::Tether:
		{
			// Twin shock anchor nodes linked by taut zig-zag tether
			const FVector2D LeftN = C + FVector2D(-R * 0.66f, R * 0.30f);
			const FVector2D RightN = C + FVector2D(R * 0.66f, -R * 0.30f);
			B.AddDiamond(LeftN, R * 0.26f, Ink);
			B.AddDiamond(RightN, R * 0.26f, Ink);
			const FVector2D Link[4] = {
				LeftN,
				C + FVector2D(-R * 0.12f, -R * 0.24f),
				C + FVector2D( R * 0.12f,  R * 0.24f),
				RightN
			};
			B.AddPolyline(Link, 4, false, Thick * 1.05f, Accent);
			break;
		}
		case ECalAction::Nova:
		{
			// Expanding frost burst ring + 6-point cryo star
			B.AddArc(C, R * 0.82f, 0.f, 360.f, 18, Thick * 0.90f, WithAlpha(Accent, 0.82f));
			for (int32 I = 0; I < 3; ++I)
			{
				const float Ang = FMath::DegreesToRadians(I * 60.f - 90.f);
				const FVector2D D(FMath::Cos(Ang), FMath::Sin(Ang));
				B.AddStroke(C - D * (R * 0.62f), C + D * (R * 0.62f), Thick * 0.90f, Ink);
			}
			B.AddDiamond(C, R * 0.24f, Accent);
			break;
		}
		case ECalAction::Beam:
		{
			// Focused emitter diamond projecting twin parallel piercing rays
			const FVector2D Dir(0.866, -0.5);
			const FVector2D Perp(-Dir.Y, Dir.X);
			const FVector2D Src = C - Dir * (R * 0.68f);
			const FVector2D End = C + Dir * (R * 0.90f);
			B.AddDiamond(Src, R * 0.28f, Ink);
			B.AddStroke(Src, End, Thick * 1.35f, Accent);
			B.AddStroke(Src + Perp * (R * 0.22f), End + Perp * (R * 0.12f), Thick * 0.70f, WithAlpha(Ink, 0.78f));
			B.AddStroke(Src - Perp * (R * 0.22f), End - Perp * (R * 0.12f), Thick * 0.70f, WithAlpha(Ink, 0.78f));
			break;
		}
		case ECalAction::Circle:
		{
			// Verdant ground healing circle + inner restorative cross
			B.AddArc(C, R * 0.82f, 0.f, 360.f, 18, Thick * 1.05f, Accent);
			B.AddStroke(C + FVector2D(-R * 0.42f, 0.0), C + FVector2D(R * 0.42f, 0.0), Thick * 1.15f, Ink);
			B.AddStroke(C + FVector2D(0.0, -R * 0.42f), C + FVector2D(0.0, R * 0.42f), Thick * 1.15f, Ink);
			break;
		}
		case ECalAction::Purge:
		{
			// Cleansing starburst diamond + outward purge wave arcs
			B.AddDiamond(C, R * 0.36f, Ink);
			B.AddArc(C, R * 0.72f, -135.f, -45.f, 6, Thick * 1.05f, Accent);
			B.AddArc(C, R * 0.72f, 45.f, 135.f, 6, Thick * 1.05f, Accent);
			B.AddArc(C, R * 0.72f, 145.f, 215.f, 6, Thick * 0.90f, WithAlpha(Accent, 0.78f));
			B.AddArc(C, R * 0.72f, -35.f, 35.f, 6, Thick * 0.90f, WithAlpha(Accent, 0.78f));
			break;
		}
		case ECalAction::Mark:
		{
			// Precision Hunter's Mark diamond + 4 cardinal target ticks
			B.AddDiamondOutline(C, R * 0.52f, Thick * 1.05f, Accent);
			B.AddDiamond(C, R * 0.22f, Ink);
			B.AddStroke(C + FVector2D(0.0, -R * 0.92f), C + FVector2D(0.0, -R * 0.58f), Thick * 0.95f, Ink);
			B.AddStroke(C + FVector2D(0.0,  R * 0.58f), C + FVector2D(0.0,  R * 0.92f), Thick * 0.95f, Ink);
			B.AddStroke(C + FVector2D(-R * 0.92f, 0.0), C + FVector2D(-R * 0.58f, 0.0), Thick * 0.95f, Ink);
			B.AddStroke(C + FVector2D( R * 0.58f, 0.0), C + FVector2D( R * 0.92f, 0.0), Thick * 0.95f, Ink);
			break;
		}
		case ECalAction::Beacon:
		{
			// Vertical revive beacon beam + shield diamond + restorative cross
			B.AddStroke(C + FVector2D(0.0, -R * 0.92f), C + FVector2D(0.0, R * 0.84f), Thick * 1.05f, WithAlpha(Accent, 0.78f));
			B.AddDiamondOutline(C + FVector2D(0.0, R * 0.12f), R * 0.58f, Thick * 1.05f, Accent);
			B.AddStroke(C + FVector2D(-R * 0.30f, R * 0.12f), C + FVector2D(R * 0.30f, R * 0.12f), Thick * 1.1f, Ink);
			B.AddStroke(C + FVector2D(0.0, -R * 0.18f), C + FVector2D(0.0, R * 0.42f), Thick * 1.1f, Ink);
			break;
		}
		default:
			B.AddDiamondOutline(C, R * 0.45f, Thick, Ink);
			break;
		}
	}

	// ------------------------------------------------------------------ Shared Line-of-Sight Helper for Combat Targets

	static bool IsTargetOccluded(UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me,
		const AActor* Target, const FVector& CamLoc, const FVector& PointA, const FVector& PointB)
	{
		if (!World || !Target)
		{
			return false;
		}
		FCollisionQueryParams OccParams(SCENE_QUERY_STAT(CalyxHudTargetLOS), false, Me);
		OccParams.AddIgnoredActor(Target);
		if (const AActor* ViewTarget = PC ? PC->GetViewTarget() : nullptr)
		{
			if (ViewTarget != Me && ViewTarget != Target)
			{
				OccParams.AddIgnoredActor(ViewTarget);
			}
		}

		const float DistA = static_cast<float>(FVector::Dist(CamLoc, PointA));
		FHitResult HitA;
		const bool bBlockedA = World->LineTraceSingleByChannel(HitA, CamLoc, PointA, ECC_Visibility, OccParams)
			&& HitA.Distance < DistA - 55.f;
		if (!bBlockedA)
		{
			return false;
		}
		const float DistB = static_cast<float>(FVector::Dist(CamLoc, PointB));
		FHitResult HitB;
		return World->LineTraceSingleByChannel(HitB, CamLoc, PointB, ECC_Visibility, OccParams)
			&& HitB.Distance < DistB - 55.f;
	}

	// ------------------------------------------------------------------ Bottom-Right Restrained Combat Bar (Weapon [Q] + 4 Skills + Resource)

	/**
	 * Bottom-right edge-anchored combat instrument (all 5 weapon roles):
	 * - Economizes softly while exploring peacefully; expands to crisp full clarity when fighting, aiming,
	 *   guarding, drawing, charging, channeling, overdriven, carrying kinetic charge, or cooling down.
	 * - Displays active weapon crest ([Q] swap to actual stowed weapon via Worn() + combo pips + swap sweep),
	 *   4 distinct weapon skill glyphs (1-4) with live cooldown sweeps/timers, and weapon-appropriate resource strip.
	 */
	static float DrawCombatDock(FTriBatch& B, const FTextDrawer& Text,
		const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat, const FHudKeyLabels& Keys,
		float RightAnchorX, float BottomAnchorY, float S, float Now, float ActiveAlpha,
		const UCalyxSupportComponent* Support = nullptr)
	{
		const FPalette& P = Colors();
		const ECalyxWeapon Weapon = ResolveHeldWeapon(Me, Combat);
		const ECalyxWeapon Stowed = ResolveStowedWeapon(Me, Combat, Me ? Me->Profile.Get() : nullptr);
		const bool bSpear = (Weapon == ECalyxWeapon::Spear);
		const bool bBow = (Weapon == ECalyxWeapon::Bow);
		const bool bMaul = (Weapon == ECalyxWeapon::Maul);
		const bool bPulse = (Weapon == ECalyxWeapon::Pulse);
		const bool bMender = (Weapon == ECalyxWeapon::Mender);

		const bool bSwapping = Combat ? Combat->IsSwapping() : (Me->PoseInput.SwapTime >= 0.f && Me->PoseInput.SwapTime < 0.45f);
		const float SwapFrac = Combat ? Combat->SwapProgress01() : (bSwapping ? FMath::Clamp(Me->PoseInput.SwapTime / 0.40f, 0.f, 1.f) : 0.f);
		const float DrawFrac = Combat ? Combat->Draw01() : (bBow ? FMath::Clamp(Me->PoseInput.Draw, 0.f, 1.f) : 0.f);
		const bool bFullDraw = DrawFrac >= CalyxPacing::Get().FullDrawAt;
		const bool bZoomAim = Combat ? Combat->IsZoomAiming() : (bBow && Me->bAiming);
		const bool bGuarding = Combat ? Combat->IsGuarding() : false;
		const bool bSecCharging = Combat ? Combat->IsSecondaryCharging() : false;
		const float SecCharge01 = Combat ? Combat->SecondaryCharge01() : 0.f;
		const bool bOverdrive = Combat ? Combat->IsOverdriveActive() : false;
		const float OverdriveLeft = Combat ? Combat->OverdriveTimeLeft() : 0.f;
		const int32 ChargeVal = Combat ? FMath::Clamp(Combat->Charge(), 0, CalyxWeapons::MaxCharge) : 0;
		const float ChargeFrac = Combat ? Combat->Charge01() : 0.f;
		const int32 EmpowerCost = CalyxWeapons::Get(ECalAction::Slam).EmpoweredChargeCost;
		const bool bEmpowered = bSpear && ChargeVal >= EmpowerCost;
		const ECalAction ActiveAct = Combat ? Combat->Action() : ECalAction::None;
		const bool bChanneling = Combat ? Combat->IsChanneling() : false;
		const float ActProgress01 = Combat ? Combat->ActionProgress01() : 0.f;
		const float ActRemSec = Combat ? FMath::Max(0.f, Combat->ActionDuration() - Combat->ActionAge()) : 0.f;
		const int32 ComboStep = Combat ? Combat->ComboIndex() : 0;
		const float DomeLeft = Combat ? Combat->DomeTimeLeft() : 0.f;
		const float ShieldLeft = Combat ? Combat->ShieldTimeLeft() : 0.f;
		const bool bCircleActive = Support && Support->HasActiveCircle();
		const float CircleLeft = bCircleActive ? Support->CircleRemaining() : 0.f;
		const bool bBeamConnected = Support && Support->IsBeamConnected();

		const float Vis = FMath::Lerp(0.74f, 1.00f, ActiveAlpha);
		const bool bShowResourceBar =
			(bSpear && ((ActiveAlpha > 0.12f) || (ChargeVal > 0) || bGuarding || (DomeLeft > 0.05f) || (ShieldLeft > 0.05f)))
			|| (bBow && ((ActiveAlpha > 0.12f) || (DrawFrac > 0.02f) || bZoomAim))
			|| (bMaul && (bSecCharging || bOverdrive || (bChanneling && ActiveAct == ECalAction::Whirlwind)))
			|| (bPulse && (bSecCharging || (bChanneling && ActiveAct == ECalAction::Beam)))
			|| (bMender && ((bChanneling && ActiveAct == ECalAction::HealBeam) || bCircleActive));

		const float TileSize = 44.f * S;
		const float TileGap = 4.5f * S;
		const float SkillsW = TileSize * 4.f + TileGap * 3.f;
		const float CrestW = 144.f * S;
		const float DividerGap = 7.f * S;
		const float Pad = 6.f * S;
		const float ResourceH = bShowResourceBar ? (16.f * S) : 0.f;
		const float ResourceGap = bShowResourceBar ? (5.f * S) : 0.f;

		const float PanelW = Pad + SkillsW + DividerGap + CrestW + Pad;
		const float PanelH = Pad + ResourceH + ResourceGap + TileSize + Pad;
		const float X = RightAnchorX - PanelW;
		const float Y = BottomAnchorY - PanelH;

		FLinearColor ActiveAccent = P.Amber;
		if (bSpear)
		{
			ActiveAccent = bGuarding ? P.TealBright : (bEmpowered ? P.AmberBright : P.Amber);
		}
		else if (bBow)
		{
			ActiveAccent = bFullDraw ? P.TealBright : (bZoomAim ? P.AmberBright : P.Amber);
		}
		else if (bMaul)
		{
			ActiveAccent = bOverdrive ? P.TealBright : (bSecCharging && SecCharge01 >= 0.96f ? P.AmberBright : P.Amber);
		}
		else if (bPulse)
		{
			ActiveAccent = (bChanneling && ActiveAct == ECalAction::Beam) ? P.TealBright : (bSecCharging ? P.EmberBright : P.Frost);
		}
		else if (bMender)
		{
			ActiveAccent = (bBeamConnected || bCircleActive || ActiveAct == ECalAction::HealBeam) ? P.TealBright : P.Teal;
		}

		// Unified restrained bottom-right slate-pine housing
		const bool bAccentBorder = bSwapping || bGuarding || bOverdrive || bSecCharging || bChanneling;
		B.AddChamferPanel(X, Y, PanelW, PanelH, 6.f * S, 8.f * S, 3.f * S, 8.f * S,
			WithAlpha(P.ScrimSoft, Vis * 0.90f), WithAlpha(P.ScrimDark, Vis * 0.94f),
			WithAlpha(bSwapping ? P.AmberBright : (bAccentBorder ? ActiveAccent : P.Hairline), Vis * (bAccentBorder ? 0.78f : 0.85f)),
			FMath::Max(1.f, 1.05f * S));
		B.AddRect(X + PanelW - 34.f * S, Y, 24.f * S, FMath::Max(1.5f, 1.8f * S), WithAlpha(ActiveAccent, Vis));

		const float SkillsX = X + Pad;
		const float RowY = Y + Pad + ResourceH + ResourceGap;

		// Top weapon-specific resource / charge / channel / buff strip
		FString ResLeftLabel;
		FString ResRightLabel;
		FLinearColor ResTextCol = P.IvorySoft;
		if (bShowResourceBar)
		{
			const float ResY = Y + Pad;
			const float ResW = PanelW - Pad * 2.f;
			const float BarH = 4.6f * S;
			const float BarY = ResY + (ResourceH - BarH) * 0.5f;

			if (bSpear)
			{
				const float LabelSlotW = 54.f * S;
				const float NumSlotW = 30.f * S;
				const float BarX = SkillsX + LabelSlotW;
				const float BarW = FMath::Max(48.f * S, ResW - LabelSlotW - NumSlotW);

				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Vis));
				if (ChargeFrac > 0.004f)
				{
					B.AddRectGradH(BarX, BarY, BarW * ChargeFrac, BarH,
						WithAlpha(bEmpowered ? P.Copper : SRGB(124, 92, 52), Vis),
						WithAlpha(bEmpowered ? P.AmberBright : P.Amber, Vis));
				}
				const float NotchX = BarX + BarW * (static_cast<float>(EmpowerCost) / static_cast<float>(CalyxWeapons::MaxCharge));
				B.AddRect(NotchX, BarY - 1.2f * S, FMath::Max(1.2f, 1.4f * S), BarH + 2.4f * S,
					WithAlpha(bEmpowered ? P.Ivory : P.AmberBright, Vis * 0.90f));
			}
			else if (bBow)
			{
				const float LabelSlotW = 58.f * S;
				const float RightSlotW = 46.f * S;
				const float BarX = SkillsX + LabelSlotW;
				const float BarW = FMath::Max(48.f * S, ResW - LabelSlotW - RightSlotW);
				const float Fill = (DrawFrac > 0.02f) ? DrawFrac : (bZoomAim ? 1.f : 0.f);

				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Vis));
				if (Fill > 0.004f)
				{
					const bool bFull = bFullDraw;
					B.AddRectGradH(BarX, BarY, BarW * Fill, BarH,
						WithAlpha(bFull ? P.Teal : P.Copper, Vis),
						WithAlpha(bFull ? P.TealBright : P.AmberBright, Vis));
				}
			}
			else
			{
				float Fill = 0.f;
				FLinearColor FillL = P.Copper;
				FLinearColor FillR = P.AmberBright;

				if (bMaul)
				{
					if (bSecCharging)
					{
						const bool bFull = SecCharge01 >= 0.96f;
						ResLeftLabel = bFull ? TEXT("FULL SMASH") : TEXT("SMASH");
						ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SecCharge01 * 100.f));
						ResTextCol = bFull ? P.TealBright : P.AmberBright;
						Fill = SecCharge01;
						FillL = bFull ? P.Teal : P.Copper;
						FillR = bFull ? P.TealBright : P.AmberBright;
					}
					else if (bChanneling && ActiveAct == ECalAction::Whirlwind)
					{
						ResLeftLabel = TEXT("WHIRLWIND");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
						ResTextCol = P.AmberBright;
						Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
						FillL = P.Copper;
						FillR = P.AmberBright;
					}
					else if (bOverdrive)
					{
						const float MaxOd = FMath::Max(0.1f, CalyxWeapons::Maul().Overdrive.DurationSec);
						ResLeftLabel = TEXT("OVERDRIVE");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), OverdriveLeft);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(OverdriveLeft / MaxOd, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
				}
				else if (bPulse)
				{
					if (bSecCharging)
					{
						const bool bFull = SecCharge01 >= 0.96f;
						ResLeftLabel = bFull ? TEXT("FULL LOB") : TEXT("PULSE LOB");
						ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SecCharge01 * 100.f));
						ResTextCol = bFull ? P.AmberBright : P.EmberBright;
						Fill = SecCharge01;
						FillL = P.EmberDeep;
						FillR = bFull ? P.AmberBright : P.EmberBright;
					}
					else if (bChanneling && ActiveAct == ECalAction::Beam)
					{
						ResLeftLabel = TEXT("OVERLOAD");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
				}
				else if (bMender)
				{
					if (bChanneling && ActiveAct == ECalAction::HealBeam)
					{
						ResLeftLabel = bBeamConnected ? TEXT("HEALING") : TEXT("HEAL BEAM");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
					else if (bCircleActive)
					{
						const float MaxCir = FMath::Max(0.1f, CalyxWeapons::Mender().Circle.DurationSec);
						ResLeftLabel = TEXT("CIRCLE");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), CircleLeft);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(CircleLeft / MaxCir, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
				}

				const float LabelSlotW = 64.f * S;
				const float RightSlotW = 38.f * S;
				const float BarX = SkillsX + LabelSlotW;
				const float BarW = FMath::Max(48.f * S, ResW - LabelSlotW - RightSlotW);
				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Vis));
				if (Fill > 0.004f)
				{
					B.AddRectGradH(BarX, BarY, BarW * Fill, BarH, WithAlpha(FillL, Vis), WithAlpha(FillR, Vis));
				}
			}
		}

		// 4 Skill Tiles (1-4)
		struct FSkillTileDraw
		{
			ECalAction Action = ECalAction::None;
			float X = 0.f;
			float CdLeft = 0.f;
			float CdFrac = 0.f;
			bool bActive = false;
			bool bEmpReady = false;
		};
		FSkillTileDraw Tiles[CalyxWeapons::SkillSlotCount];
		// The second all four share after any skill or swap. A skill's own, longer cooldown keeps its number.
		const float SharedLeft = Combat ? Combat->SharedCooldownLeft() : 0.f;
		const float SharedFrac = FMath::Clamp(SharedLeft / FMath::Max(CalyxPacing::Get().SharedCooldownSec, 0.05f), 0.f, 1.f);

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			FSkillTileDraw& T = Tiles[Slot];
			T.Action = CalyxWeapons::Skill(Weapon, Slot);
			T.X = SkillsX + Slot * (TileSize + TileGap);
			T.CdLeft = Combat ? Combat->OwnCooldownLeft(T.Action) : 0.f;
			T.CdFrac = Combat ? Combat->CooldownFractionForSlot(Slot) : 0.f;
			T.bActive = (ActiveAct != ECalAction::None && ActiveAct == T.Action)
				|| (T.Action == ECalAction::Overdrive && bOverdrive)
				|| (T.Action == ECalAction::Circle && bCircleActive)
				|| (T.Action == ECalAction::Dome && DomeLeft > 0.05f);
			T.bEmpReady = (T.Action == ECalAction::Slam && bEmpowered && T.CdLeft <= 0.05f);

			const bool bOnCd = (T.CdLeft > 0.05f);
			const bool bShared = !bOnCd && SharedLeft > 0.02f;
			const FLinearColor Accent = SkillAccentColor(T.Action);
			const FLinearColor FillL = T.bActive ? P.TealTint
				: (T.bEmpReady ? P.AmberTint : WithAlpha(P.Well, bOnCd ? 0.78f : 0.88f));
			const FLinearColor FillR = WithAlpha(P.ScrimDark, bOnCd ? 0.78f : 0.90f);
			const FLinearColor Border = T.bActive ? P.TealBright
				: (T.bEmpReady ? P.AmberBright : (bOnCd ? WithAlpha(P.Hairline, 0.55f) : WithAlpha(Accent, 0.52f)));

			B.AddChamferPanel(T.X, RowY, TileSize, TileSize, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
				WithAlpha(FillL, Vis), WithAlpha(FillR, Vis), WithAlpha(Border, Vis),
				FMath::Max(1.f, (T.bActive || T.bEmpReady ? 1.3f : 1.0f) * S));

			const float IconAlpha = bOnCd ? (0.30f * Vis) : (bShared ? 0.46f : 0.96f) * Vis;
			DrawSkillGlyph(B, T.Action, FVector2D(T.X + TileSize * 0.5f, RowY + TileSize * 0.45f),
				TileSize * 0.27f, WithAlpha(P.Ivory, IconAlpha), WithAlpha(Accent, IconAlpha));

			if (T.bEmpReady)
			{
				const float Pulse = 0.72f + 0.28f * FMath::Sin(Now * 6.5f);
				B.AddDiamond(FVector2D(T.X + TileSize - 6.5f * S, RowY + 6.5f * S), 2.5f * S, WithAlpha(P.AmberBright, Pulse * Vis));
			}

			if (bOnCd && T.CdFrac > 0.005f)
			{
				const float CurtainH = (TileSize - 2.f) * FMath::Clamp(T.CdFrac, 0.f, 1.f);
				B.AddRect(T.X + 1.f, RowY + TileSize - 1.f - CurtainH, TileSize - 2.f, CurtainH, SRGB(5, 10, 11, 0.68f * Vis));
			}
			if (SharedLeft > 0.02f)
			{
				// Ready but for the shared second: a curtain with a bright edge. On every tile a bar along the foot runs out with it.
				const float Inner = TileSize - 2.f, Edge = FMath::Max(1.5f, 1.8f * S);
				if (bShared)
				{
					const float Top = RowY + TileSize - 1.f - Inner * SharedFrac;
					B.AddRect(T.X + 1.f, Top, Inner, Inner * SharedFrac, SRGB(5, 10, 11, 0.52f * Vis));
					B.AddRect(T.X + 1.f, Top, Inner, Edge, WithAlpha(P.Ivory, 0.60f * Vis));
				}
				B.AddRect(T.X + 1.f, RowY + TileSize - 1.f - Edge, Inner * SharedFrac, Edge, WithAlpha(P.AmberBright, 0.92f * Vis));
			}
		}

		// Divider & Weapon Crest ([Q] Swap)
		const float DivX = SkillsX + SkillsW + DividerGap * 0.5f;
		B.AddRect(DivX, RowY + 4.f * S, FMath::Max(1.f, 1.0f * S), TileSize - 8.f * S, WithAlpha(P.Hairline, Vis));

		const float CrestBoxX = SkillsX + SkillsW + DividerGap;
		const float IconBoxSize = TileSize;
		const float IconBoxX = CrestBoxX + CrestW - IconBoxSize;
		B.AddChamferPanel(IconBoxX, RowY, IconBoxSize, IconBoxSize, 3.f * S, 6.f * S, 3.f * S, 6.f * S,
			WithAlpha(P.Well, Vis), WithAlpha(P.ScrimDark, Vis),
			WithAlpha(ActiveAccent, 0.50f * Vis), FMath::Max(1.f, 1.05f * S));
		if (bSwapping)
		{
			B.AddRect(IconBoxX, RowY + IconBoxSize * (1.f - SwapFrac), IconBoxSize, IconBoxSize * SwapFrac, WithAlpha(P.Amber, 0.22f * Vis));
		}

		const FVector2D IconC(IconBoxX + IconBoxSize * 0.5f, RowY + IconBoxSize * 0.5f);
		DrawWeaponGlyph(B, Weapon, IconC, IconBoxSize * 0.36f, WithAlpha(P.Ivory, Vis), WithAlpha(ActiveAccent, Vis));

		const float LabelRightX = IconBoxX - 8.f * S;
		if (bSpear && (ComboStep > 0 || ActiveAct == ECalAction::Thrust1 || ActiveAct == ECalAction::Thrust2 || ActiveAct == ECalAction::Thrust3))
		{
			const int32 LitStep = (ActiveAct == ECalAction::Thrust3) ? 3
				: (ActiveAct == ECalAction::Thrust2) ? 2
				: (ActiveAct == ECalAction::Thrust1) ? 1 : ComboStep;
			for (int32 C = 0; C < 3; ++C)
			{
				const FVector2D PipC(LabelRightX - (2 - C) * 7.5f * S - 2.f * S, RowY + 21.f * S);
				if (C < LitStep)
				{
					B.AddDiamond(PipC, 2.2f * S, WithAlpha(P.AmberBright, Vis));
				}
				else
				{
					B.AddDiamondOutline(PipC, 2.0f * S, FMath::Max(0.9f, 1.0f * S), WithAlpha(P.HairlineHi, Vis * 0.7f));
				}
			}
		}

		B.Flush(Text.Canvas);

		if (bShowResourceBar)
		{
			const float ResMidY = Y + Pad + ResourceH * 0.5f;
			const float ResRightX = X + PanelW - Pad;
			if (bSpear)
			{
				const TCHAR* ResLabel = (DomeLeft > 0.05f) ? TEXT("DOME")
					: (bGuarding ? TEXT("GUARD") : TEXT("CHARGE"));
				const FLinearColor ResCol = (DomeLeft > 0.05f || bGuarding) ? P.TealBright
					: (bEmpowered ? P.AmberBright : P.IvorySoft);
				Text.Draw(ResLabel, SkillsX, ResMidY, 8.4f * S, WithAlpha(ResCol, Vis), EWeight::Bold, 0.f, 0.5f, 0.85f * S, 0.72f);

				const FString ValText = (DomeLeft > 0.05f)
					? FString::Printf(TEXT("%.1fs"), DomeLeft)
					: FString::Printf(TEXT("%d"), ChargeVal);
				Text.Draw(ValText, ResRightX, ResMidY, 9.2f * S,
					WithAlpha(DomeLeft > 0.05f ? P.TealBright : (bEmpowered ? P.AmberBright : P.IvorySoft), Vis),
					EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.75f);
			}
			else if (bBow)
			{
				const TCHAR* BowState = bFullDraw ? (Combat && Combat->IsSteadyDraw() ? TEXT("STEADY") : TEXT("FULL DRAW"))
					: (DrawFrac > 0.04f ? TEXT("DRAW") : (bZoomAim ? TEXT("ZOOM 2\u00D7") : TEXT("FOCUS")));
				const FLinearColor BowCol = bFullDraw ? P.TealBright : (bZoomAim ? P.AmberBright : P.IvorySoft);
				Text.Draw(BowState, SkillsX, ResMidY, 8.4f * S, WithAlpha(BowCol, Vis), EWeight::Bold, 0.f, 0.5f, 0.70f * S, 0.72f);

				if (DrawFrac > 0.04f)
				{
					const FString Pct = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(DrawFrac * 100.f));
					Text.Draw(Pct, ResRightX, ResMidY, 8.8f * S, WithAlpha(BowCol, Vis), EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.72f);
				}
				else if (bZoomAim)
				{
					Text.Draw(TEXT("WEAK+"), ResRightX, ResMidY, 8.2f * S, WithAlpha(P.AmberBright, Vis), EWeight::Bold, 1.f, 0.5f, 0.5f * S, 0.72f);
				}
			}
			else if (!ResLeftLabel.IsEmpty())
			{
				Text.Draw(ResLeftLabel, SkillsX, ResMidY, 8.4f * S, WithAlpha(ResTextCol, Vis), EWeight::Bold, 0.f, 0.5f, 0.70f * S, 0.72f);
				if (!ResRightLabel.IsEmpty())
				{
					Text.Draw(ResRightLabel, ResRightX, ResMidY, 8.8f * S, WithAlpha(ResTextCol, Vis), EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.72f);
				}
			}
		}

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const FSkillTileDraw& T = Tiles[Slot];
			const bool bOnCd = (T.CdLeft > 0.05f);
			const FStringView SlotKey = Keys.Skill(Slot);
			const float KeyPt = (SlotKey.Len() > 2 ? 6.6f : 8.0f) * S;
			Text.Draw(SlotKey, T.X + 4.5f * S, RowY + 4.f * S, KeyPt,
				WithAlpha(bOnCd ? P.IvoryMuted : P.Ivory, Vis), EWeight::Bold, 0.f, 0.f, 0.f, 0.80f);

			if (bOnCd)
			{
				const FString CdStr = (T.CdLeft >= 9.95f)
					? FString::Printf(TEXT("%d"), FMath::CeilToInt(T.CdLeft))
					: FString::Printf(TEXT("%.1f"), T.CdLeft);
				Text.Draw(CdStr, T.X + TileSize * 0.5f, RowY + TileSize * 0.52f, 11.4f * S,
					WithAlpha(P.Ivory, Vis), EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.90f);
			}
			else if (ActiveAlpha > 0.20f)
			{
				Text.Draw(SkillShortName(T.Action), T.X + TileSize * 0.5f, RowY + TileSize - 6.5f * S, 7.8f * S,
					WithAlpha(T.bEmpReady ? P.AmberBright : P.IvorySoft, Vis * ActiveAlpha), EWeight::Regular, 0.5f, 0.5f, 0.15f * S, 0.78f);
			}
		}

		Text.Draw(WeaponShortUpperName(Weapon), LabelRightX, RowY + 11.5f * S, 11.8f * S,
			WithAlpha(P.Ivory, Vis), EWeight::Bold, 1.f, 0.5f, 1.05f * S, 0.82f);

		const TCHAR* AltName = WeaponShortUpperName(Stowed);
		const float AltPt = 9.0f * S;
		const FVector2D AltSz = Text.Measure(AltName, AltPt, EWeight::Regular, 0.50f * S);
		const float AltY = RowY + 32.5f * S;
		Text.Draw(AltName, LabelRightX, AltY, AltPt, WithAlpha(P.IvorySoft, Vis), EWeight::Regular, 1.f, 0.5f, 0.50f * S, 0.78f);
		const FStringView SwapKey = Keys.Get(ECalBind::Swap);
		const float SwapKeyW = MeasureKeycapWidth(Text, SwapKey, S * 0.86f);
		const float SwapKeyX = FMath::Max(DivX + 4.f * S, LabelRightX - static_cast<float>(AltSz.X) - SwapKeyW - 6.f * S);
		DrawKeycap(B, Text, SwapKey, SwapKeyX, AltY, S * 0.86f,
			P.HairlineHi, P.Ivory, Vis * 0.94f);
		return Y;
	}

	// ------------------------------------------------------------------ Real Training Automaton Target HUD

	/**
	 * World-space Training Automaton target HUD:
	 * - Clean nameplate ("AUTOMATON", HP X/500), ghost trail, Exposed/Windup/Resetting status pills,
	 *   and crown weakpoint diamond.
	 * - Respects line-of-sight occlusion (never draws markers through walls) and target focus priority.
	 * - Local damage numbers are emitted separately via ACalyxCharacter::RecentImpacts() (zero duplicates).
	 */
	static void DrawTrainingAutomatonOverlay(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me,
		const ACalyxTrainingDummy* Dummy, const FDummyTrack& Track,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float S, float Now,
		bool bPrimaryFocus, bool bUnderReticle, bool bOnWeakpoint, bool bOtherTargetFocused)
	{
		if (!Dummy)
		{
			return;
		}

		const FPalette& P = Colors();
		const int32 CurHp = FMath::Max(0, Dummy->GetHp());
		const int32 MaxHp = FMath::Max(1, Dummy->GetMaxHp());
		const bool bDown = Dummy->IsDown();
		const bool bWindingUp = !bDown && Dummy->IsWindingUp();
		const bool bEngaged = !bDown && Dummy->IsEngaged();
		const bool bExposed = !bDown && Dummy->IsExposed();
		const bool bQuietHeal = !bDown && Dummy->IsQuietHealing();
		const float Windup01 = bWindingUp ? FMath::Clamp(Dummy->Charge01(), 0.f, 1.f) : 0.f;
		const float WindupLeft = bWindingUp ? Dummy->RemainingWindupSec() : 0.f;
		const float ExposedLeft = bExposed ? Dummy->RemainingExposedSec() : 0.f;
		const float RespawnLeft = bDown ? Dummy->RemainingRespawnSec() : 0.f;

		const FVector BodyW = Dummy->GetBodyWorldLocation();
		const FVector CrownW = Dummy->GetCrownWorldLocation();
		const float PlayerDist = static_cast<float>(FVector::Dist(PlayerLoc, BodyW));
		const bool bRecentlyHit = (Now - Track.LastSeenHitTime) <= 5.5f;
		const bool bDamaged = (!bDown && CurHp < MaxHp);
		const bool bCombatRelevant = bUnderReticle || bEngaged || bWindingUp || bExposed || bDown || bDamaged || bRecentlyHit || PlayerDist < 950.f;
		const float DistAlpha = 1.f - FMath::SmoothStep(2800.f, 3800.f, PlayerDist);

		if (!bCombatRelevant || DistAlpha <= 0.02f)
		{
			return;
		}

		if (IsTargetOccluded(World, PC, Me, Dummy, CamLoc, CrownW, BodyW))
		{
			return;
		}

		// 1) Crown weakpoint diamond marker (alive, unobstructed, combat-relevant)
		if (!bDown)
		{
			const FProjPoint CrownPr = ProjectSafe(Hud, CamLoc, CamFwd, CrownW, ViewW, ViewH, 24.f * S);
			if (CrownPr.bValid && CrownPr.Dist < 3200.f)
			{
				const float PriorityScale = (bOtherTargetFocused && !bPrimaryFocus && !bUnderReticle) ? 0.55f : 1.0f;
				const float CrownFade = DistAlpha * (1.f - FMath::SmoothStep(2200.f, 3200.f, CrownPr.Dist)) * PriorityScale;
				const float DistScale = FMath::Clamp(900.f / FMath::Max(CrownPr.Dist, 300.f), 0.78f, 1.22f);
				const float R = (bOnWeakpoint ? 7.6f : (bPrimaryFocus ? 8.2f : 6.6f)) * S * DistScale;
				const FLinearColor CrownCol = bWindingUp
					? FMath::Lerp(P.AmberBright, P.EmberBright, Windup01)
					: (bExposed ? P.Frost : (bOnWeakpoint ? P.AmberBright : WithAlpha(P.Amber, 0.86f)));

				B.AddBackedDiamondOutline(CrownPr.Pos, R, FMath::Max(1.1f, 1.3f * S), WithAlpha(CrownCol, CrownFade), SRGB(4, 9, 10, 0.76f * CrownFade));
				B.AddDiamond(CrownPr.Pos, 1.8f * S, WithAlpha(bOnWeakpoint ? P.Ivory : CrownCol, CrownFade));

				if (bWindingUp && Windup01 > 0.08f)
				{
					const float PulseR = R + (3.f + (1.f - Windup01) * 7.5f) * S;
					B.AddDiamondOutline(CrownPr.Pos, PulseR, FMath::Max(1.1f, 1.25f * S), WithAlpha(P.EmberBright, Windup01 * CrownFade * 0.85f));
				}
			}
		}

		// 2) Floating target nameplate + status pill
		float PlateAlpha = DistAlpha;
		if (bOtherTargetFocused && !bPrimaryFocus && !bEngaged && !bWindingUp && !bRecentlyHit)
		{
			PlateAlpha *= 0.35f;
		}
		if (PlateAlpha <= 0.03f)
		{
			return;
		}

		const FProjPoint TopPr = ProjectSafe(Hud, CamLoc, CamFwd, CrownW + FVector(0.f, 0.f, 44.f), ViewW, ViewH, 42.f * S);
		if (!TopPr.bValid)
		{
			return;
		}

		const float BW = (bPrimaryFocus ? 148.f : 128.f) * S;
		const float BH = 5.5f * S;
		const float SafeX = BW * 0.5f + 22.f * S;
		const float PX = FMath::Clamp(static_cast<float>(TopPr.Pos.X), SafeX, ViewW - SafeX);
		const float PY = FMath::Clamp(static_cast<float>(TopPr.Pos.Y), 84.f * S, ViewH - 126.f * S);
		const float LeftX = PX - BW * 0.5f;

		const float HpFrac = FMath::Clamp(Track.ShownHp / static_cast<float>(MaxHp), 0.f, 1.f);
		const float GhostFrac = FMath::Clamp(Track.GhostHp / static_cast<float>(MaxHp), HpFrac, 1.f);
		const FVector PlayerFeet = PlayerLoc - FVector(0.f, 0.f, 92.f);
		const bool bInPulseDanger = bWindingUp && FTrainingDummyCore::IsPointInPulseCylinder(Dummy->GetActorLocation(), PlayerFeet);

		FString PillText;
		FLinearColor PillAccent = P.Amber;
		if (bWindingUp)
		{
			PillText = bInPulseDanger
				? FString::Printf(TEXT("PULSE \u00B7 DODGE / GUARD  %.1fs"), WindupLeft)
				: FString::Printf(TEXT("SHOCK PULSE  %.1fs"), WindupLeft);
			PillAccent = P.EmberBright;
		}
		else if (bExposed)
		{
			PillText = FString::Printf(TEXT("EXPOSED +50%%  %.1fs"), ExposedLeft);
			PillAccent = P.Frost;
		}
		else if (bDown)
		{
			PillText = FString::Printf(TEXT("RESETTING  %.1fs"), RespawnLeft);
			PillAccent = P.AmberBright;
		}
		else if (bQuietHeal)
		{
			PillText = TEXT("RECOVERING");
			PillAccent = P.TealBright;
		}

		const float FramePadX = 6.0f * S;
		const float LabelBandH = 15.5f * S;
		const float FramePadB = bWindingUp ? (8.0f * S) : (4.0f * S);
		const float FrameTopY = PY - LabelBandH - 2.f * S;

		const float PillY = FrameTopY - 12.f * S;
		const float PillH = 17.5f * S;
		const float PillPt = 8.4f * S;
		if (!PillText.IsEmpty())
		{
			const FVector2D PillSz = Text.Measure(PillText, PillPt, EWeight::Bold, 0.65f * S);
			const float PillW = static_cast<float>(PillSz.X) + 18.f * S;
			B.AddChamferPanel(PX - PillW * 0.5f, PillY - PillH * 0.5f, PillW, PillH, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
				WithAlpha(bInPulseDanger ? SRGB(44, 15, 13, 0.92f) : P.ScrimDark, PlateAlpha),
				WithAlpha(P.ScrimSoft, PlateAlpha),
				WithAlpha(PillAccent, PlateAlpha * 0.80f), FMath::Max(1.f, 1.05f * S));
			B.AddDiamond(FVector2D(PX - PillW * 0.5f + 6.5f * S, PillY), 2.3f * S, WithAlpha(PillAccent, PlateAlpha));
		}

		const FLinearColor FrameBorder = bWindingUp
			? FMath::Lerp(P.Amber, P.EmberBright, Windup01)
			: (bExposed ? P.Frost : (bOnWeakpoint ? P.AmberBright : P.Hairline));

		B.AddChamferPanel(LeftX - FramePadX, FrameTopY, BW + FramePadX * 2.f, LabelBandH + BH + FramePadB + 2.f * S,
			4.f * S, 4.f * S, 3.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, PlateAlpha * 0.92f), WithAlpha(P.ScrimSoft, PlateAlpha * 0.90f),
			WithAlpha(FrameBorder, PlateAlpha * (bWindingUp || bExposed ? 0.88f : 0.68f)), FMath::Max(1.f, 1.0f * S));

		B.AddRect(LeftX, PY, BW, BH, WithAlpha(P.Well, PlateAlpha * 0.95f));
		if (GhostFrac > HpFrac + 0.002f)
		{
			B.AddRect(LeftX + BW * HpFrac, PY, BW * (GhostFrac - HpFrac), BH, WithAlpha(P.Ivory, PlateAlpha * 0.72f));
		}
		if (HpFrac > 0.001f)
		{
			const FLinearColor BarL = bExposed ? SRGB(52, 146, 198) : (bWindingUp ? P.EmberDeep : P.Copper);
			const FLinearColor BarR = bExposed ? P.Frost : (bWindingUp ? P.EmberBright : P.AmberBright);
			B.AddRectGradH(LeftX, PY, BW * HpFrac, BH, WithAlpha(BarL, PlateAlpha), WithAlpha(BarR, PlateAlpha));
		}

		if (bWindingUp && Windup01 > 0.02f)
		{
			const float TY = PY + BH + 3.2f * S;
			const float TH = 2.6f * S;
			B.AddRect(LeftX, TY, BW, TH, WithAlpha(P.Well, PlateAlpha * 0.90f));
			B.AddRectGradH(PX - (BW * Windup01) * 0.5f, TY, BW * Windup01, TH,
				WithAlpha(P.Ember, PlateAlpha), WithAlpha(P.EmberBright, PlateAlpha));
		}

		B.Flush(Text.Canvas);

		if (!PillText.IsEmpty())
		{
			Text.Draw(PillText, PX + 3.5f * S, PillY, PillPt, WithAlpha(PillAccent, PlateAlpha),
				EWeight::Bold, 0.5f, 0.5f, 0.65f * S, 0.80f);
		}

		const float NameY = PY - 9.0f * S;
		Text.Draw(TEXT("AUTOMATON"), LeftX, NameY, 9.4f * S, WithAlpha(P.Ivory, PlateAlpha * 0.96f),
			EWeight::Bold, 0.f, 0.5f, 0.85f * S, 0.84f);

		const FString HpText = FString::Printf(TEXT("%d/%d"), CurHp, MaxHp);
		Text.Draw(HpText, LeftX + BW, NameY, 9.2f * S, WithAlpha(P.IvorySoft, PlateAlpha * 0.96f),
			EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.84f);
	}

	// ------------------------------------------------------------------ F1 Weapon Skill Reference Strip

	/** Draws the 4 equipped weapon skills with distinct glyphs, full names, meanings, and live cooldown/empower state inside F1. */
	static void DrawF1SkillReference(FTriBatch& B, const FTextDrawer& Text,
		const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat, const FHudKeyLabels& Keys,
		float X, float Y, float W, float FS, float Alpha)
	{
		const FPalette& P = Colors();
		const ECalyxWeapon Weapon = ResolveHeldWeapon(Me, Combat);
		const ECalyxWeapon Stowed = ResolveStowedWeapon(Me, Combat, Me ? Me->Profile.Get() : nullptr);
		const bool bSpear = (Weapon == ECalyxWeapon::Spear);
		const int32 ChargeVal = Combat ? Combat->Charge() : 0;
		const int32 EmpowerCost = CalyxWeapons::Get(ECalAction::Slam).EmpoweredChargeCost;
		const bool bEmpowered = bSpear && ChargeVal >= EmpowerCost;

		const float HeaderH = 18.f * FS;
		const float CellGapX = 10.f * FS;
		const float CellGapY = 6.f * FS;
		const float CellW = (W - CellGapX) * 0.5f;
		const float CellH = 38.f * FS;
		const float GridY = Y + HeaderH + 5.f * FS;

		struct FCellInfo
		{
			ECalAction Action = ECalAction::None;
			float CX = 0.f;
			float CY = 0.f;
			float CdLeft = 0.f;
			bool bEmp = false;
		};
		FCellInfo Cells[CalyxWeapons::SkillSlotCount];

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			FCellInfo& C = Cells[Slot];
			C.Action = CalyxWeapons::Skill(Weapon, Slot);
			C.CX = X + (Slot % 2) * (CellW + CellGapX);
			C.CY = GridY + (Slot / 2) * (CellH + CellGapY);
			C.CdLeft = Combat ? Combat->CooldownLeftForSlot(Slot) : 0.f;
			C.bEmp = (C.Action == ECalAction::Slam && bEmpowered && C.CdLeft <= 0.05f);

			const FLinearColor Accent = SkillAccentColor(C.Action);
			B.AddChamferPanel(C.CX, C.CY, CellW, CellH, 4.f * FS, 4.f * FS, 4.f * FS, 4.f * FS,
				WithAlpha(C.bEmp ? P.AmberTint : P.Well, Alpha * 0.84f),
				WithAlpha(P.ScrimDark, Alpha * 0.84f),
				WithAlpha(C.bEmp ? P.AmberBright : (C.CdLeft > 0.05f ? P.Hairline : WithAlpha(Accent, 0.55f)), Alpha),
				FMath::Max(1.f, 1.0f * FS));

			DrawSkillGlyph(B, C.Action, FVector2D(C.CX + 38.f * FS, C.CY + CellH * 0.5f), 11.f * FS,
				WithAlpha(P.Ivory, Alpha * (C.CdLeft > 0.05f ? 0.45f : 0.96f)),
				WithAlpha(Accent, Alpha * (C.CdLeft > 0.05f ? 0.45f : 0.96f)));
		}

		B.Flush(Text.Canvas);

		const FCalWeaponInfo& WInfo = CalyxWeapons::WeaponInfo(Weapon);
		const FString KitHeading = FString::Printf(TEXT("%s  \u00B7  %s"), WInfo.Name, WInfo.Role);
		const FStringView SwapKey = Keys.Get(ECalBind::Swap);
		const FString SwapPrompt = FString::Printf(TEXT("Press %.*s for %s"),
			SwapKey.Len(), SwapKey.GetData(), CalyxRoster::Label(Stowed));
		Text.Draw(KitHeading, X, Y + HeaderH * 0.5f, 9.0f * FS, WithAlpha(P.AmberBright, Alpha), EWeight::Bold, 0.f, 0.5f, 0.8f * FS, 0.72f);
		Text.Draw(SwapPrompt, X + W, Y + HeaderH * 0.5f, 8.6f * FS, WithAlpha(P.IvoryMuted, Alpha), EWeight::Regular, 1.f, 0.5f, 0.2f * FS, 0.68f);

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const FCellInfo& C = Cells[Slot];
			const FCalMove& Move = CalyxWeapons::Get(C.Action);
			const float MidY = C.CY + CellH * 0.5f;

			DrawKeycap(B, Text, Keys.Skill(Slot), C.CX + 6.f * FS, MidY, FS * 0.82f,
				WithAlpha(SkillAccentColor(C.Action), Alpha * 0.80f), P.Ivory, Alpha);

			const float TextX = C.CX + 56.f * FS;
			Text.Draw(Move.Name, TextX, C.CY + 12.f * FS, 9.4f * FS, WithAlpha(P.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f, 0.25f * FS, 0.75f);
			Text.Draw(SkillShortMeaning(C.Action), TextX, C.CY + 26.5f * FS, 8.3f * FS, WithAlpha(P.IvoryMuted, Alpha * 0.96f), EWeight::Regular, 0.f, 0.5f, 0.1f * FS, 0.70f);

			const FString AvailStr = (C.CdLeft > 0.05f)
				? FString::Printf(TEXT("%.1fs / %.0fs"), C.CdLeft, Move.CooldownSec)
				: (C.bEmp ? TEXT("Empowered") : FString::Printf(TEXT("Ready \u00B7 %.0fs"), Move.CooldownSec));
			const FLinearColor AvailCol = (C.CdLeft > 0.05f) ? P.IvoryMuted : (C.bEmp ? P.AmberBright : P.TealBright);
			Text.Draw(AvailStr, C.CX + CellW - 7.f * FS, C.CY + 12.f * FS, 8.2f * FS, WithAlpha(AvailCol, Alpha), EWeight::Bold, 1.f, 0.5f, 0.2f * FS, 0.72f);
		}
	}

	// ------------------------------------------------------------------ Part 4: Shared Screen-Rect Anti-Overlap, Elemental Chips & Reach Machines (Fanear / Sower)

	struct FHudScreenRect
	{
		float MinX = 0.f;
		float MinY = 0.f;
		float MaxX = 0.f;
		float MaxY = 0.f;

		bool Overlaps(const FHudScreenRect& Other) const
		{
			return MinX < Other.MaxX && MaxX > Other.MinX && MinY < Other.MaxY && MaxY > Other.MinY;
		}
	};

	/** Clips a world-space line segment against the camera near plane so projections never invert or explode behind the lens. */
	static bool ClipWorldSegmentToNearPlane(const FVector& CamLoc, const FVector& CamFwd, FVector& InOutA, FVector& InOutB, float NearDist = 32.f)
	{
		const float DA = static_cast<float>(FVector::DotProduct(InOutA - CamLoc, CamFwd)) - NearDist;
		const float DB = static_cast<float>(FVector::DotProduct(InOutB - CamLoc, CamFwd)) - NearDist;
		if (DA <= 0.f && DB <= 0.f)
		{
			return false;
		}
		if (DA < 0.f)
		{
			const float T = DA / (DA - DB);
			InOutA = FMath::Lerp(InOutA, InOutB, T);
		}
		else if (DB < 0.f)
		{
			const float T = DB / (DB - DA);
			InOutB = FMath::Lerp(InOutB, InOutA, T);
		}
		return true;
	}

	/** Compact glyph for elemental, mark, and threat chips (0=Fuse, 1=Shock, 2=Frost/Brittle, 3=Burn, 4=Exposed, 5=Corrupt, 6=Mark, 7=Aggro/Threat). */
	static void DrawStatusIconGlyph(FTriBatch& B, int32 IconKind, const FVector2D& C, float R, const FLinearColor& Col)
	{
		const float Thick = FMath::Max(1.0f, R * 0.24f);
		switch (IconKind)
		{
		case 0: // Fuel Fuse spark star
			B.AddDiamond(C, R * 0.62f, Col);
			B.AddStroke(C + FVector2D(-R, 0.0), C + FVector2D(R, 0.0), Thick, Col);
			B.AddStroke(C + FVector2D(0.0, -R), C + FVector2D(0.0, R), Thick, Col);
			break;
		case 1: // Shock bolt zig-zag
		{
			const FVector2D Bolt[4] = {
				C + FVector2D( R * 0.28f, -R * 0.92f),
				C + FVector2D(-R * 0.34f,  R * 0.02f),
				C + FVector2D( R * 0.34f, -R * 0.02f),
				C + FVector2D(-R * 0.28f,  R * 0.92f)
			};
			B.AddPolyline(Bolt, 4, false, Thick * 1.15f, Col);
			break;
		}
		case 2: // Frost crystal
			for (int32 I = 0; I < 3; ++I)
			{
				const float Ang = FMath::DegreesToRadians(I * 60.f - 90.f);
				const FVector2D D(FMath::Cos(Ang), FMath::Sin(Ang));
				B.AddStroke(C - D * (R * 0.88f), C + D * (R * 0.88f), Thick * 0.9f, Col);
			}
			break;
		case 3: // Fire flame diamond
		{
			const FVector2D Flame[4] = {
				C + FVector2D( 0.0,       -R * 0.94f),
				C + FVector2D( R * 0.56f,  R * 0.16f),
				C + FVector2D( 0.0,        R * 0.82f),
				C + FVector2D(-R * 0.56f,  R * 0.16f)
			};
			B.AddConvexPoly(Flame, 4, Col);
			break;
		}
		case 5: // Corrupt fractured diamond + cross
			B.AddDiamondOutline(C, R * 0.82f, Thick, Col);
			B.AddStroke(C + FVector2D(-R * 0.42f, -R * 0.42f), C + FVector2D(R * 0.42f, R * 0.42f), Thick * 0.9f, Col);
			B.AddStroke(C + FVector2D(-R * 0.42f,  R * 0.42f), C + FVector2D(R * 0.42f, -R * 0.42f), Thick * 0.9f, Col);
			break;
		case 6: // Hunter's Mark precision target reticle
			B.AddDiamondOutline(C, R * 0.66f, Thick, Col);
			B.AddDiamond(C, R * 0.28f, Col);
			B.AddStroke(C + FVector2D(0.0, -R), C + FVector2D(0.0, -R * 0.68f), Thick * 0.9f, Col);
			B.AddStroke(C + FVector2D(0.0,  R * 0.68f), C + FVector2D(0.0, R), Thick * 0.9f, Col);
			break;
		case 7: // Threat / Aggro shield chevron
		{
			const FVector2D Crest[3] = {
				C + FVector2D( 0.0,       -R * 0.88f),
				C + FVector2D( R * 0.78f,  R * 0.62f),
				C + FVector2D(-R * 0.78f,  R * 0.62f)
			};
			B.AddConvexPoly(Crest, 3, Col);
			break;
		}
		default: // Exposed / break diamond outline
			B.AddDiamondOutline(C, R * 0.78f, Thick, Col);
			B.AddDiamond(C, R * 0.32f, Col);
			break;
		}
	}

	/**
	 * Renders a compact, restrained horizontal row of active role & elemental statuses
	 * (Fuel Fuse, Hunter's Mark, Aggro/High Threat, Shock Stun, Brittle, Exposed, Burn)
	 * and active buildup mini-meters directly above an enemy nameplate or below the boss bar.
	 * Shared by ABellowBull, AReachMachine, and AScrapHound. Returns the top Y coordinate used.
	 * With bPips, as on the name plates of the open world, there are no words or figures: one small pip for each status,
	 * always in the same order, filled as far as its time or build-up goes. The boss bar keeps its labels.
	 */
	static float DrawElementalStatusChips(FTriBatch& B, const FTextDrawer& Text,
		const FCalElements& Elem, double ServerNow, bool bExposed, float ExposedLeftSec,
		float CenterX, float BottomY, float MaxRowW, float S, float Alpha, float Now,
		bool bMarked = false, bool bHasAggro = false, float ThreatRatio01 = 0.f, bool bPips = false)
	{
		if (Alpha <= 0.03f)
		{
			return BottomY;
		}

		struct FChip
		{
			FString Label;
			FLinearColor Accent = FLinearColor::White;
			FLinearColor Fill = FLinearColor::Black;
			float Meter01 = -1.f; // >= 0 renders a subtle meter bar along the chip bottom
			int32 IconKind = 4;
			bool bUrgent = false;
			float Width = 0.f;
		};

		const FPalette& P = Colors();
		const FCalStatusTuning& StatusTune = CalyxMachines::Status();
		TArray<FChip, TInlineAllocator<8>> Chips;
		const int32 MaxChips = bPips ? 8 : 4;

		const bool bFuse = Elem.IsFuelFuseLit(ServerNow);
		const bool bShocked = Elem.IsShocked(ServerNow);
		const bool bBrittle = Elem.IsBrittle(ServerNow);
		const bool bBurning = Elem.IsBurning(ServerNow);

		if (bFuse)
		{
			const float Rem = Elem.FuelFuseRemainingSec(ServerNow);
			const float Pulse = 0.60f + 0.40f * FMath::Sin(Now * 16.f);
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = FString::Printf(TEXT("FUSE %.1fs"), Rem);
			C.Accent = FMath::Lerp(P.AmberBright, P.EmberBright, Pulse);
			C.Fill = SRGB(58, 22, 12, 0.94f);
			C.Meter01 = FMath::Clamp(Rem / FMath::Max(0.1f, StatusTune.FuelFuseSec), 0.f, 1.f);
			C.IconKind = 0;
			C.bUrgent = true;
		}
		if (bMarked && Chips.Num() < MaxChips)
		{
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = TEXT("MARK +20%");
			C.Accent = P.AmberBright;
			C.Fill = P.AmberTint;
			C.Meter01 = -1.f;
			C.IconKind = 6;
		}
		if (bHasAggro && Chips.Num() < MaxChips)
		{
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = TEXT("AGGRO");
			C.Accent = P.EmberBright;
			C.Fill = SRGB(52, 17, 13, 0.92f);
			C.Meter01 = -1.f;
			C.IconKind = 7;
			C.bUrgent = true;
		}
		else if (!bHasAggro && ThreatRatio01 >= 0.75f && Chips.Num() < MaxChips)
		{
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = FString::Printf(TEXT("THREAT %d%%"), FMath::RoundToInt(FMath::Clamp(ThreatRatio01, 0.f, 1.f) * 100.f));
			C.Accent = P.AmberBright;
			C.Fill = P.AmberTint;
			C.Meter01 = FMath::Clamp(ThreatRatio01, 0.f, 1.f);
			C.IconKind = 7;
		}
		if (bShocked && Chips.Num() < MaxChips)
		{
			const float Rem = Elem.ShockRemainingSec(ServerNow);
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = FString::Printf(TEXT("STUN %.1fs"), Rem);
			C.Accent = P.AmberBright;
			C.Fill = P.AmberTint;
			C.Meter01 = FMath::Clamp(Rem / FMath::Max(0.1f, StatusTune.ShockStunSec), 0.f, 1.f);
			C.IconKind = 1;
		}
		if (bBrittle && Chips.Num() < MaxChips)
		{
			const float Rem = Elem.FrostRemainingSec(ServerNow);
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = FString::Printf(TEXT("BRITTLE %.1fs"), Rem);
			C.Accent = P.Frost;
			C.Fill = SRGB(14, 42, 54, 0.90f);
			C.Meter01 = FMath::Clamp(Rem / FMath::Max(0.1f, StatusTune.FrostDurationSec), 0.f, 1.f);
			C.IconKind = 2;
		}
		else if (bExposed && Chips.Num() < MaxChips)
		{
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = ExposedLeftSec > 0.05f
				? FString::Printf(TEXT("EXPOSED %.1fs"), ExposedLeftSec)
				: FString(TEXT("EXPOSED"));
			C.Accent = P.Frost;
			C.Fill = SRGB(14, 42, 54, 0.88f);
			C.Meter01 = bPips && ExposedLeftSec > 0.05f ? FMath::Min(1.f, ExposedLeftSec / CalyxThreat::DefaultCleaveExposeSec) : -1.f;
			C.IconKind = 4;
		}
		if (bBurning && Chips.Num() < MaxChips)
		{
			const float Rem = Elem.FireRemainingSec(ServerNow);
			FChip& C = Chips.AddDefaulted_GetRef();
			C.Label = FString::Printf(TEXT("BURN %.1fs"), Rem);
			C.Accent = P.EmberBright;
			C.Fill = SRGB(50, 18, 14, 0.90f);
			C.Meter01 = FMath::Clamp(Rem / FMath::Max(0.1f, StatusTune.FireDurationSec), 0.f, 1.f);
			C.IconKind = 3;
		}

		// Show compact buildup meters only for elements not currently active (capped so row stays quiet)
		if (Chips.Num() < MaxChips && !bShocked)
		{
			const float Shock01 = Elem.ShockBuildup01(ServerNow);
			if (Shock01 > 0.04f)
			{
				FChip& C = Chips.AddDefaulted_GetRef();
				C.Label = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Shock01 * 100.f));
				C.Accent = P.Amber;
				C.Fill = P.ScrimDark;
				C.Meter01 = Shock01;
				C.IconKind = 1;
			}
		}
		if (Chips.Num() < MaxChips && !bBrittle)
		{
			const float Frost01 = Elem.FrostBuildup01(ServerNow);
			if (Frost01 > 0.04f)
			{
				FChip& C = Chips.AddDefaulted_GetRef();
				C.Label = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Frost01 * 100.f));
				C.Accent = P.Frost;
				C.Fill = P.ScrimDark;
				C.Meter01 = Frost01;
				C.IconKind = 2;
			}
		}
		if (Chips.Num() < MaxChips && !bBurning)
		{
			const float Fire01 = Elem.FireBuildup01(ServerNow);
			if (Fire01 > 0.04f)
			{
				FChip& C = Chips.AddDefaulted_GetRef();
				C.Label = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Fire01 * 100.f));
				C.Accent = P.Ember;
				C.Fill = P.ScrimDark;
				C.Meter01 = Fire01;
				C.IconKind = 3;
			}
		}

		if (Chips.Num() == 0)
		{
			return BottomY;
		}

		if (bPips)
		{
			// Fuse, Mark, threat, shock, frost, exposed, fire. The index is the icon.
			static constexpr int32 Order[] = { 0, 3, 4, 6, 5, 0, 1, 2 };
			Chips.StableSort([](const FChip& A, const FChip& C) { return Order[A.IconKind] < Order[C.IconKind]; });
			const float Side = 12.5f * S, Step = Side + 3.f * S, Top = BottomY - Side;
			float X = CenterX - (Step * Chips.Num() - 3.f * S) * 0.5f;
			for (const FChip& C : Chips)
			{
				const float Full = C.Meter01 < 0.f ? 1.f : FMath::Clamp(C.Meter01, 0.f, 1.f);
				B.AddRect(X, Top, Side, Side, WithAlpha(P.Well, Alpha * 0.94f));
				B.AddRect(X, Top + Side * (1.f - Full), Side, Side * Full, WithAlpha(C.Accent, Alpha * 0.42f));
				B.AddChamferPanel(X, Top, Side, Side, 2.f * S, 2.f * S, 2.f * S, 2.f * S, FLinearColor::Transparent, FLinearColor::Transparent,
					WithAlpha(C.Accent, Alpha * (C.bUrgent ? 0.95f : 0.6f)), FMath::Max(1.f, 0.95f * S));
				DrawStatusIconGlyph(B, C.IconKind, FVector2D(X + Side * 0.5f, Top + Side * 0.5f), 4.1f * S, WithAlpha(C.Accent, Alpha));
				X += Step;
			}
			B.Flush(Text.Canvas);
			return Top - 3.5f * S;
		}

		const float Pt = 7.9f * S;
		const float ChipH = 16.5f * S;
		const float Gap = 4.0f * S;
		const float IconSlot = 13.5f * S;
		float TotalW = 0.f;
		int32 CountToDraw = 0;

		for (int32 I = 0; I < Chips.Num(); ++I)
		{
			const FVector2D Sz = Text.Measure(Chips[I].Label, Pt, EWeight::Bold, 0.45f * S);
			Chips[I].Width = IconSlot + static_cast<float>(Sz.X) + 8.f * S;
			const float NextTotal = TotalW + (CountToDraw > 0 ? Gap : 0.f) + Chips[I].Width;
			if (CountToDraw > 0 && NextTotal > MaxRowW)
			{
				break;
			}
			TotalW = NextTotal;
			++CountToDraw;
		}

		if (CountToDraw <= 0)
		{
			return BottomY;
		}

		const float TopY = BottomY - ChipH;
		float CurX = CenterX - TotalW * 0.5f;

		for (int32 I = 0; I < CountToDraw; ++I)
		{
			const FChip& C = Chips[I];
			B.AddChamferPanel(CurX, TopY, C.Width, ChipH, 3.f * S, 3.f * S, 3.f * S, 3.f * S,
				WithAlpha(C.Fill, Alpha * 0.94f), WithAlpha(P.ScrimDark, Alpha * 0.90f),
				WithAlpha(C.Accent, Alpha * (C.bUrgent ? 0.95f : 0.72f)),
				FMath::Max(1.f, (C.bUrgent ? 1.25f : 0.95f) * S));

			DrawStatusIconGlyph(B, C.IconKind, FVector2D(CurX + 7.5f * S, TopY + ChipH * 0.46f), 3.7f * S, WithAlpha(C.Accent, Alpha));

			if (C.Meter01 >= 0.f)
			{
				const float BarW = C.Width - 4.f * S;
				const float BarH = FMath::Max(1.5f, 1.9f * S);
				const float BarX = CurX + 2.f * S;
				const float BarY = TopY + ChipH - BarH - 1.f;
				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Alpha * 0.90f));
				if (C.Meter01 > 0.01f)
				{
					B.AddRect(BarX, BarY, BarW * FMath::Clamp(C.Meter01, 0.f, 1.f), BarH, WithAlpha(C.Accent, Alpha * 0.95f));
				}
			}
			CurX += C.Width + Gap;
		}

		B.Flush(Text.Canvas);

		CurX = CenterX - TotalW * 0.5f;
		for (int32 I = 0; I < CountToDraw; ++I)
		{
			const FChip& C = Chips[I];
			Text.Draw(C.Label, CurX + IconSlot, TopY + ChipH * 0.46f, Pt,
				WithAlpha(C.bUrgent ? P.Ivory : C.Accent, Alpha),
				EWeight::Bold, 0.f, 0.5f, 0.45f * S, 0.82f);
			CurX += C.Width + Gap;
		}

		return TopY - 3.5f * S;
	}

	/** Computes whether the local player stands inside a machine's active Focused Pulse / Plow Charge / Close Lunge lane. */
	static bool IsPlayerInReachAttackLane(const AReachMachine* Machine, const FVector& PlayerLoc,
		FVector& OutFwd2D, float& OutPreviewLenCm, float& OutTrackFrac)
	{
		OutFwd2D = Machine->GetActorForwardVector().GetSafeNormal2D();
		if (OutFwd2D.IsNearlyZero())
		{
			OutFwd2D = FVector::ForwardVector;
		}

		const FCalMachine& Rules = Machine->Rules();
		const EReachMachinePhase Phase = Machine->Phase();
		const bool bPrimary = (Phase == EReachMachinePhase::Windup || Phase == EReachMachinePhase::PrimaryAttack);
		const FCalMachineAttack& Atk = bPrimary ? Rules.Primary : Rules.Secondary;
		OutTrackFrac = Atk.WindupTrackFraction;

		const bool bSowerCharge = (Machine->Kind() == ECalMachine::Sower && bPrimary);
		const bool bFanearPulse = (Machine->Kind() == ECalMachine::Fanear && bPrimary);

		OutPreviewLenCm = bFanearPulse ? FMath::Max(520.f, Atk.ReachCm * 0.78f)
			: (bSowerCharge ? 540.f : FMath::Max(280.f, Atk.ReachCm));

		const FVector MyLoc = Machine->GetActorLocation();
		const float DeltaZ = static_cast<float>(PlayerLoc.Z - MyLoc.Z);
		if (DeltaZ > 220.f || -DeltaZ > 140.f)
		{
			return false;
		}

		FVector ToPlayer(PlayerLoc.X - MyLoc.X, PlayerLoc.Y - MyLoc.Y, 0.f);
		const float Dist2D = static_cast<float>(ToPlayer.Size());
		const float LaneMaxDist = bSowerCharge ? 760.f : (Atk.ReachCm + 50.f);
		if (Dist2D > LaneMaxDist)
		{
			return false;
		}
		if (Dist2D <= Machine->BodyRadiusCm() + 45.f)
		{
			return true;
		}

		const float Along = static_cast<float>(FVector::DotProduct(ToPlayer, OutFwd2D));
		if (Along <= -20.f)
		{
			return false;
		}

		if (bSowerCharge)
		{
			const float Perp = FMath::Sqrt(FMath::Max(0.f, Dist2D * Dist2D - Along * Along));
			return Perp <= 165.f;
		}

		const float CosA = Along / FMath::Max(1.f, Dist2D);
		const float WarnHalfDeg = FMath::Min(70.f, Atk.HalfAngleDeg + 6.f);
		return CosA >= FMath::Cos(FMath::DegreesToRadians(WarnHalfDeg));
	}

	/**
	 * Restrained reticle scan readout tucked down-right of the crosshair when scanning an AReachMachine part
	 * (or aiming at its body). Shows hovered weak/breakable part name, part HP bar, or fuel ignition cue
	 * without duplicating the main enemy HP plate or blocking the sightline during Bow Zoom.
	 */
	static void DrawReticlePartScan(FTriBatch& B, const FTextDrawer& Text,
		const AReachMachine* Machine, int32 PartIndex,
		float CenterX, float CenterY, float ViewW, float ViewH, float S, float Now, bool bAiming)
	{
		if (!Machine || Machine->IsDead())
		{
			return;
		}

		const FPalette& P = Colors();
		const double ServerNow = Machine->SyncedServerTime();
		const FCalMachinePart* Part = (PartIndex >= 0)
			? CalyxMachines::FindPartByBit(Machine->Kind(), static_cast<uint8>(PartIndex))
			: nullptr;
		const bool bValidExposedPart = Part && Machine->IsPartExposed(PartIndex);

		// Keep hip-fire body hover ultra-quiet; show scan readout on any exposed part OR while actively aiming at body
		if (!bValidExposedPart && !bAiming)
		{
			return;
		}

		FString TopLabel;
		FString RightTag;
		FString SubLabel;
		FLinearColor Accent = P.AmberBright;
		bool bHasBar = false;
		float BarFrac = 0.f;

		if (bValidExposedPart)
		{
			TopLabel = FString(Part->Name).ToUpper();
			if (Part->bFuel)
			{
				const bool bFuseLit = Machine->IsFuelFuseLit();
				Accent = bFuseLit ? P.EmberBright : FMath::Lerp(P.AmberBright, P.EmberBright, 0.55f);
				RightTag = bFuseLit
					? FString::Printf(TEXT("%.1fs"), Machine->Status().FuelFuseRemainingSec(ServerNow))
					: TEXT("IGNITE");
				SubLabel = bFuseLit ? TEXT("FUEL FUSE LIT") : TEXT("FIRE ARROW TO RUPTURE");
			}
			else if (Part->bBreakable)
			{
				const int32 PHp = FMath::Max(0, Machine->PartHp(PartIndex));
				const int32 PMax = FMath::Max(1, Machine->PartMaxHp(PartIndex));
				bHasBar = true;
				BarFrac = FMath::Clamp(static_cast<float>(PHp) / static_cast<float>(PMax), 0.f, 1.f);
				RightTag = FString::Printf(TEXT("%d/%d"), PHp, PMax);
				Accent = P.AmberBright;
				SubLabel = (Machine->Kind() == ECalMachine::Sower)
					? TEXT("BREAK TO EXPOSE FUEL")
					: TEXT("BREAK TO STOP PULSE");
			}
			else
			{
				RightTag = FString::Printf(TEXT("%.1f\u00D7"), Part->CritMultiplier);
				Accent = P.AmberBright;
				SubLabel = TEXT("WEAKPOINT");
			}
		}
		else
		{
			// Aiming at armored body: show one concise tactical scan cue without duplicating HP bar
			const bool bSower = (Machine->Kind() == ECalMachine::Sower);
			if (bSower)
			{
				if (!Machine->IsPartBroken(0))
				{
					TopLabel = TEXT("PLATED HULL");
					SubLabel = TEXT("Aim at Shoulder Plow");
					Accent = P.IvorySoft;
				}
				else if (!Machine->IsFuelConsumed())
				{
					TopLabel = TEXT("FUEL EXPOSED");
					SubLabel = TEXT("Hit cartridge with Fire");
					Accent = P.EmberBright;
				}
				else
				{
					return;
				}
			}
			else
			{
				if (!Machine->IsPartBroken(0) || !Machine->IsPartBroken(1))
				{
					TopLabel = TEXT("FANEAR CHASSIS");
					SubLabel = TEXT("Weak: Fans or Sensor Eye");
					Accent = P.IvorySoft;
				}
				else
				{
					TopLabel = TEXT("FANS BROKEN");
					SubLabel = TEXT("Weak: Sensor Eye 2.0\u00D7");
					Accent = P.Amber;
				}
			}
		}

		const float TopPt = 8.8f * S;
		const float TagPt = 8.4f * S;
		const float SubPt = 7.9f * S;
		const FVector2D TopSz = Text.Measure(TopLabel, TopPt, EWeight::Bold, 0.7f * S);
		const FVector2D TagSz = Text.Measure(RightTag, TagPt, EWeight::Bold, 0.35f * S);
		const FVector2D SubSz = Text.Measure(SubLabel, SubPt, EWeight::Regular, 0.25f * S);

		const float Row1W = static_cast<float>(TopSz.X) + (RightTag.IsEmpty() ? 0.f : (10.f * S + static_cast<float>(TagSz.X)));
		const float InnerW = FMath::Max(Row1W, static_cast<float>(SubSz.X));
		const float PadX = 8.5f * S;
		const float CardW = FMath::Clamp(InnerW + PadX * 2.f + 6.f * S, 108.f * S, 210.f * S);
		const float CardH = (bHasBar ? 38.f : 31.f) * S;

		const float X = FMath::Clamp(CenterX + 34.f * S, 16.f * S, ViewW - CardW - 16.f * S);
		const float Y = FMath::Clamp(CenterY + 24.f * S, 16.f * S, ViewH - CardH - 96.f * S);

		const float Pulse = (bValidExposedPart && Part->bFuel && Machine->IsFuelFuseLit())
			? (0.65f + 0.35f * FMath::Sin(Now * 14.f)) : 1.f;

		B.AddChamferPanel(X, Y, CardW, CardH, 3.f * S, 6.f * S, 6.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, 0.88f), WithAlpha(P.ScrimSoft, 0.82f),
			WithAlpha(Accent, 0.70f * Pulse), FMath::Max(1.f, 1.0f * S));
		B.AddRect(X, Y + 4.f * S, 2.2f * S, CardH - 8.f * S, WithAlpha(Accent, Pulse));

		const float TX = X + PadX + 2.f * S;
		const float BarW = CardW - PadX * 2.f - 2.f * S;
		if (bHasBar)
		{
			const float BY = Y + 19.5f * S;
			const float BH = 3.6f * S;
			B.AddRect(TX, BY, BarW, BH, WithAlpha(P.Well, 0.94f));
			if (BarFrac > 0.005f)
			{
				B.AddRectGradH(TX, BY, BarW * BarFrac, BH, P.Copper, P.AmberBright);
			}
		}

		B.Flush(Text.Canvas);

		const float Row1Y = Y + 10.5f * S;
		Text.Draw(TopLabel, TX, Row1Y, TopPt, bValidExposedPart ? Accent : P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.7f * S, 0.82f);
		if (!RightTag.IsEmpty())
		{
			Text.Draw(RightTag, X + CardW - PadX, Row1Y, TagPt, P.Ivory, EWeight::Bold, 1.f, 0.5f, 0.35f * S, 0.82f);
		}
		Text.Draw(SubLabel, TX, Y + (bHasBar ? 30.f : 22.5f) * S, SubPt,
			WithAlpha(P.IvorySoft, 0.92f), EWeight::Regular, 0.f, 0.5f, 0.25f * S, 0.78f);
	}

	/**
	 * World-space HUD for valley Reach Machines (Fanear & Sower):
	 * - Strict LOS occlusion (never visible through hills, ruins, or walls) and distance culling.
	 * - Anti-overlap plate placement across herds/crowds.
	 * - Contextual Level + Name + HP plate, integrated breakable part & fuel pips, shared elemental
	 *   status chips (Fuse, Shock Stun, Brittle, Exposed, Burn, Buildup), world part diamonds on the
	 *   focused/engaged machine, and legible Focused Pulse / Plow Charge direction vector & lane warning.
	 */
	static void DrawReachMachineOverlay(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me,
		const AReachMachine* Machine, FMachineTrack& Track,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float S, float Now,
		bool bPrimaryFocus, bool bUnderReticle, int32 ReticlePartIdx, bool bOtherTargetFocused,
		TArray<FHudScreenRect, TInlineAllocator<16>>& PlacedPlates)
	{
		if (!Machine)
		{
			return;
		}

		const FPalette& P = Colors();
		const double ServerNow = Machine->SyncedServerTime();
		const bool bDead = Machine->IsDead() || Machine->Hp() <= 0;
		const int32 CurHp = FMath::Max(0, Machine->Hp());
		const int32 MaxHp = FMath::Max(1, Machine->MaxHp());
		const bool bWindingUp = !bDead && Machine->IsWindingUp();
		const bool bAttacking = !bDead && Machine->IsAttacking();
		const bool bTelegraphing = bWindingUp || bAttacking;
		const bool bAlert = !bDead && Machine->IsAlert();
		const bool bEngaged = !bDead && Machine->IsEngaged();
		const bool bDamaged = !bDead && (CurHp < MaxHp || Machine->BrokenMask() != 0);
		const bool bRecentlyHit = (Now - Track.LastSeenHitTime) <= 5.5f;

		const FCalElements& Elem = Machine->Status();
		const bool bFuseLit = !bDead && Elem.IsFuelFuseLit(ServerNow);
		const bool bShocked = !bDead && Elem.IsShocked(ServerNow);
		const bool bBrittle = !bDead && Elem.IsBrittle(ServerNow);
		const bool bExposed = !bDead && Machine->IsExposed();
		const bool bMarked = !bDead && Me && Machine->MarkedFor(Me);
		const bool bHasAggro = !bDead && Me && Machine->HasAggroOn(Me);
		const float Threat01 = (!bDead && Me) ? FMath::Clamp(Machine->ThreatRatio(Me), 0.f, 1.f) : 0.f;
		const bool bHasActiveElem = bFuseLit || bShocked || bBrittle || bExposed || bMarked || bHasAggro
			|| (!bDead && Elem.IsBurning(ServerNow));

		const FVector BodyW = Machine->TargetCenter();
		const float PlayerDist = static_cast<float>(FVector::Dist(PlayerLoc, BodyW));

		// Cull distant machines cleanly; quiet patrolling machines stay hidden until close or scanned
		const float CullMaxDist = (bUnderReticle || bPrimaryFocus || bTelegraphing || bFuseLit || bMarked || bHasAggro) ? 4200.f : 3600.f;
		const float DistAlpha = 1.f - FMath::SmoothStep(CullMaxDist - 900.f, CullMaxDist, PlayerDist);
		const bool bCombatRelevant = bUnderReticle || bPrimaryFocus || bEngaged || bAlert || bDamaged
			|| bRecentlyHit || bHasActiveElem || PlayerDist < QuietPlateCm(Machine, Me, 1350.f);

		const bool bNeedDeadFadePlate = bDead && (Now - Track.DeathTime) < 1.35f;

		if ((!bDead && (!bCombatRelevant || DistAlpha <= 0.02f))
			|| (bDead && !bNeedDeadFadePlate && Track.EventPops.Num() == 0))
		{
			return;
		}

		// Strict line-of-sight occlusion against hills, rocks, ruins, and walls
		const FVector TopCheckW = BodyW + FVector(0.f, 0.f, Machine->Kind() == ECalMachine::Sower ? 68.f : 78.f);
		if (IsTargetOccluded(World, PC, Me, Machine, CamLoc, TopCheckW, BodyW))
		{
			return;
		}

		// 1) Legible Focused Pulse / Plow Charge / Close Lunge ground-plane direction cue
		FVector AttackFwd2D = FVector::ForwardVector;
		float PreviewLenCm = 420.f;
		float TrackFrac = 0.60f;
		bool bPlayerInLane = false;
		if (bTelegraphing && PlayerDist < 2600.f)
		{
			bPlayerInLane = IsPlayerInReachAttackLane(Machine, PlayerLoc, AttackFwd2D, PreviewLenCm, TrackFrac);
			const float Prog01 = bAttacking ? 1.f : FMath::Clamp(Machine->PhaseProgress01(), 0.f, 1.f);
			const bool bLocked = bAttacking || (Prog01 >= TrackFrac);
			const float LaneAlpha = DistAlpha * FMath::Clamp(0.32f + Prog01 * 0.68f, 0.f, 1.f) * (bPlayerInLane ? 0.96f : 0.66f);

			const FVector StartBase = Machine->GetActorLocation() + AttackFwd2D * (Machine->BodyRadiusCm() + 14.f) + FVector(0.f, 0.f, 24.f);
			const FVector EndBase = StartBase + AttackFwd2D * PreviewLenCm;
			FVector SegA = StartBase;
			FVector SegB = EndBase;
			if (LaneAlpha > 0.04f && ClipWorldSegmentToNearPlane(CamLoc, CamFwd, SegA, SegB, 34.f))
			{
				const FVector PA = Hud->Project(SegA, true);
				const FVector PB = Hud->Project(SegB, true);
				if (PA.Z > 0.f && PB.Z > 0.f && FMath::IsFinite(PA.X) && FMath::IsFinite(PA.Y) && FMath::IsFinite(PB.X) && FMath::IsFinite(PB.Y))
				{
					const FVector2D SA(PA.X, PA.Y);
					const FVector2D SB(PB.X, PB.Y);
					const FVector2D Span = SB - SA;
					const float SpanLen = static_cast<float>(Span.Size());
					if (SpanLen > 14.f * S)
					{
						const FVector2D Dir2D = Span / SpanLen;
						const FVector2D Perp2D(-Dir2D.Y, Dir2D.X);
						const FLinearColor LaneCol = bPlayerInLane
							? FMath::Lerp(P.AmberBright, P.EmberBright, bLocked ? 1.f : Prog01)
							: FMath::Lerp(P.Amber, P.AmberBright, bLocked ? 0.85f : Prog01 * 0.6f);
						const FLinearColor BackCol = WithAlpha(P.Shadow, LaneAlpha * 0.72f);

						// Restrained tapered centerline rail showing exact locked attack path
						B.AddBackedStroke(SA, SB, FMath::Max(1.6f, (bPlayerInLane ? 2.4f : 1.8f) * S),
							WithAlpha(LaneCol, LaneAlpha * 0.86f), BackCol);

						// Side corridor tick boundaries for Plow Charge / Focused Pulse
						const float HalfFlare = (bPlayerInLane ? 9.5f : 7.0f) * S;
						B.AddStroke(SA + Perp2D * HalfFlare, SA - Perp2D * HalfFlare, FMath::Max(1.1f, 1.3f * S), WithAlpha(LaneCol, LaneAlpha * 0.55f));

						// Animated marching directional chevrons along the path
						const float AnimPhase = FMath::Frac(Now * (bAttacking ? 3.2f : 1.8f));
						const int32 ChevCount = SpanLen > 90.f * S ? 3 : 2;
						const float ChevSize = (bPlayerInLane ? 7.8f : 6.2f) * S;
						for (int32 C = 0; C < ChevCount; ++C)
						{
							const float T = FMath::Clamp((static_cast<float>(C) + AnimPhase) / static_cast<float>(ChevCount), 0.10f, 0.94f);
							const FVector2D Tip = SA + Span * T;
							const FVector2D WingL = Tip - Dir2D * ChevSize + Perp2D * (ChevSize * 0.72f);
							const FVector2D WingR = Tip - Dir2D * ChevSize - Perp2D * (ChevSize * 0.72f);
							const float ChevAlpha = LaneAlpha * FMath::Sin(T * PI);
							B.AddBackedStroke(WingL, Tip, FMath::Max(1.5f, 1.9f * S), WithAlpha(LaneCol, ChevAlpha), WithAlpha(P.Shadow, ChevAlpha * 0.75f));
							B.AddBackedStroke(WingR, Tip, FMath::Max(1.5f, 1.9f * S), WithAlpha(LaneCol, ChevAlpha), WithAlpha(P.Shadow, ChevAlpha * 0.75f));
						}

						// Crisp arrowhead at tip
						B.AddBearingDart(SB, Dir2D, (bPlayerInLane ? 7.2f : 5.8f) * S, WithAlpha(LaneCol, LaneAlpha), BackCol);
					}
				}
			}
		}

		// 2) World-space weak/breakable part markers (ONLY for focused / scanned / engaged / fused machine to prevent crowd clutter)
		if (!bDead && (bPrimaryFocus || bUnderReticle || bFuseLit || (bEngaged && PlayerDist < 2200.f)))
		{
			const TConstArrayView<FCalMachinePart> Parts = CalyxMachines::Parts(Machine->Kind());
			const float MarkerBaseAlpha = DistAlpha * (1.f - FMath::SmoothStep(2100.f, 3000.f, PlayerDist))
				* ((bPrimaryFocus || bUnderReticle || bFuseLit) ? 1.f : 0.65f);

			if (MarkerBaseAlpha > 0.04f)
			{
				for (const FCalMachinePart& Part : Parts)
				{
					const int32 PartIdx = static_cast<int32>(Part.Bit);
					if (!Machine->IsPartExposed(PartIdx))
					{
						continue;
					}
					const FVector PartW = Machine->PartCenter(PartIdx);
					const FProjPoint PartPr = ProjectSafe(Hud, CamLoc, CamFwd, PartW, ViewW, ViewH, 24.f * S);
					if (!PartPr.bValid || PartPr.Dist > 3000.f)
					{
						continue;
					}

					const bool bHovered = bUnderReticle && (ReticlePartIdx == PartIdx);
					const float DistScale = FMath::Clamp(950.f / FMath::Max(PartPr.Dist, 340.f), 0.74f, 1.18f);
					const float R = (bHovered ? 7.8f : (Part.bFuel ? 7.6f : 6.4f)) * S * DistScale;

					FLinearColor PartCol = bHovered ? P.AmberBright : WithAlpha(P.Amber, 0.86f);
					if (Part.bFuel)
					{
						const float FuelPulse = 0.65f + 0.35f * FMath::Sin(Now * (bFuseLit ? 15.f : 5.5f));
						PartCol = FMath::Lerp(P.AmberBright, P.EmberBright, bFuseLit ? FuelPulse : 0.62f);
					}
					else if (!Part.bBreakable && !bHovered)
					{
						// Sensor Eye subtle warm-ivory diamond unless hovered
						PartCol = WithAlpha(P.AmberBright, 0.74f);
					}

					B.AddBackedDiamondOutline(PartPr.Pos, R, FMath::Max(1.1f, (bHovered ? 1.45f : 1.2f) * S),
						WithAlpha(PartCol, MarkerBaseAlpha), SRGB(4, 9, 10, 0.76f * MarkerBaseAlpha));
					B.AddDiamond(PartPr.Pos, (bHovered ? 2.1f : 1.6f) * S,
						WithAlpha(bHovered ? P.Ivory : PartCol, MarkerBaseAlpha));
					if (bMarked)
					{
						B.AddDiamondOutline(PartPr.Pos, R + 3.4f * S, FMath::Max(1.0f, 1.15f * S),
							WithAlpha(P.AmberBright, MarkerBaseAlpha * 0.78f));
					}

					if (Part.bBreakable)
					{
						const int32 PMax = Machine->PartMaxHp(PartIdx);
						const int32 PHp = Machine->PartHp(PartIdx);
						if (PMax > 0 && PHp < PMax)
						{
							const float Frac = FMath::Clamp(static_cast<float>(PHp) / static_cast<float>(PMax), 0.f, 1.f);
							B.AddArc(PartPr.Pos, R + 3.0f * S, -90.f, -90.f + 360.f * Frac, 14,
								FMath::Max(1.15f, 1.4f * S), WithAlpha(P.AmberBright, MarkerBaseAlpha * 0.92f));
						}
					}
					else if (Part.bFuel && bFuseLit)
					{
						const float FuseFrac = FMath::Clamp(
							Elem.FuelFuseRemainingSec(ServerNow) / FMath::Max(0.1f, CalyxMachines::Status().FuelFuseSec), 0.f, 1.f);
						B.AddArc(PartPr.Pos, R + 3.8f * S, -90.f, -90.f + 360.f * FuseFrac, 16,
							FMath::Max(1.4f, 1.8f * S), WithAlpha(P.EmberBright, MarkerBaseAlpha));
					}
				}
			}
		}

		// 3) Contextual Enemy Plate (LV + Name + HP + Breakable/Fuel Pips + Elemental Chips + Attack Telegraph)
		float PlateAlpha = DistAlpha;
		if (bDead)
		{
			const float DeadAge = Now - Track.DeathTime;
			PlateAlpha *= FMath::Clamp(1.f - (DeadAge - 0.30f) / 1.00f, 0.f, 1.f);
		}
		else if (bOtherTargetFocused && !bPrimaryFocus && !bUnderReticle && !bTelegraphing && !bFuseLit && !bRecentlyHit)
		{
			PlateAlpha *= bEngaged ? 0.68f : 0.45f;
		}

		if (PlateAlpha > 0.03f)
		{
			const float HeadLift = (Machine->Kind() == ECalMachine::Sower) ? 92.f : 106.f;
			const FProjPoint TopPr = ProjectSafe(Hud, CamLoc, CamFwd, BodyW + FVector(0.f, 0.f, HeadLift), ViewW, ViewH, 48.f * S);
			if (TopPr.bValid)
			{
				const bool bExpanded = bPrimaryFocus || bUnderReticle || bTelegraphing || bFuseLit;
				const float BW = (bExpanded ? 148.f : 118.f) * S;
				const float BH = 5.5f * S;
				const float FramePadX = 6.0f * S;
				const float LabelBandH = 15.5f * S;
				const bool bShowPartStrip = !bDead && (Machine->Kind() == ECalMachine::Fanear || Machine->Kind() == ECalMachine::Sower);
				const float PartStripH = bShowPartStrip ? 6.0f * S : 0.f;
				const float TelegraphBarH = bTelegraphing ? 5.8f * S : 0.f;
				const float FramePadB = 3.8f * S + PartStripH + TelegraphBarH;
				const float TotalFrameH = LabelBandH + BH + FramePadB + 2.f * S;

				const float SafeX = BW * 0.5f + 22.f * S;
				const float PX = FMath::Clamp(static_cast<float>(TopPr.Pos.X), SafeX, ViewW - SafeX);
				float PY = FMath::Clamp(static_cast<float>(TopPr.Pos.Y), 92.f * S, ViewH - 128.f * S);

				auto MakePlateRect = [&](float InY) -> FHudScreenRect
				{
					return {
						PX - BW * 0.5f - FramePadX - 3.f * S,
						InY - LabelBandH - (bTelegraphing || bHasActiveElem ? 24.f : 5.f) * S,
						PX + BW * 0.5f + FramePadX + 3.f * S,
						InY + BH + FramePadB + 4.f * S
					};
				};

				// Prevent herd overlap: primary/telegraphing machines always render; secondary herd plates nudge up or yield
				bool bBlockedByOverlap = false;
				for (int32 Try = 0; Try < 3; ++Try)
				{
					const FHudScreenRect CandidateRect = MakePlateRect(PY);
					bBlockedByOverlap = false;
					for (const FHudScreenRect& Existing : PlacedPlates)
					{
						if (CandidateRect.Overlaps(Existing))
						{
							bBlockedByOverlap = true;
							PY = Existing.MinY - (BH + FramePadB + 6.f * S);
							break;
						}
					}
					if (!bBlockedByOverlap)
					{
						break;
					}
				}

				const bool bCanDrawPlate = (!bBlockedByOverlap || bExpanded)
					&& (PY >= 64.f * S && PY <= ViewH - 110.f * S);

				if (bCanDrawPlate)
				{
					PlacedPlates.Add(MakePlateRect(PY));

					const float LeftX = PX - BW * 0.5f;
					const float FrameTopY = PY - LabelBandH - 2.f * S;
					const float HpFrac = FMath::Clamp(Track.ShownHp / static_cast<float>(MaxHp), 0.f, 1.f);
					const float GhostFrac = FMath::Clamp(Track.GhostHp / static_cast<float>(MaxHp), HpFrac, 1.f);
					const float Windup01 = bAttacking ? 1.f : FMath::Clamp(Machine->PhaseProgress01(), 0.f, 1.f);

					FLinearColor FrameBorder = P.Hairline;
					if (bFuseLit)
					{
						FrameBorder = FMath::Lerp(P.AmberBright, P.EmberBright, 0.5f + 0.5f * FMath::Sin(Now * 14.f));
					}
					else if (bTelegraphing)
					{
						FrameBorder = FMath::Lerp(P.Amber, P.EmberBright, Windup01);
					}
					else if (bShocked)
					{
						FrameBorder = P.AmberBright;
					}
					else if (bBrittle || bExposed)
					{
						FrameBorder = P.Frost;
					}
					else if (bUnderReticle && ReticlePartIdx != INDEX_NONE)
					{
						FrameBorder = P.AmberBright;
					}

					B.AddChamferPanel(LeftX - FramePadX, FrameTopY, BW + FramePadX * 2.f, TotalFrameH,
						4.f * S, 4.f * S, 3.f * S, 3.f * S,
						WithAlpha(P.ScrimDark, PlateAlpha * 0.92f), WithAlpha(P.ScrimSoft, PlateAlpha * 0.90f),
						WithAlpha(FrameBorder, PlateAlpha * (bTelegraphing || bFuseLit || bBrittle || bShocked || bMarked ? 0.90f : 0.68f)),
						FMath::Max(1.f, 1.0f * S));

					// Restrained left-edge threat rail (Ember when holding aggro, Amber proportional when >= 65%)
					if (bHasAggro)
					{
						B.AddRect(LeftX - FramePadX, FrameTopY + 3.f * S, 2.4f * S, TotalFrameH - 6.f * S,
							WithAlpha(P.EmberBright, PlateAlpha));
					}
					else if (Threat01 >= 0.65f)
					{
						const float RailH = (TotalFrameH - 6.f * S) * Threat01;
						B.AddRect(LeftX - FramePadX, FrameTopY + TotalFrameH - 3.f * S - RailH, 2.0f * S, RailH,
							WithAlpha(P.AmberBright, PlateAlpha * 0.88f));
					}

					// Main HP well, ghost damage trail, and state-tinted fill
					B.AddRect(LeftX, PY, BW, BH, WithAlpha(P.Well, PlateAlpha * 0.95f));
					if (GhostFrac > HpFrac + 0.002f)
					{
						B.AddRect(LeftX + BW * HpFrac, PY, BW * (GhostFrac - HpFrac), BH, WithAlpha(P.Ivory, PlateAlpha * 0.72f));
					}
					if (HpFrac > 0.001f)
					{
						FLinearColor BarL = P.Copper;
						FLinearColor BarR = P.AmberBright;
						if (bTelegraphing || bFuseLit)
						{
							BarL = P.EmberDeep;
							BarR = P.EmberBright;
						}
						else if (bBrittle || bExposed)
						{
							BarL = SRGB(52, 146, 198);
							BarR = P.Frost;
						}
						else if (bShocked)
						{
							BarL = P.TealDeep;
							BarR = P.TealBright;
						}
						B.AddRectGradH(LeftX, PY, BW * HpFrac, BH, WithAlpha(BarL, PlateAlpha), WithAlpha(BarR, PlateAlpha));
					}

					float CurSubY = PY + BH + 2.8f * S;

					// Integrated breakable part & fuel pips (compact; zero extra floating bars)
					if (bShowPartStrip)
					{
						const float PipH = 2.6f * S;
						const float PipGap = 4.0f * S;
						const float SegW = (BW - PipGap) * 0.5f;

						if (Machine->Kind() == ECalMachine::Fanear)
						{
							// Left Fan (bit 0) + Right Fan (bit 1)
							for (int32 Side = 0; Side < 2; ++Side)
							{
								const float SX = LeftX + Side * (SegW + PipGap);
								const bool bBroken = Machine->IsPartBroken(Side);
								B.AddRect(SX, CurSubY, SegW, PipH, WithAlpha(P.Well, PlateAlpha * 0.92f));
								if (!bBroken)
								{
									const float PFrac = Machine->PartMaxHp(Side) > 0
										? FMath::Clamp(static_cast<float>(Machine->PartHp(Side)) / static_cast<float>(Machine->PartMaxHp(Side)), 0.f, 1.f)
										: 1.f;
									const bool bHov = bUnderReticle && ReticlePartIdx == Side;
									B.AddRect(SX, CurSubY, SegW * PFrac, PipH,
										WithAlpha(bHov ? P.Ivory : P.Amber, PlateAlpha * 0.92f));
								}
							}
						}
						else
						{
							// Sower: Shoulder Plow (bit 0) + Fuel Cartridge indicator (bit 1)
							const bool bPlowBroken = Machine->IsPartBroken(0);
							B.AddRect(LeftX, CurSubY, SegW, PipH, WithAlpha(P.Well, PlateAlpha * 0.92f));
							if (!bPlowBroken)
							{
								const float PFrac = Machine->PartMaxHp(0) > 0
									? FMath::Clamp(static_cast<float>(Machine->PartHp(0)) / static_cast<float>(Machine->PartMaxHp(0)), 0.f, 1.f)
									: 1.f;
								const bool bHov = bUnderReticle && ReticlePartIdx == 0;
								B.AddRect(LeftX, CurSubY, SegW * PFrac, PipH, WithAlpha(bHov ? P.Ivory : P.Amber, PlateAlpha * 0.92f));
							}

							const float FuelX = LeftX + SegW + PipGap;
							B.AddRect(FuelX, CurSubY, SegW, PipH, WithAlpha(P.Well, PlateAlpha * 0.92f));
							if (bPlowBroken && !Machine->IsFuelConsumed())
							{
								const float FuelPulse = bFuseLit ? (0.55f + 0.45f * FMath::Sin(Now * 16.f)) : 0.90f;
								const float FuelFill = bFuseLit
									? FMath::Clamp(Elem.FuelFuseRemainingSec(ServerNow) / FMath::Max(0.1f, CalyxMachines::Status().FuelFuseSec), 0.f, 1.f)
									: 1.f;
								B.AddRect(FuelX, CurSubY, SegW * FuelFill, PipH,
									WithAlpha(bFuseLit ? P.EmberBright : P.Ember, PlateAlpha * FuelPulse));
							}
							else if (!bPlowBroken)
							{
								// Covered fuel cartridge: faint copper hatch
								B.AddRect(FuelX, CurSubY, SegW * 0.32f, PipH, WithAlpha(P.HairlineHi, PlateAlpha * 0.50f));
							}
						}
						CurSubY += PartStripH;
					}

					// Windup / attack progress strip
					if (bTelegraphing)
					{
						const float TH = 2.8f * S;
						B.AddRect(LeftX, CurSubY, BW, TH, WithAlpha(P.Well, PlateAlpha * 0.92f));
						const float FillW = BW * FMath::Clamp(Windup01, 0.f, 1.f);
						B.AddRectGradH(PX - FillW * 0.5f, CurSubY, FillW, TH,
							WithAlpha(bPlayerInLane ? P.Ember : P.Copper, PlateAlpha),
							WithAlpha(bPlayerInLane ? P.EmberBright : P.AmberBright, PlateAlpha));
					}

					B.Flush(Text.Canvas);

					// Level and name, and no other words
					const float NameY = PY - 9.0f * S;
					const float LevelW = DrawLevelTag(B, Text, Machine, Me, LeftX, NameY, 8.0f * S, S, PlateAlpha);
					const FString UpperName = BreedName(Machine->Tier(), Machine->DisplayName());
					Text.Draw(UpperName, LeftX + LevelW + 5.5f * S, NameY, 9.2f * S,
						WithAlpha(P.Ivory, PlateAlpha * 0.96f), EWeight::Bold, 0.f, 0.5f, 0.75f * S, 0.84f);

					// Elemental, Mark, and Threat status chips stacked cleanly above frame
					float AboveY = FrameTopY - 3.5f * S;
					if (!bDead)
					{
						AboveY = DrawElementalStatusChips(B, Text, Elem, ServerNow,
							bExposed, Machine->RemainingExposedSec(),
							PX, AboveY, BW + 54.f * S, S, PlateAlpha, Now,
							bMarked, bHasAggro, bExpanded ? Threat01 : 0.f, true);
					}

					// Which way the coming attack points, and warmer when the player stands in it
					if (bTelegraphing)
					{
						const FLinearColor Accent = bPlayerInLane ? P.EmberBright : P.AmberBright;
						const FVector2D At(PX, AboveY - 7.f * S);
						B.AddBearingDart(At, HorizontalBearing2D(FVector::ZeroVector, AttackFwd2D, CamFwd), (bPlayerInLane ? 7.f : 5.5f) * S,
							WithAlpha(Accent, PlateAlpha), WithAlpha(P.Shadow, PlateAlpha * 0.8f));
						B.Flush(Text.Canvas);
					}
				}
			}
		}

		// 4) Discrete part-break / fuel-rupture callouts (local damage numbers come exclusively from RecentImpacts)
		DrawDamagePopups(B, Text, Hud, CamLoc, CamFwd, ViewW, ViewH, S, Now, Track.EventPops);
	}

	/**
	 * Modest salvage gain notification ("+2 salvage   •   4 collected") fading smoothly after ~3s.
	 * Stacked cleanly above bottom-center controls (and above the [H] names whisper if active),
	 * well clear of bottom-left vitals/mantle/chat and contextual [F]/[C] prompts.
	 */
	static void DrawSalvageGainToast(FTriBatch& B, const FTextDrawer& Text,
		const UHuntPlayerComponent* HuntComp,
		float ViewW, float BottomAnchorY, float S, float Now, bool bNamesWhisperVisible)
	{
		if (!HuntComp || HuntComp->LastSalvageGain <= 0 || HuntComp->LastSalvageTime < 0.f)
		{
			return;
		}

		const float Age = Now - HuntComp->LastSalvageTime;
		if (Age < 0.f || Age > 3.2f)
		{
			return;
		}

		const float Alpha = (Age < 0.16f)
			? FMath::Clamp(Age / 0.16f, 0.f, 1.f)
			: (1.f - FMath::SmoothStep(2.35f, 3.20f, Age));
		if (Alpha <= 0.02f)
		{
			return;
		}

		const FPalette& P = Colors();
		const FString GainPart = FString::Printf(TEXT("+%d salvage"), HuntComp->LastSalvageGain);
		const FString SepPart = TEXT("   \u2022   ");
		const FString TotalPart = FString::Printf(TEXT("%d collected"), FMath::Max(0, HuntComp->Salvage));

		const float GainPt = 9.8f * S;
		const float TotalPt = 9.4f * S;
		const FVector2D GainSz = Text.Measure(GainPart, GainPt, EWeight::Bold, 0.3f * S);
		const FVector2D SepSz = Text.Measure(SepPart, TotalPt, EWeight::Regular, 0.1f * S);
		const FVector2D TotalSz = Text.Measure(TotalPart, TotalPt, EWeight::Regular, 0.25f * S);

		const float TextW = static_cast<float>(GainSz.X + SepSz.X + TotalSz.X);
		const float PillW = TextW + 30.f * S;
		const float PillH = 23.f * S;
		const float X = (ViewW - PillW) * 0.5f;
		const float StackOffset = bNamesWhisperVisible ? 58.f * S : 32.f * S;
		const float Rise = (1.f - FMath::Clamp(Age / 0.18f, 0.f, 1.f)) * 4.f * S;
		const float Y = BottomAnchorY - StackOffset - PillH + Rise;
		const float MidY = Y + PillH * 0.5f;

		B.AddChamferPanel(X, Y, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(P.ScrimDark, Alpha * 0.90f), WithAlpha(P.ScrimSoft, Alpha * 0.86f),
			WithAlpha(P.Amber, Alpha * 0.72f), FMath::Max(1.f, 1.05f * S));
		B.AddDiamond(FVector2D(X + 10.5f * S, MidY), 2.7f * S, WithAlpha(P.AmberBright, Alpha));
		B.Flush(Text.Canvas);

		float CurX = X + 19.f * S;
		Text.Draw(GainPart, CurX, MidY, GainPt, WithAlpha(P.AmberBright, Alpha), EWeight::Bold, 0.f, 0.5f, 0.3f * S, 0.80f);
		CurX += static_cast<float>(GainSz.X);
		Text.Draw(SepPart, CurX, MidY, TotalPt, WithAlpha(P.IvoryMuted, Alpha * 0.85f), EWeight::Regular, 0.f, 0.5f, 0.1f * S, 0.70f);
		CurX += static_cast<float>(SepSz.X);
		Text.Draw(TotalPart, CurX, MidY, TotalPt, WithAlpha(P.IvorySoft, Alpha), EWeight::Regular, 0.f, 0.5f, 0.25f * S, 0.76f);
	}
