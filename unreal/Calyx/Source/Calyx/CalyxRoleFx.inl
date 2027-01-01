// The maul, the pulse staff and the Mender's Staff. Included at the end of CalyxBattleFx.cpp, whose pieces, shaders and names it uses.
// Each kit has its own hue and its own shapes: the maul cuts and cracks in copper, the staff's violet breaks into its elements, the Mender's green flows.

namespace BattleFx
{
const FLinearColor Copper(1.1f, 0.6f, 0.24f), Shock(0.72f, 0.95f, 1.2f), Volt(0.46f, 0.42f, 1.4f), Hearth(1.3f, 0.64f, 0.14f), Leaf(0.42f, 1.1f, 0.4f), Balm(0.82f, 1.15f, 0.72f), Aim(1.15f, 1.02f, 0.36f);

constexpr float AllRound = 4;             // a half angle past a straight one: the slam's cracks run every way
constexpr float BasicSightCm = 3500.f;    // other players' plain blows and bolts
constexpr double Forever = 1e5;
constexpr float LetGo = 0.2f;             // how long a held tape takes to go
constexpr int32 SpinCuts = 3;             // strokes between two hits of the whirlwind, half a turn
constexpr float SpinLead = 50;            // where the maul points at the first of them: FRolePose's Spin at phase 1

/** Calls Do for every machine. */
template <typename FDo> void EachMachine(UWorld& World, FDo&& Do)
{
	for (TActorIterator<ABellowBull> It(&World); It; ++It) Do(*It);
	for (TActorIterator<AReachMachine> It(&World); It; ++It) Do(*It);
	for (TActorIterator<AScrapHound> It(&World); It; ++It) Do(*It);
}

/** Calls Do with a living machine as its own class. False if it is none. */
template <typename FDo> bool AsMachine(const AActor* Actor, FDo&& Do)
{
	if (!IsValid(Actor)) return false;
	if (const ABellowBull* Bull = Cast<ABellowBull>(Actor)) return !Bull->IsDead() && Do(*Bull);
	if (const AReachMachine* Animal = Cast<AReachMachine>(Actor)) return !Animal->IsDead() && Do(*Animal);
	if (const AScrapHound* Hound = Cast<AScrapHound>(Actor)) return !Hound->IsDead() && Do(*Hound);
	return false;
}

/** Whether this player may read a mark on the machine. Spot is its first weak part still on, Above a point clear of its back. */
bool ReadMark(const AActor* Machine, const ACalyxCharacter& Me, FVector& Above, FVector& Spot)
{
	return AsMachine(Machine, [&](const auto& M) -> bool
	{
		if (!(M.MarkRemainingSec(&Me) > 0)) return false;
		const FVector Centre = M.TargetCenter();
		const double Back = Centre.Z + M.BodyRadiusCm();
		Spot = FVector(Centre.X, Centre.Y, Back);
		for (int32 Part = 0; Part < 3; ++Part) if (M.IsPartExposed(Part)) { Spot = M.PartCenter(Part) + FVector(0, 0, 12); break; }
		Above = FVector(Spot.X, Spot.Y, FMath::Max(Spot.Z + 80, Back + 70));
		return true;
	});
}

/** Whether a Shock Tether holds the machine right now, as the server has it. */
bool ReadTether(const AActor* Machine, FVector& Body, float& Girth)
{
	return AsMachine(Machine, [&](const auto& M) -> bool
	{
		if (!(M.TetherRemaining() > 0)) return false;
		Body = M.TargetCenter();
		Girth = M.BodyRadiusCm();
		return true;
	});
}

/** A free slot for the machine, or INDEX_NONE if it has one already or all are taken. */
int32 OpenSlot(TConstArrayView<TWeakObjectPtr<const AActor>> Slots, const AActor* Machine)
{
	int32 Open = INDEX_NONE;
	for (int32 I = 0; I < Slots.Num(); ++I)
	{
		if (Slots[I].Get() == Machine) return INDEX_NONE;
		if (Open == INDEX_NONE && !Slots[I].IsValid()) Open = I;
	}
	return Open;
}

/** The server sends no radius for a lob, but its speed and its radius both grow with the charge. */
float LobRadius(const FVector& Start, const FVector& End, float Flight)
{
	const FCalPulseCharge& Rule = CalyxWeapons::Pulse().Charge;
	// It leaves 52 cm from the chest, or after 30% of a shorter way. The flight is timed from the chest.
	const double Seen = FVector::Distance(Start, End), Whole = Seen > 121.3 ? Seen + 52 : Seen / 0.7;
	const float Charged = (Whole / FMath::Max(Flight, 0.025f) - Rule.MinSpeedCmPerSec) / FMath::Max(1.f, Rule.MaxSpeedCmPerSec - Rule.MinSpeedCmPerSec);
	return FMath::Lerp(Rule.MinRadiusCm, Rule.MaxRadiusCm, FMath::Clamp(Charged, 0.f, 1.f));
}
}

// ---------------------------------------------------------------- how much may show

bool UCalyxBattleFx::IsMine() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled();
}

/** How brightly a strike shows, 0 for not at all. One's own stays clear. Everyone else's fades as more of them fight at once. */
float UCalyxBattleFx::Allow(const FVector& At, bool bBasic)
{
	const bool bMine = IsMine();
	if (!InSight(At, bBasic && !bMine ? BattleFx::BasicSightCm : BattleFx::SightCm)) return 0;
	Busy = Now + BattleFx::BusySec;
	if (bMine) return bBasic ? 0.85f : 1.f;
	int32 Crowd = 0;
	for (const TWeakObjectPtr<UCalyxBattleFx>& Fx : BattleFx::Live) Crowd += Fx.IsValid() && Fx.Get() != this && Fx->GetWorld() == GetWorld() && Fx->Busy > Now ? 1 : 0;
	if (bBasic) return Crowd < 4 ? 0.45f : Crowd < 9 ? 0.33f : 0.22f;
	return BattleFx::OtherLevel * FMath::Clamp(FMath::Sqrt(5.f / (Crowd + 1)), 0.6f, 1.f);
}

/** For what others act on, such as a healing circle. It is never left out, and several at once share the light. */
float UCalyxBattleFx::Shared(int32 Piece) const
{
	int32 Others = 0;
	for (const TWeakObjectPtr<UCalyxBattleFx>& Fx : BattleFx::Live) Others += Fx.IsValid() && Fx.Get() != this && Fx->GetWorld() == GetWorld() && Fx->Until[Piece] > Now ? 1 : 0;
	return (IsMine() ? 0.95f : 0.8f) * FMath::Max(0.5f, 1 / FMath::Sqrt(1.f + Others));
}

// ---------------------------------------------------------------- tapes that stay, strokes and blasts

bool UCalyxBattleFx::IsHeld(int32 Piece) const { return Until[Piece] > Now + BattleFx::Forever / 2; }

/** A tape that is there at once from end to end, and follows both of them until Release. Look.X.Y is its half width. */
void UCalyxBattleFx::Hold(int32 Piece, const FVector& From, const FVector& To, FLook Look)
{
	const FVector Way = To - From;
	const double Length = Way.Size(), Wide = FMath::Max(1.0, Look.X.Y / 30); // the mesh is 30 cm to a side. Its shader sets the width, this only its bounds
	if (!(Length >= 10)) { Release(Piece); return; }
	const FTransform Where(FRotationMatrix::MakeFromX(Way).ToQuat(), From, FVector(Length / 100, Wide, Wide));
	if (!IsHeld(Piece) || Sent[Piece].Kind != Look.Kind || Sent[Piece].Hue != Look.Hue)
	{
		Look.Life = BattleFx::Forever;
		Look.Fade = BattleFx::LetGo;
		Look.X = FVector4(1, Look.X.Y, Look.Fade, 1);
		Show(Piece, Where, Look);
		return;
	}
	Pieces[Piece]->SetWorldTransform(Where);
	if (FMath::Abs(Look.Level - Sent[Piece].Level) < 0.03f) return;
	Sent[Piece].Level = Look.Level;
	Pieces[Piece]->SetCustomPrimitiveDataFloat(3, Look.Level);
}

/** Its life ends now, so the shader draws it in towards its far end. */
void UCalyxBattleFx::Release(int32 Piece)
{
	if (!IsHeld(Piece)) return;
	Pieces[Piece]->SetCustomPrimitiveDataFloat(1, Now - Born[Piece]);
	Until[Piece] = Now + BattleFx::LetGo;
}

/** A ring taken down early goes as it always does, only now. */
void UCalyxBattleFx::Close(int32 Piece)
{
	if (Until[Piece] <= Now + BattleFx::DomeClose) return;
	Born[Piece] = Now + BattleFx::DomeClose - Sent[Piece].Life;
	Pieces[Piece]->SetCustomPrimitiveDataFloat(0, Born[Piece]);
	Until[Piece] = Now + BattleFx::DomeClose;
}

/** A blow's path as a row of short tapes, each starting where the one before it ends. Yaws in the world, positive to the right. */
void UCalyxBattleFx::Sweep(const FVector& Mid, float FromYaw, float ToYaw, float Radius, float Height, int32 Parts, float Sec, FLook Look)
{
	const float Turn = (ToYaw - FromYaw) / Parts, Late = Look.Late;
	auto Spot = [&](float Yaw) { return Mid + FRotator(0, Yaw, 0).Vector() * Radius + FVector(0, 0, Height); };
	Look.Kind = BattleFx::LungeTape;
	Look.Life = Sec / Parts;
	Look.Fade = 0.2f;
	for (int32 I = 0; I < Parts; ++I)
	{
		Look.Late = Late - I * Look.Life; // below 0 it has yet to start, and a tape of no length shows nothing
		ShowStreak(Spot(FromYaw + Turn * (I - 0.35f)), Spot(FromYaw + Turn * (I + 1)), Look, 1e6f, 0);
	}
}

/** The footprint of a blast, unless it went off too high above the floor to have one. */
void UCalyxBattleFx::Blast(const FVector& At, float Kind, float Radius, float Life, const FLinearColor& Hue, float Level)
{
	bool bTerrain = true;
	const double Above = At.Z - Floor(At, bTerrain);
	if (Above > 290 || Above < -80) return;
	FLook Look{ Hue, Kind, Life };
	Look.Level = Level;
	Look.X.W = BattleFx::AllRound;
	ShowGround(Free(Wave, Dome - Wave), At, 0, Radius, Look);
}

/** The floor at a point near foot height. */
FVector UCalyxBattleFx::Ground(const FVector& At) const
{
	bool bTerrain = true;
	const double Z = Floor(At, bTerrain);
	return FVector(At.X, At.Y, FMath::Abs(Z - At.Z) < 200 ? Z : At.Z);
}

// ---------------------------------------------------------------- bolts, lobs and casts

void UCalyxBattleFx::KitShot(ECalAction Action, const FVector& Start, const FVector& End, float Flight)
{
	const FCalMove& Move = CalyxWeapons::Get(Action);
	const FVector From = bTip && FVector::DistSquared(TipAt, Start) < FMath::Square(250.0) ? TipAt : Start;
	const FVector Back = (Start - End).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const bool bBolt = Action == ECalAction::PulseBolt || Action == ECalAction::MenderBolt;
	const float Level = Allow(InSight(Start, BattleFx::BasicSightCm) ? Start : End, bBolt);
	if (Level <= 0) return;
	if (Action == ECalAction::Beam)
	{
		// One pulse of a beam that PresentKits keeps whole. Long enough to bridge a pulse that never arrived.
		RayEnd = End;
		RayUntil = Now + 2.2 * CalyxWeapons::Pulse().Beam.TickIntervalSec;
		if (FVector::Distance(Start, End) < 0.95 * Move.ReachCm) ShowBurst(End, Back, BattleFx::Volt, BattleFx::ArrowBurst, 0.3f, 0.8f, false, Level * 0.7f);
		return;
	}

	FLook Look{ BattleFx::Volt, BattleFx::VolleyTape, FMath::Max(Flight, 0.02f) };
	Look.Level = Level;
	Look.Fade = 0.18f;
	float Wide = 7, Tail = 260, Radius = Move.RadiusCm;
	switch (Action)
	{
	case ECalAction::PulseBolt: break;
	case ECalAction::PulseLob: Look.Kind = BattleFx::TearTape; Wide = 12; Tail = 360; Radius = BattleFx::LobRadius(Start, End, Flight); break;
	case ECalAction::Blaze: Look.Hue = BattleFx::Flame; Look.Kind = BattleFx::FireTape; Wide = 14; Tail = 420; break;
	case ECalAction::Tether: Look.Hue = BattleFx::Shock; Look.Kind = BattleFx::LungeTape; Look.Fade = 0.35f; Wide = 13; Tail = 1e6f; break; // the rope still hangs from the staff as it bites
	case ECalAction::Nova: Look.Hue = BattleFx::Ice; Look.Kind = BattleFx::FrostTape; Look.Fade = 0.28f; Wide = 13; Tail = 1e6f; break;
	case ECalAction::MenderBolt: Look.Hue = BattleFx::Leaf; Look.Kind = BattleFx::PlainTape; Look.Level *= 1.7f; Wide = 9; Tail = 300; break;
	case ECalAction::Mark: Look.Hue = BattleFx::Aim; Look.Fade = 0.3f; Wide = 6; Tail = 1e6f; break;
	default: return;
	}
	Look.X.Y = Wide;
	ShowStreak(From, End, Look, Tail, 0);

	if (Action == ECalAction::Mark) return; // the machine carries it from here
	if (bBolt)
	{
		// A bolt that met nothing just fades, and in a crowd other players' sparks are left out.
		const float Range = Move.ReachCm > 0 ? Move.ReachCm : Action == ECalAction::PulseBolt ? CalyxRoleMoveRules::DefaultRangedBoltRangeCm : CalyxRoleMoveRules::DefaultMenderRangeCm;
		if (Level < 0.3f || FVector::Distance(Start, End) > Range - 80) return;
	}
	FLanding* Slot = Landings;
	for (FLanding& Other : Landings) if (Other.Due < Slot->Due) Slot = &Other; // an empty one is due at 0
	*Slot = FLanding{ End, Start, Now + Look.Life, Radius, Level, Action };
}

/** Everyone sees this, so Impact only adds what the one who struck should know. */
void UCalyxBattleFx::Arrive(const FLanding& Landing)
{
	const FVector Back = (Landing.From - Landing.At).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	FLinearColor Hue = BattleFx::Volt;
	switch (Landing.Action)
	{
	case ECalAction::PulseBolt: ShowBurst(Landing.At, Back, BattleFx::Volt, BattleFx::ArrowBurst, 0.32f, 0.8f, false, Landing.Level); return;
	case ECalAction::MenderBolt: ShowBurst(Landing.At, Back, BattleFx::Leaf, BattleFx::ArrowBurst, 0.35f, 0.65f, false, Landing.Level); return;
	case ECalAction::PulseLob:
		ShowBurst(Landing.At, Back, Hue, BattleFx::TearBurst, 0.55f, FMath::Clamp(Landing.Radius / 280, 0.9f, 1.4f), false, Landing.Level);
		Blast(Landing.At, BattleFx::EdgeKind, Landing.Radius, 0.65f, Hue, Landing.Level * 0.8f);
		break;
	case ECalAction::Blaze: // the burning ground comes from FireField
		Hue = BattleFx::Flame;
		ShowBurst(Landing.At, FVector::UpVector, Hue, BattleFx::FireBurst, 0.75f, 1.4f, false, Landing.Level);
		break;
	case ECalAction::Tether:
		Hue = BattleFx::Shock;
		ShowBurst(Landing.At, Back, Hue, BattleFx::SteelBurst, 0.4f, 1.1f, false, Landing.Level);
		Blast(Landing.At, BattleFx::TauntKind, Landing.Radius, 0.8f, Hue, Landing.Level * 0.8f); // its chevrons point in. KitMachines ropes whatever the server says it caught
		break;
	case ECalAction::Nova:
		Hue = BattleFx::Ice;
		ShowBurst(Landing.At, FVector::UpVector, Hue, BattleFx::FrostBurst, 0.9f, 1.5f, false, Landing.Level);
		Blast(Landing.At, BattleFx::SlamKind, Landing.Radius, 1.2f, Hue, Landing.Level * 0.9f);
		break;
	default: return;
	}
	if (Landing.Level > 0.5f) Light(Landing.At, Landing.At, 0, Hue);
}

void UCalyxBattleFx::KitHit(ECalAction Action, const FVector& At, const FVector& Normal, bool bWeak)
{
	if (!InSight(At, BattleFx::SightCm)) return;
	const bool bMaul = CalyxWeapons::WeaponFor(Action) == ECalyxWeapon::Maul;
	if (!bMaul && !bWeak) return; // Arrive has shown it
	const float Size = Action == ECalAction::MaulSmash || Action == ECalAction::Leap ? 1.25f : Action == ECalAction::Cleave ? 1.1f : Action == ECalAction::MaulSwing ? 0.9f : 0.65f;
	const ACalyxCharacter* Who = Cast<ACalyxCharacter>(GetOwner());
	const bool bSurge = bMaul && Who && Who->Combat && Who->Combat->IsOverdriveActive();
	ShowBurst(At, Normal, bSurge ? BattleFx::Shock : bMaul ? BattleFx::Copper : CalyxWeapons::WeaponFor(Action) == ECalyxWeapon::Mender ? BattleFx::Leaf : BattleFx::Volt, BattleFx::SteelBurst, 0.38f, Size, bWeak);
}

// ---------------------------------------------------------------- the maul's blows

void UCalyxBattleFx::KitBlows(const ACalyxCharacter& Who, const UCalyxCombatComponent& Combat)
{
	if (LastAction < ECalAction::MaulSwing) { bFresh = false; return; }
	const FCalMove& Move = CalyxWeapons::Get(LastAction);
	const bool bMaul = CalyxWeapons::WeaponFor(LastAction) == ECalyxWeapon::Maul;
	if (bFresh)
	{
		bFresh = false;
		Cuts = 0;
		// Plain swings take turns, out to her right and back again, as FRoleLayer does.
		bBack = LastAction == ECalAction::MaulSwing && LastBlow == LastAction && Now - LastBlowAt < 0.5 && !bBack;
		if (LastAction != ECalAction::MaulSmash) Load = 0;
	}
	LastBlow = LastAction;
	LastBlowAt = Now;
	if (!bMaul) return;

	// Overdrive shortens the whole action, its windup included.
	const float Pace = FMath::Clamp(Move.DurationSec / FMath::Max(Combat.ActionDuration(), 0.01f), 1.f, 4.f);
	const float Yaw = Who.IsLocallyControlled() ? Who.GetControlRotation().Yaw : Who.GetActorRotation().Yaw; // the server strikes along the aim
	const bool bSurge = Combat.IsActionEmpowered();
	if (LastAction == ECalAction::Whirlwind)
	{
		const FCalyxChannelSchedule Beats = CalyxCombatQuery::ComputeChannelSchedule(LastAction, Pace);
		const float Step = FMath::Max(Beats.TickIntervalSec / BattleFx::SpinCuts, 0.02f), Turn = 180.f / BattleFx::SpinCuts;
		const int32 Due = FMath::Min(FMath::FloorToInt((LastAge - Beats.FirstTickSec) / Step) + 1, Beats.MaxTicks * BattleFx::SpinCuts);
		for (; Cuts < Due; ++Cuts)
		{
			FLook Look{ bSurge ? BattleFx::Shock : BattleFx::Copper };
			Look.Late = LastAge - Beats.FirstTickSec - Cuts * Step;
			if (Look.Late > 0.12f) continue;
			Look.Level = 0.8f * Allow(Feet(), false);
			if (Look.Level <= 0) continue;
			Look.X.Y = 28;
			const float At = Who.GetActorRotation().Yaw + BattleFx::SpinLead + Cuts * Turn;
			Sweep(Feet(), At, At + Turn, Move.RadiusCm - 34, 95, 1, Step, Look); // the outer side of the stroke is where it stops hitting
		}
		return;
	}
	const float Late = LastAge - Move.WindupSec / Pace;
	if (bStruck || Late < 0) return;
	bStruck = true;
	if (Late < 0.35f) Blow(Move, Late, Yaw, bSurge); // otherwise it was over before this client saw it
}

void UCalyxBattleFx::Blow(const FCalMove& Move, float Late, float Yaw, bool bSurge)
{
	const FVector At = Feet(), Ahead = FRotator(0, Yaw, 0).Vector();
	const float Level = Allow(At, Move.Action == ECalAction::MaulSwing), Half = Move.HalfAngleDeg;
	if (Level <= 0) return;
	FLook Look{ bSurge ? BattleFx::Shock : BattleFx::Copper, BattleFx::SlamKind };
	Look.Late = Late;
	Look.Level = Level;
	switch (Move.Action)
	{
	case ECalAction::MaulSwing:
		Look.Late += 0.05f; // the blow lands in the middle of the swing
		Look.X.Y = 24;
		Sweep(At, Yaw + (bBack ? Half : -Half), Yaw + (bBack ? -Half : Half), Move.ReachCm * 0.82f, 98, 3, 0.1f, Look);
		break;
	case ECalAction::Cleave:
		Look.Life = 0.8f;
		Look.Level = Level * 0.55f;
		Look.X.W = FMath::DegreesToRadians(Half);
		ShowGround(Free(Wave, Dome - Wave), At, Yaw, Move.ReachCm, Look);
		Look.Late += 0.06f;
		Look.Level = Level;
		Look.X = FVector4(0, 30, 0, 0);
		Sweep(At, Yaw - Half, Yaw + Half, Move.ReachCm * 0.86f, 64, 4, 0.13f, Look);
		break;
	case ECalAction::MaulSmash:
	{
		const float Power = FMath::Clamp(Load, 0.f, 1.f);
		Load = 0;
		Look.Life = 0.8f + 0.4f * Power;
		Look.Level = Level * (0.6f + 0.4f * Power);
		Look.X.W = FMath::DegreesToRadians(Half);
		ShowGround(Free(Wave, Dome - Wave), At, Yaw, Move.ReachCm, Look);
		const FVector Dent = Ground(At + Ahead * 130) + FVector(0, 0, 12);
		ShowBurst(Dent, FVector::UpVector, Look.Hue, BattleFx::SteelBurst, 0.45f, 0.8f + 0.7f * Power, false, Look.Level);
		if (Power > 0.5f && Level > 0.5f) Light(Dent, Dent, 0, Look.Hue);
		break;
	}
	case ECalAction::Leap:
	{
		const float Radius = CalyxWeapons::Maul().Leap.ImpactRadiusCm;
		Blast(At, BattleFx::SlamKind, Radius > 0 ? Radius : Move.RadiusCm, 1.1f, Look.Hue, Level);
		const FVector Dent = At + FVector(0, 0, 14);
		ShowBurst(Dent, FVector::UpVector, Look.Hue, BattleFx::SteelBurst, 0.5f, 1.5f, false, Level);
		const double Carried = FVector::Dist2D(ActionFrom, At);
		if (Carried > 60 && Carried < 1000)
		{
			Look.Kind = BattleFx::LungeTape;
			Look.Life = 0.06f;
			Look.Fade = 0.28f;
			Look.Level = Level * 0.7f;
			Look.X = FVector4(0, 20, 0, 0);
			ShowStreak(ActionFrom + FVector(0, 0, 70), At + FVector(0, 0, 45), Look, 1e6f, 0);
		}
		if (Level > 0.5f) Light(Dent, Dent, 0, Look.Hue);
		break;
	}
	case ECalAction::Overdrive:
	{
		const FVector Head = bTip ? TipAt : At + FVector(0, 0, 130);
		ShowBurst(Head, FVector::UpVector, BattleFx::Shock, BattleFx::SteelBurst, 0.45f, 1.3f, false, Level);
		Blast(At, BattleFx::SlamKind, 170, 0.8f, BattleFx::Shock, Level * 0.7f);
		if (Level > 0.5f) Light(Head, Head, 0, BattleFx::Shock);
		break;
	}
	default: break;
	}
}

// ---------------------------------------------------------------- what is held: a charge, a beam

/** Light running up the weapon from the fist while it charges, and faintly all through Overdrive. */
void UCalyxBattleFx::KitGather(const ACalyxCharacter& Who, const UCalyxCombatComponent& Combat)
{
	const bool bCharging = Combat.IsSecondaryCharging(), bSurge = Combat.IsOverdriveActive();
	if (bCharging) Load = Combat.SecondaryCharge01();
	if (!bTip || !(bCharging || bSurge) || !InSight(TipAt, BattleFx::LampSightCm)) { Release(Gather); return; }
	const bool bMaul = Combat.CurrentWeapon() == ECalyxWeapon::Maul;
	FLook Look{ bSurge ? BattleFx::Shock : bMaul ? BattleFx::Copper : BattleFx::Volt, bMaul ? BattleFx::LungeTape : BattleFx::TearTape };
	Look.Level = (bCharging ? 0.25f + 0.55f * Load : 0.3f) * (IsMine() ? 1.f : BattleFx::OtherLevel);
	Look.X.Y = bMaul ? 10 : 8;
	Hold(Gather, Who.GetMesh()->GetSocketLocation(TEXT("ik_hand_r")), TipAt, Look);
}

/** The overload beam, which pierces to the wall, or the healing beam, which ends at the ally it mends. */
void UCalyxBattleFx::KitRay(float Dt, const ACalyxCharacter& Who, const UCalyxSupportComponent& Support)
{
	const FVector From = bTip ? TipAt : Who.GetActorLocation() + FVector(0, 0, 44);
	FVector Want = RayEnd;
	FLook Look{ BattleFx::Volt, BattleFx::LungeTape };
	if (LastAction == ECalAction::Beam && Now < RayUntil)
	{
		Look.Level = IsMine() ? 0.85f : 0.5f;
		Look.X.Y = CalyxWeapons::Pulse().Beam.WidthCm * 0.5f;
	}
	else if (LastAction == ECalAction::HealBeam && Support.HasActiveBeam())
	{
		const bool bMending = Support.IsBeamConnected();
		if (Support.BeamSerial() != BeamSeen)
		{
			// The server names no one. Whoever stands where its last pulse ended is the patient, and the beam keeps to them in between.
			BeamSeen = Support.BeamSerial();
			Patient = nullptr;
			double Best = FMath::Square(300.0);
			if (bMending)
				for (const TWeakObjectPtr<UCalyxBattleFx>& Fx : BattleFx::Live)
				{
					const ACalyxCharacter* Other = Fx.IsValid() && Fx->GetWorld() == GetWorld() ? Cast<ACalyxCharacter>(Fx->GetOwner()) : nullptr;
					if (!Other || Other == &Who) continue;
					const double Away = FVector::DistSquared(Other->GetActorLocation() + FVector(0, 0, 42), Support.BeamEnd());
					if (Away < Best) { Best = Away; Patient = Other; }
				}
		}
		const ACalyxCharacter* Ally = Patient.Get();
		Want = bMending && Ally ? Ally->GetActorLocation() + FVector(0, 0, 42) : Support.BeamEnd();
		// Connected, beads run along it into the ally. Otherwise it is a pale, even line.
		Look.Hue = BattleFx::Leaf;
		Look.Kind = bMending ? BattleFx::VolleyTape : BattleFx::PlainTape;
		Look.Level = (bMending ? 1.1f : 0.6f) * (IsMine() ? 1.f : 0.75f);
		Look.X.Y = bMending ? 10 : 8;
	}
	else { Release(Ray); return; }
	if (!InSight(From, BattleFx::SightCm) && !InSight(Want, BattleFx::SightCm)) { Release(Ray); return; }
	RayAt = IsHeld(Ray) ? FMath::VInterpTo(RayAt, Want, Dt, 16.f) : Want;
	Hold(Ray, From, RayAt, Look);
}

// ---------------------------------------------------------------- healing circles and burning ground

/** Stands a ring on exactly Radius for its real time, late arrivals included. Returns the beat that has just come, or INDEX_NONE. */
int32 UCalyxBattleFx::StepZone(int32 Edge, FZone& Zone, bool bOn, uint8 Serial, const FVector& At, float Radius, float Span, float Left, float BeatSec, const FLinearColor& Hue)
{
	if (!bOn || !(Left > 0) || !(Radius > 0))
	{
		if (Zone.bUp) Close(Edge);
		Zone.bUp = false;
		return INDEX_NONE;
	}
	const double End = Now + Left;
	if (!Zone.bUp || Zone.Serial != Serial || FMath::Abs(End - Zone.End) > 0.25)
	{
		if (!Zone.bUp || Zone.Serial != Serial) Zone.Beat = INDEX_NONE;
		Zone.bUp = true;
		Zone.Serial = Serial;
		Zone.End = End;
		FLook Look{ Hue, BattleFx::EdgeKind, Span };
		Look.Late = Span - Left;
		Look.Level = Shared(Edge);
		ShowGround(Edge, At, 0, Radius, Look);
	}
	const float Age = FMath::Max(0.f, Span - Left), Every = FMath::Max(BeatSec, 0.25f);
	const int32 Beat = FMath::FloorToInt(Age / Every);
	if (Beat == Zone.Beat) return INDEX_NONE;
	Zone.Beat = Beat;
	return Age - Beat * Every < 0.3f && InSight(At, BattleFx::SightCm) ? Beat : INDEX_NONE;
}

void UCalyxBattleFx::KitZones(const ACalyxCharacter& Who, const UCalyxCombatComponent& Combat, const UCalyxSupportComponent& Support)
{
	// Each heal is one low wave inside the ring, with chevrons that point in to shelter.
	const float Left = Support.CircleRemaining(), Span = Left / FMath::Max(1 - Support.CircleProgress01(), 0.02f);
	if (StepZone(CircleEdge, CircleZone, Support.HasActiveCircle(), Support.CircleSerial(), Support.CircleCenter(), Support.CircleRadiusCm(), Span, Left, CalyxWeapons::Mender().Circle.TickIntervalSec, BattleFx::Leaf) != INDEX_NONE)
	{
		FLook Look{ BattleFx::Leaf, BattleFx::TauntKind, 0.9f };
		Look.Level = 0.45f * Shared(CircleEdge);
		ShowGround(CirclePulse, Support.CircleCenter(), 0, Support.CircleRadiusCm(), Look);
	}

	// Each burn splits the ground again, and a tongue of flame stands up somewhere inside.
	const FCalyxFireField& Fire = Who.FireField;
	const double Clock = Combat.GetClockTime();
	const int32 Burn = StepZone(FireEdge, FlameZone, Fire.IsLit(Clock), Fire.Serial, Fire.Center, Fire.RadiusCm, Fire.EndTime - Fire.StartTime, Fire.EndTime - Clock, CalyxWeapons::Pulse().Blaze.PoolTickIntervalSec, BattleFx::Hearth);
	if (Burn == INDEX_NONE) return;
	FLook Look{ BattleFx::Flame, BattleFx::SlamKind, 1.25f };
	Look.Level = 0.8f * Shared(FireEdge);
	Look.X.W = BattleFx::AllRound;
	ShowGround(FireBed, Fire.Center, Burn * 97, Fire.RadiusCm, Look);
	const double Turn = (Fire.Serial * 7 + Burn) * 137.5, Out = Fire.RadiusCm * (0.3 + 0.4 * FMath::Frac((Fire.Serial + Burn) * 0.618));
	const FVector Tongue = Ground(FVector(Fire.Center) + FRotator(0, Turn, 0).Vector() * Out) + FVector(0, 0, 14);
	if (InSight(Tongue, BattleFx::BasicSightCm)) ShowBurst(Tongue, FVector::UpVector, BattleFx::Flame, BattleFx::FireBurst, 0.8f, 0.8f, false, Look.Level);
}

// ---------------------------------------------------------------- aid: purge, cleanse, shield, beacon

void UCalyxBattleFx::KitAid(const ACalyxCharacter& Who, const UCalyxSupportComponent& Support)
{
	// True once for each new number, unless it is old news to someone who has just arrived.
	auto IsNews = [](uint8& Seen, uint8 Serial, float Age)
	{
		if (Seen == Serial) return false;
		Seen = Serial;
		return Serial != 0 && Age >= 0 && Age <= CalyxSupportRules::CosmeticCueFreshnessSec;
	};
	const FVector Chest = Who.GetActorLocation() + FVector(0, 0, 30);
	const bool bNear = InSight(Chest, BattleFx::SightCm);

	// The Mender's side of it
	if (IsNews(PurgeSeen, Support.PurgeCueSerial(), Support.PurgeCueAge()) && bNear)
		Blast(Support.PurgeCueOrigin(), BattleFx::EdgeKind, Support.PurgeCueRadiusCm(), 0.85f, BattleFx::Balm, IsMine() ? 0.9f : 0.7f);
	if (IsNews(BeaconSeen, Support.BeaconCueSerial(), Support.BeaconCueAge()) && (bNear || InSight(Support.BeaconCueTarget(), BattleFx::SightCm)))
	{
		FLook Look{ BattleFx::Leaf, BattleFx::VolleyTape, 0.16f };
		Look.Fade = 0.35f;
		Look.Level = IsMine() ? 1.f : 0.8f;
		Look.X.Y = 9;
		ShowStreak(bTip ? TipAt : Chest, Support.BeaconCueTarget() + FVector(0, 0, 20), Look, 1e6f, 0);
	}

	// And the side of whoever it reached
	if (IsNews(CleanseSeen, Support.CleanseCueSerial(), Support.CleanseCueAge()) && bNear)
		ShowBurst(Chest, FVector::UpVector, BattleFx::Balm, BattleFx::FrostBurst, 0.8f, 0.8f, false, IsMine() ? 0.9f : 0.7f); // what ailed them falls off in shards
	UpdateShell(Bark, BarkShell, Support.Shield() > 0 ? Support.ShieldRemaining() : 0.f, BattleFx::Leaf, FVector(0.74, 0.74, 1.12));
	if (IsNews(AbsorbSeen, Support.ShieldAbsorbCueSerial(), Support.ShieldAbsorbCueAge()) && bNear)
	{
		ShowBurst(Chest, FVector::UpVector, BattleFx::Leaf, BattleFx::SteelBurst, 0.35f, 0.7f, false, 0.8f);
		FlashEnd = Now + 0.22;
	}
	const float Glow = Now < FlashEnd ? 2.4f : 1.f;
	if (BarkShell.bUp && Sent[Bark].Level != Glow)
	{
		Sent[Bark].Level = Glow;
		Pieces[Bark]->SetCustomPrimitiveDataFloat(3, Glow);
	}

	// Over a fallen ally, so that a rescuer finds them from across the yard. It rises, where a mark comes down.
	if (Support.HasBeacon() && Who.Hunt && Who.Hunt->IsDowned())
	{
		FLook Look{ BattleFx::Leaf, BattleFx::VolleyTape };
		Look.X.Y = 15;
		Hold(Pillar, Feet() + FVector(0, 0, 8), Feet() + FVector(0, 0, 330), Look);
	}
	else Release(Pillar);
}

// ---------------------------------------------------------------- what the machines carry: Hunter's Mark, Shock Tether

/**
 * Only on the local player's own component, so the machines are looked through once however many players there are.
 * A pointer to a weak part of up to three machines this player may read the mark on, and ropes on up to six that a tether holds, whoever cast it.
 */
void UCalyxBattleFx::KitMachines(const ACalyxCharacter& Who)
{
	FVector Above, Spot, Body;
	float Girth = 0;
	if (Now >= ScanDue)
	{
		ScanDue = Now + 0.2;
		BattleFx::EachMachine(*GetWorld(), [&](const AActor* Machine)
		{
			if (BattleFx::ReadMark(Machine, Who, Above, Spot))
			{
				const int32 Slot = BattleFx::OpenSlot(Marked, Machine);
				if (Slot != INDEX_NONE) Marked[Slot] = Machine;
			}
			if (BattleFx::ReadTether(Machine, Body, Girth) && InSight(Body, BattleFx::SightCm))
			{
				const int32 Slot = BattleFx::OpenSlot(Tied, Machine);
				if (Slot == INDEX_NONE) return;
				Tied[Slot] = Machine;
				TiedAt[Slot] = FVector(UE_BIG_NUMBER); // nowhere near, so it is pegged below
			}
		});
	}
	for (int32 I = 0; I < UE_ARRAY_COUNT(Marked); ++I)
	{
		if (!BattleFx::ReadMark(Marked[I].Get(), Who, Above, Spot)) { Marked[I] = nullptr; Release(MarkTape + I); continue; }
		FLook Look{ BattleFx::Aim, BattleFx::VolleyTape };
		Look.X.Y = 8;
		Hold(MarkTape + I, Above, Spot, Look);
	}

	int32 Count = 0;
	for (const TWeakObjectPtr<const AActor>& Machine : Tied) Count += Machine.IsValid() ? 1 : 0;
	FLook Look{ BattleFx::Shock, BattleFx::LungeTape };
	Look.Level = 0.6f * FMath::Max(0.6f, 1 / FMath::Sqrt((float)FMath::Max(1, Count)));
	Look.X.Y = 7;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Tied); ++I)
	{
		const AActor* Machine = Tied[I].Get();
		if (!BattleFx::ReadTether(Machine, Body, Girth) || !InSight(Body, BattleFx::SightCm))
		{
			Tied[I] = nullptr;
			for (int32 R = 0; R < 3; ++R) Release(Rope + I * 3 + R);
			continue;
		}
		// The pegs stay in the ground while the body strains at them. They move only if it has really gone somewhere else.
		if (FVector::DistSquared2D(Body, TiedAt[I]) > FMath::Square(200.0))
		{
			TiedAt[I] = Body;
			for (int32 R = 0; R < 3; ++R)
			{
				const FVector Peg = Body + FRotator(0, Machine->GetActorRotation().Yaw + 60 + R * 120, 0).Vector() * (Girth + 110);
				Pegs[I][R] = Ground(FVector(Peg.X, Peg.Y, Machine->GetActorLocation().Z)) + FVector(0, 0, 5);
			}
		}
		for (int32 R = 0; R < 3; ++R)
		{
			const FVector Side = (Pegs[I][R] - Body).GetSafeNormal2D();
			Hold(Rope + I * 3 + R, Pegs[I][R], Body + Side * (Girth * 0.35) + FVector(0, 0, Girth * 0.25), Look);
		}
	}
}

// ---------------------------------------------------------------- every tick

void UCalyxBattleFx::PresentKits(float Dt, const ACalyxCharacter& Who, const FVector* Tip)
{
	if (!Build() || !Who.Combat || !Who.Support) return;
	bTip = Tip && !Tip->ContainsNaN();
	if (bTip) TipAt = *Tip;
	for (FLanding& Landing : Landings)
	{
		if (Landing.Due <= 0 || Now < Landing.Due) continue;
		Landing.Due = 0;
		Arrive(Landing);
	}
	KitBlows(Who, *Who.Combat);
	KitGather(Who, *Who.Combat);
	KitRay(Dt, Who, *Who.Support);
	KitZones(Who, *Who.Combat, *Who.Support);
	KitAid(Who, *Who.Support);
	if (Who.IsLocallyControlled()) KitMachines(Who);
}
