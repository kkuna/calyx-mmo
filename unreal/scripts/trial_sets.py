"""What each film of scripts/trial_film.py shows. Seconds are the clip's own. `at` is when it starts in the scene, `from` and `to` the part of it that plays."""

# The order of every film, with its captions.
ORDER = [("combo", "Left-click combo"), ("slam", "Arc Slam"), ("guard", "Guard"), ("lunge", "Shock Lunge"), ("taunt", "Pulse Taunt"), ("dome", "Aegis Dome"),
         ("run", "Combo, running forward"), ("strafe", "Combo, moving sideways"), ("blend", "One blow from standing, and back, twice"), ("close", "Combo and Arc Slam from the side"),
         ("hound", "Against a Scrap Hound"), ("player", "The same from the player's camera")]
# from: degrees to the right of where she faces. away, high, look: cm. look is where the camera aims, above or below her middle.
# The shield is on her left arm, so its moves are seen from behind her left.
LEFT = {"from": 232, "away": 400, "high": 75, "look": -2, "fov": 52}
CAMERA = dict(wide=dict(LEFT, **{"from": 142}), close={"from": 78, "away": 340, "high": 25, "look": -2, "fov": 54}, guard=LEFT, lunge=LEFT, taunt=LEFT, dome=LEFT, hound={"from": 110, "away": 560, "high": 70, "look": -5, "fov": 56})

# Today's moves, through the real keys.
REFERENCE = dict(
    combo=dict(seconds=3.4, primary=[[0.4, 2.2]]),
    slam=dict(seconds=1.9, skill=2, skill_at=0.3),
    guard=dict(seconds=2.2, secondary=[[0.3, 1.6]]),
    lunge=dict(seconds=1.9, skill=0, skill_at=0.3),
    taunt=dict(seconds=1.7, skill=1, skill_at=0.3),
    dome=dict(seconds=1.9, skill=3, skill_at=0.3),
    run=dict(seconds=3.6, move=[1, 0], primary=[[0.6, 2.4]]),
    strafe=dict(seconds=3.6, move=[0, -1], primary=[[0.6, 2.4]]),
    blend=dict(seconds=4.0, primary=[[0.5, 0.6], [2.3, 2.4]]),
    close=dict(seconds=4.6, primary=[[0.4, 2.2]], skill=2, skill_at=3.0),
)
# What is in the game now: the same shots, then real fights. In those she guards before, between and after her blows, so that every join is in the film.
FIGHT = dict(seconds=8.0, hound=520, secondary=[[0.2, 1.1], [3.9, 4.8]], primary=[[1.2, 3.2], [5.9, 7.3]], skills=[[3.3, 2], [4.9, 0]])
BUILT = dict(REFERENCE, hound=FIGHT, player=dict(FIGHT, game_camera=True))


def chain(*parts, start=0.4, **also):
    """Clips one after another: (clip, from, to) at the speed they were recorded."""
    out, at = [], start
    for clip, a, b in parts:
        out.append(dict({"clip": clip, "at": round(at, 4), "from": a, "to": b}, **also))
        at += b - a
    return out


def candidate(title, combo, slam, one, shield):
    """The scenes every candidate shares. combo, slam and one (a single blow with its way back) are clips for chain(). shield: the scenes of its shield moves."""
    length = lambda parts: sum(b - a for _, a, b in parts)
    stand, still = dict(travel=True), length(combo) + 1.1
    twice = length(one) + 0.9
    moving = lambda way: dict(seconds=length(combo) + 1.3, move=way, slow=0.35, parts=chain(*combo, start=0.6, legs=0))  # she keeps her own legs
    return dict(title=title, scenes=dict(
        combo=dict(seconds=still, parts=chain(*combo, **stand)), slam=dict(seconds=length(slam) + 0.9, parts=chain(*slam, start=0.3, **stand)),
        run=moving([1, 0]), strafe=moving([0, -1]),
        blend=dict(seconds=2 * twice + 0.3, parts=chain(*one, **stand) + chain(*one, start=0.4 + twice, **stand)),
        close=dict(seconds=still + length(slam) + 0.6, parts=chain(*combo, **stand) + chain(*slam, start=still, **stand)), **shield))


def shielded(*parts, note=""):
    return dict(seconds=sum(b - a for _, a, b in parts) + 0.9, parts=chain(*parts, start=0.3, shield=True, travel=True), note=note)


TERRA_GUARD = (("Terra/RMB_intro", 0.3, 0.83), ("Terra/RMB_Shield_pose", 0, 0.8), ("Terra/RMB_end", 0, 1.16))
CANDIDATES = {
    "a-mega-spear": candidate(
        "A: Mega Spear pack, with shield moves borrowed from Terra and Steel",
        (("Mega/A_1H_03_Jab_Mid", 0, 0.55), ("Mega/A_1H_03_Jab_High", 0, 0.55), ("Mega/A_1H_03_Thrust_Mid", 0, 0.83)),
        (("Mega/A_1H_04_Stab_Down", 0, 0.66),), (("Mega/A_1H_03_Thrust_Mid", 0, 0.83),),
        dict(guard=shielded(*TERRA_GUARD, note="Terra"), lunge=shielded(("Steel/Steel_Ability_CowCatcher_Charge", 0, 0.26), ("Steel/Steel_Ability_CowCatcher_End", 0, 0.5), note="Steel"),
             taunt=shielded(("Terra/Cast", 0, 1.29), note="Terra"),
             dome=shielded(("Terra/R_Intro", 0, 1.76), note="Terra"))),
    "b-terra": candidate(
        "B: Terra (axe and shield)",
        (("Terra/Primary_Melee_A_slow", 0, 0.85), ("Terra/Primary_Melee_B_slow", 0, 0.75), ("Terra/Primary_Melee_C_slow", 0, 0.85), ("Terra/Primary_Melee_C_slow_Recovery", 0.3, 1.3)),
        (("Terra/E_ability", 0, 1.7),), (("Terra/Primary_Melee_A_slow", 0, 0.9), ("Terra/Primary_Melee_A_slow_Recovery", 0.3, 1.3)),
        dict(guard=shielded(*TERRA_GUARD), lunge=shielded(("Terra/RMB_melee", 0, 1.03), note="a thrust from behind the shield, no charge"), taunt=shielded(("Terra/Cast", 0, 1.29)),
             dome=shielded(("Terra/R_Intro", 0, 1.76)))),
    "c-greystone": candidate(
        "C: Greystone (sword and shield)",
        (("Greystone/Attack_PrimaryA", 0, 0.8), ("Greystone/Attack_PrimaryB", 0, 0.85), ("Greystone/Attack_PrimaryC", 0, 1.86)),
        (("Greystone/Ability_E", 0, 1.26),), (("Greystone/Attack_PrimaryA", 0, 1.66),),
        dict(guard=shielded(("Greystone/Deflect_InPlace", 0, 1.13), note="a short parry, not held"), taunt=shielded(("Greystone/Cast", 0, 1.13)), dome=shielded(("Greystone/Ability_Q", 0, 0.93)))),
    "d-dogun": candidate(
        "D: Sword & Shield sample by DOGUN",
        (("Dogun/AS_SWS_Combo_01_RM", 0, 0.66), ("Dogun/AS_SWS_Combo_02_RM", 0, 0.8), ("Dogun/AS_SWS_Skill_03_DoubleSlash_RM", 0, 2.4)),
        (("Dogun/AS_SWS_Skill_01_JumpSlash_RM", 0, 2.4),), (("Dogun/AS_SWS_Combo_01_RM", 0, 1.9),),
        dict(guard=shielded(("Dogun/AS_SWS_Guard_Loop_RM", 0, 1.6)))),
}
