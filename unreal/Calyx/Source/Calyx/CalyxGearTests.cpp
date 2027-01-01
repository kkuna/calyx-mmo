#include "CalyxGear.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CalyxGearTestHelpers
{
	const FCalItemRow* FindByKind(const FCalProgress& State, ECalItem Kind, bool bBagOnly = false)
	{
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == Kind && (!bBagOnly || Row.Equipped == ECalSlot::None))
			{
				return &Row;
			}
		}
		return nullptr;
	}

	int32 CountKind(const FCalProgress& State, ECalItem Kind)
	{
		int32 Count = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == Kind)
			{
				++Count;
			}
		}
		return Count;
	}

	int32 TotalSalveQuantity(const FCalProgress& State)
	{
		int32 Total = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == ECalItem::HealingSalve)
			{
				Total += Row.Quantity;
			}
		}
		return Total;
	}

	void FillBagToCapacity(FCalProgress& State)
	{
		while (CalyxGear::BagCount(State) < CalyxGear::BagSize)
		{
			FCalItemRow Filler;
			Filler.Id = FGuid::NewGuid();
			Filler.Kind = ECalItem::HealingSalve;
			Filler.Equipped = ECalSlot::None;
			Filler.Quantity = 10;
			State.Items.Add(MoveTemp(Filler));
		}
	}

	FGuid AddItemRow(FCalProgress& State, ECalItem Kind, int32 Quantity = 1)
	{
		FCalItemRow Row;
		Row.Id = FGuid::NewGuid();
		Row.Kind = Kind;
		Row.Equipped = ECalSlot::None;
		Row.Quantity = Quantity;
		const FGuid Id = Row.Id;
		State.Items.Add(MoveTemp(Row));
		return Id;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearCatalogAndLookTest,
	"Calyx.Gear.CatalogAndLook",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearCatalogAndLookTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;

	// Distinct designs (1 and 2) for all 5 armor slots.
	const TPair<ECalItem, ECalItem> ArmorPairs[] =
	{
		{ ECalItem::ReedCrown,    ECalItem::ForgeVisor     },
		{ ECalItem::WeaverCoat,   ECalItem::FoundryCuirass },
		{ ECalItem::CopperGuards, ECalItem::BullGauntlets  },
		{ ECalItem::ReedGaiters,  ECalItem::FurnaceGreaves },
		{ ECalItem::ReedCharm,    ECalItem::HoundMantle    },
	};
	const ECalSlot ExpectedSlots[] =
	{
		ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back
	};

	bool bSawLight = false;
	bool bSawMedium = false;
	bool bSawHeavy = false;
	for (int32 i = 0; i < UE_ARRAY_COUNT(ArmorPairs); ++i)
	{
		const FCalItemInfo& Design1 = Info(ArmorPairs[i].Key);
		const FCalItemInfo& Design2 = Info(ArmorPairs[i].Value);
		TestEqual(TEXT("Design 1 slot matches"), Design1.Slot, ExpectedSlots[i]);
		TestEqual(TEXT("Design 2 slot matches"), Design2.Slot, ExpectedSlots[i]);
		TestEqual(TEXT("Design 1 id is 1"), static_cast<int32>(Design1.Design), 1);
		TestEqual(TEXT("Design 2 id is 2"), static_cast<int32>(Design2.Design), 2);
		TestTrue(TEXT("Design 1 has non-empty name"), FString(Design1.Name).Len() > 0);
		TestTrue(TEXT("Design 2 has non-empty name"), FString(Design2.Name).Len() > 0);
		TestNotEqual(TEXT("Distinct names per slot design"), FString(Design1.Name), FString(Design2.Name));

		for (const ECalWeight W : { Design1.Weight, Design2.Weight })
		{
			bSawLight |= (W == ECalWeight::Light);
			bSawMedium |= (W == ECalWeight::Medium);
			bSawHeavy |= (W == ECalWeight::Heavy);
		}
	}
	TestTrue(TEXT("Catalog covers Light, Medium, and Heavy weights"), bSawLight && bSawMedium && bSawHeavy);

	// Starter weapons and starter chest all accept coils; non-chest armor never has sockets.
	TestTrue(TEXT("ArcSpear has coil socket"), Info(ECalItem::ArcSpear).Sockets >= 1);
	TestTrue(TEXT("HunterBow has coil socket"), Info(ECalItem::HunterBow).Sockets >= 1);
	TestTrue(TEXT("WeaverCoat has coil socket"), Info(ECalItem::WeaverCoat).Sockets >= 1);
	TestTrue(TEXT("FoundryCuirass has >= 2 sockets"), Info(ECalItem::FoundryCuirass).Sockets >= 2);
	TestEqual(TEXT("Head has 0 sockets"), Info(ECalItem::ForgeVisor).Sockets, 0);
	TestEqual(TEXT("Gloves have 0 sockets"), Info(ECalItem::BullGauntlets).Sockets, 0);
	TestEqual(TEXT("Legs have 0 sockets"), Info(ECalItem::FurnaceGreaves).Sockets, 0);
	TestEqual(TEXT("Back has 0 sockets"), Info(ECalItem::HoundMantle).Sockets, 0);

	// Coil classification and out-of-range fallback.
	TestTrue(TEXT("FocusCoil is coil"), IsCoil(ECalItem::FocusCoil));
	TestTrue(TEXT("FrostCoil is coil"), IsCoil(ECalItem::FrostCoil));
	TestTrue(TEXT("TearCoil is coil"), IsCoil(ECalItem::TearCoil));
	TestTrue(TEXT("MendingCoil is coil"), IsCoil(ECalItem::MendingCoil));
	TestFalse(TEXT("ArcSpear is not coil"), IsCoil(ECalItem::ArcSpear));
	TestFalse(TEXT("HealingSalve is not coil"), IsCoil(ECalItem::HealingSalve));
	TestFalse(TEXT("None is not coil"), IsCoil(ECalItem::None));
	TestFalse(TEXT("Count is not coil"), IsCoil(ECalItem::Count));
	TestEqual(TEXT("Invalid enum safely returns None info"), Info(static_cast<ECalItem>(250)).Slot, ECalSlot::None);

	// Look bounds validation.
	FCalLook DefaultLook;
	TestTrue(TEXT("Default look valid"), IsLookValid(DefaultLook));

	FCalLook MaxLook;
	MaxLook.Build = 2;
	MaxLook.Face = 4;
	MaxLook.Tone = 6;
	MaxLook.Style = 4;
	MaxLook.Hair = 8;
	MaxLook.Iris = 5;
	MaxLook.Freckles = 2;
	MaxLook.Mark = 4;
	MaxLook.Pigment = 3;
	MaxLook.Dye = 7;
	MaxLook.bHideHelmet = true;
	TestTrue(TEXT("Upper-bound look valid"), IsLookValid(MaxLook));

	auto CheckBad = [&](auto Mutator, const TCHAR* Label)
	{
		FCalLook Bad = DefaultLook;
		Mutator(Bad);
		TestFalse(Label, IsLookValid(Bad));
	};
	CheckBad([](FCalLook& L) { L.Build = 3; }, TEXT("Build 3 rejected"));
	CheckBad([](FCalLook& L) { L.Face = 5; }, TEXT("Face 5 rejected"));
	CheckBad([](FCalLook& L) { L.Tone = 7; }, TEXT("Tone 7 rejected"));
	CheckBad([](FCalLook& L) { L.Style = 5; }, TEXT("Style 5 rejected"));
	CheckBad([](FCalLook& L) { L.Hair = 9; }, TEXT("Hair 9 rejected"));
	CheckBad([](FCalLook& L) { L.Iris = 6; }, TEXT("Iris 6 rejected"));
	CheckBad([](FCalLook& L) { L.Freckles = 3; }, TEXT("Freckles 3 rejected"));
	CheckBad([](FCalLook& L) { L.Mark = 5; }, TEXT("Mark 5 rejected"));
	CheckBad([](FCalLook& L) { L.Pigment = 4; }, TEXT("Pigment 4 rejected"));
	CheckBad([](FCalLook& L) { L.Dye = 8; }, TEXT("Dye 8 rejected"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearNameValidationTest,
	"Calyx.Gear.NameValidation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearNameValidationTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;

	FString Clean, Key, Error;

	// Trimming, collapsing spaces, and normalized uniqueness key.
	TestTrue(TEXT("Trims and collapses spaces"), CheckName(TEXT("  Ren   Vane  "), Clean, Key, Error));
	TestEqual(TEXT("Clean name"), Clean, FString(TEXT("Ren Vane")));
	TestEqual(TEXT("Normalized key"), Key, FString(TEXT("ren vane")));
	TestTrue(TEXT("Error empty on success"), Error.IsEmpty());

	FString Clean2, Key2, Error2;
	TestTrue(TEXT("Upper/spacing variant valid"), CheckName(TEXT("REN VANE"), Clean2, Key2, Error2));
	TestEqual(TEXT("Case/spacing variants collide on uniqueness key"), Key, Key2);

	// Apostrophe (straight and curly) and hyphen between letters.
	TestTrue(TEXT("Apostrophe name valid"), CheckName(TEXT("O'Nara"), Clean, Key, Error));
	TestTrue(TEXT("Curly apostrophe normalizes"), CheckName(TEXT("O\u2019Nara"), Clean2, Key2, Error2));
	TestEqual(TEXT("Curly apostrophe normalized to straight"), Clean2, FString(TEXT("O'Nara")));
	TestEqual(TEXT("Curly and straight apostrophe collide on key"), Key, Key2);

	TestTrue(TEXT("Hyphenated name valid"), CheckName(TEXT("Ka-El"), Clean, Key, Error));
	TestEqual(TEXT("Hyphenated key"), Key, FString(TEXT("ka-el")));

	// Regional / Unicode names preserved and case-folded consistently.
	TestTrue(TEXT("Polish name valid"), CheckName(TEXT("\u0141ukasz"), Clean, Key, Error));
	TestEqual(TEXT("Polish clean preserved"), Clean, FString(TEXT("\u0141ukasz")));
	TestTrue(TEXT("Lowercase Polish valid"), CheckName(TEXT("\u0142ukasz"), Clean2, Key2, Error2));
	TestEqual(TEXT("Polish case variants share key"), Key, Key2);

	TestTrue(TEXT("Polish diacritic hyphenated name valid"), CheckName(TEXT("\u017Baneta-\u015Awi\u0119ta"), Clean, Key, Error));
	TestTrue(TEXT("French accented name valid"), CheckName(TEXT("\u00C9lodie"), Clean, Key, Error));
	TestTrue(TEXT("French lowercase variant valid"), CheckName(TEXT("\u00E9lodie"), Clean2, Key2, Error2));
	TestEqual(TEXT("French case variants share key"), Key, Key2);

	TestTrue(TEXT("Nordic name valid"), CheckName(TEXT("S\u00F8ren"), Clean, Key, Error));
	TestTrue(TEXT("German name valid"), CheckName(TEXT("J\u00FCrgen"), Clean, Key, Error));
	TestTrue(TEXT("Czech name valid"), CheckName(TEXT("Dvo\u0159\u00E1k"), Clean, Key, Error));
	TestTrue(TEXT("Japanese kana name valid"), CheckName(TEXT("\u3055\u304F\u3089"), Clean, Key, Error));

	// Boundary lengths: 3 and 20 valid; 2 and 21 rejected.
	TestTrue(TEXT("3-char name valid"), CheckName(TEXT("Ana"), Clean, Key, Error));
	TestTrue(TEXT("20-char name valid"), CheckName(TEXT("AbcdefghijKlmnoPqrst"), Clean, Key, Error));
	TestEqual(TEXT("20-char length"), Clean.Len(), 20);

	// Aliasing safety: passing same string as Raw and Clean.
	FString Aliased(TEXT("  Tala   Reed  "));
	TestTrue(TEXT("Aliased Clean/Raw safe"), CheckName(Aliased, Aliased, Key, Error));
	TestEqual(TEXT("Aliased Clean output"), Aliased, FString(TEXT("Tala Reed")));

	// Rejections with helpful errors and cleared outputs.
	const TCHAR* BadNames[] =
	{
		TEXT(""),
		TEXT("   "),
		TEXT("Al"),
		TEXT("AbcdefghijKlmnoPqrstU"), // 21 chars
		TEXT("Tala2"),
		TEXT("Tala_Vane"),
		TEXT("Tala!"),
		TEXT("Tala\nVane"),
		TEXT("Tala\tVane"),
		TEXT("Tala\u200BVane"),
		TEXT("-Tala"),
		TEXT("Tala-"),
		TEXT("'Tala"),
		TEXT("Tala'"),
		TEXT("Ta--la"),
		TEXT("Ta''la"),
		TEXT("Tala - Vane"),
		TEXT("Tala' Vane"),
	};
	for (const TCHAR* Bad : BadNames)
	{
		Clean = TEXT("dirty");
		Key = TEXT("dirty");
		Error.Reset();
		TestFalse(FString::Printf(TEXT("Rejected invalid name: %s"), Bad), CheckName(Bad, Clean, Key, Error));
		TestTrue(TEXT("Clean cleared on failure"), Clean.IsEmpty());
		TestTrue(TEXT("Key cleared on failure"), Key.IsEmpty());
		TestFalse(TEXT("Useful error message returned"), Error.IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearProgressionAndMasteryTest,
	"Calyx.Gear.ProgressionAndMastery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearProgressionAndMasteryTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;

	TestEqual(TEXT("Level 1 starts at 0 XP"), LevelXP(1), 0);
	TestEqual(TEXT("Mastery 1 starts at 0 XP"), MasteryXP(1), 0);
	TestEqual(TEXT("LevelXP clamps <= 0 to 0"), LevelXP(0), 0);
	TestEqual(TEXT("LevelXP clamps > MaxLevel"), LevelXP(MaxLevel + 5), LevelXP(MaxLevel));
	TestEqual(TEXT("MasteryXP clamps <= 0 to 0"), MasteryXP(-2), 0);
	TestEqual(TEXT("MasteryXP clamps > MaxLevel"), MasteryXP(MaxLevel + 5), MasteryXP(MaxLevel));

	for (int32 L = 2; L <= MaxLevel; ++L)
	{
		TestTrue(TEXT("LevelXP strictly increases"), LevelXP(L) > LevelXP(L - 1));
		TestEqual(TEXT("Level(LevelXP(L)) == L"), Level(LevelXP(L)), L);
		TestEqual(TEXT("Level(LevelXP(L)-1) == L-1"), Level(LevelXP(L) - 1), L - 1);

		TestTrue(TEXT("MasteryXP strictly increases"), MasteryXP(L) > MasteryXP(L - 1));
		TestEqual(TEXT("Mastery(MasteryXP(L)) == L"), Mastery(MasteryXP(L)), L);
		TestEqual(TEXT("Mastery(MasteryXP(L)-1) == L-1"), Mastery(MasteryXP(L) - 1), L - 1);
	}

	// Negative and overflow/cap bounds.
	TestEqual(TEXT("Negative XP -> Level 1"), Level(-500), 1);
	TestEqual(TEXT("Negative WeaponXP -> Mastery 1"), Mastery(-500), 1);
	TestEqual(TEXT("Huge XP caps at MaxLevel"), Level(MAX_int32), MaxLevel);
	TestEqual(TEXT("Huge WeaponXP caps at MaxLevel"), Mastery(MAX_int32), MaxLevel);

	// Zero-based skill unlock curve: mobility (0), defensive (1), and Tear/Slam (2) ready immediately;
	// slot 3 (Aegis Dome / Volley Rain) unlocks at Mastery 2 during first visit.
	TestTrue(TEXT("Slot 0 unlocked at 0 XP"), SkillUnlocked(0, 0));
	TestTrue(TEXT("Slot 1 unlocked at 0 XP"), SkillUnlocked(0, 1));
	TestTrue(TEXT("Slot 2 (Tear/Slam) unlocked at 0 XP"), SkillUnlocked(0, 2));
	TestFalse(TEXT("Slot 3 locked at 0 XP"), SkillUnlocked(0, 3));
	TestFalse(TEXT("Slot 3 still locked 1 XP below Mastery 2"), SkillUnlocked(MasteryXP(2) - 1, 3));
	TestTrue(TEXT("Slot 3 unlocked at Mastery 2"), SkillUnlocked(MasteryXP(2), 3));
	TestFalse(TEXT("Negative slot rejected"), SkillUnlocked(MasteryXP(MaxLevel), -1));
	TestFalse(TEXT("Slot 4 out of bounds rejected"), SkillUnlocked(MasteryXP(MaxLevel), 4));

	// First visit pacing: 2 valley kills (hound + sower) unlock slot 3 cleanly.
	FCalProgress Visit = Starter(TEXT("Tala"), FCalLook());
	FString Err;
	TestTrue(TEXT("Hound award succeeds"), Award(Visit, TEXT("hound"), 0x01u, false, Err));
	TestTrue(TEXT("Sower award succeeds"), Award(Visit, TEXT("sower"), 0x00u, false, Err));
	TestTrue(TEXT("Slot 3 unlocked in first visit on Spear"), SkillUnlocked(Visit.SpearXP, 3));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearStarterAndValidationTest,
	"Calyx.Gear.StarterAndValidation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearStarterAndValidationTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;
	using namespace CalyxGearTestHelpers;

	FCalLook Look;
	FCalProgress State = Starter(TEXT("  Tala   Reed "), Look);
	TestTrue(TEXT("Starter state is valid"), IsValid(State));
	TestEqual(TEXT("Starter revision is 1"), State.Revision, 1);
	TestEqual(TEXT("Starter cleans name"), State.Name, FString(TEXT("Tala Reed")));

	// Automatically equipped spear, bow, and modest cloth kit.
	const FCalItemRow* Spear = Worn(State, ECalSlot::Spear);
	const FCalItemRow* Bow = Worn(State, ECalSlot::Bow);
	const FCalItemRow* Chest = Worn(State, ECalSlot::Chest);
	const FCalItemRow* Legs = Worn(State, ECalSlot::Legs);
	TestNotNull(TEXT("Starter equips Spear"), Spear);
	TestNotNull(TEXT("Starter equips Bow"), Bow);
	TestNotNull(TEXT("Starter equips Chest"), Chest);
	TestNotNull(TEXT("Starter equips Legs"), Legs);
	if (Spear && Bow && Chest && Legs)
	{
		TestEqual(TEXT("Starter Spear is ArcSpear"), Spear->Kind, ECalItem::ArcSpear);
		TestEqual(TEXT("Starter Bow is HunterBow"), Bow->Kind, ECalItem::HunterBow);
		TestEqual(TEXT("Starter Chest is WeaverCoat"), Chest->Kind, ECalItem::WeaverCoat);
		TestEqual(TEXT("Starter Legs is ReedGaiters"), Legs->Kind, ECalItem::ReedGaiters);
	}

	// All starter UUIDs are valid and unique.
	TSet<FGuid> Ids;
	for (const FCalItemRow& Row : State.Items)
	{
		TestTrue(TEXT("Item UUID valid"), Row.Id.IsValid());
		TestFalse(TEXT("Item UUID unique"), Ids.Contains(Row.Id));
		Ids.Add(Row.Id);
	}

	// First-time user can change silhouette immediately from bag pieces.
	const FCalOutfit InitialOutfit = Outfit(State);
	TestTrue(TEXT("Outfit active for profile"), InitialOutfit.bActive);
	TestEqual(TEXT("Initial Head 0"), static_cast<int32>(InitialOutfit.Head), 0);
	TestEqual(TEXT("Initial Chest 1"), static_cast<int32>(InitialOutfit.Chest), 1);
	TestEqual(TEXT("Initial Legs 1"), static_cast<int32>(InitialOutfit.Legs), 1);

	const FCalItemRow* Crown = FindByKind(State, ECalItem::ReedCrown, true);
	const FCalItemRow* Guards = FindByKind(State, ECalItem::CopperGuards, true);
	const FCalItemRow* Charm = FindByKind(State, ECalItem::ReedCharm, true);
	TestNotNull(TEXT("Starter bag includes ReedCrown"), Crown);
	TestNotNull(TEXT("Starter bag includes CopperGuards"), Guards);
	TestNotNull(TEXT("Starter bag includes ReedCharm"), Charm);
	TestTrue(TEXT("Starter includes healing salves"), TotalSalveQuantity(State) >= 1);

	FString Err;
	if (Crown && Guards && Charm)
	{
		const FGuid CrownId = Crown->Id;
		const FGuid GuardsId = Guards->Id;
		const FGuid CharmId = Charm->Id;
		TestTrue(TEXT("Equip starter ReedCrown"), Equip(State, CrownId, true, Err));
		TestTrue(TEXT("Equip starter CopperGuards"), Equip(State, GuardsId, true, Err));
		TestTrue(TEXT("Equip starter ReedCharm"), Equip(State, CharmId, true, Err));
		const FCalOutfit Dressed = Outfit(State);
		TestEqual(TEXT("Head silhouette changed to 1"), static_cast<int32>(Dressed.Head), 1);
		TestEqual(TEXT("Gloves silhouette changed to 1"), static_cast<int32>(Dressed.Gloves), 1);
		TestEqual(TEXT("Back silhouette changed to 1"), static_cast<int32>(Dressed.Back), 1);

		// Hide helmet hides visible head piece while preserving stats.
		const FCalGearStats StatsVisible = Stats(State, false);
		State.Look.bHideHelmet = true;
		const FCalOutfit Hidden = Outfit(State);
		const FCalGearStats StatsHidden = Stats(State, false);
		TestEqual(TEXT("Hide helmet sets Outfit.Head to 0"), static_cast<int32>(Hidden.Head), 0);
		TestEqual(TEXT("Hide helmet preserves Armor"), StatsHidden.Armor, StatsVisible.Armor);
		TestEqual(TEXT("Hide helmet preserves Power"), StatsHidden.Power, StatsVisible.Power);
		TestEqual(TEXT("Hide helmet preserves DamageTaken"), StatsHidden.DamageTaken, StatsVisible.DamageTaken, 1e-5f);
	}

	// IsValid rejects malformed states.
	auto TestInvalid = [&](auto Mutator, const TCHAR* Label)
	{
		FCalProgress Bad = Starter(TEXT("Tala"), FCalLook());
		Mutator(Bad);
		TestFalse(Label, IsValid(Bad));
	};
	TestInvalid([](FCalProgress& S) { S.Revision = 0; }, TEXT("Revision 0 invalid"));
	TestInvalid([](FCalProgress& S) { S.XP = -1; }, TEXT("Negative XP invalid"));
	TestInvalid([](FCalProgress& S) { S.Shards = -1; }, TEXT("Negative Shards invalid"));
	TestInvalid([](FCalProgress& S) { S.Name = TEXT("  Tala  "); }, TEXT("Uncleaned name invalid"));
	TestInvalid([](FCalProgress& S) { S.Look.Dye = 99; }, TEXT("Bad look invalid"));
	TestInvalid([](FCalProgress& S) { S.Items[0].Id = FGuid(); }, TEXT("Empty UUID invalid"));
	TestInvalid([](FCalProgress& S) { S.Items[1].Id = S.Items[0].Id; }, TEXT("Duplicate UUID invalid"));
	TestInvalid([](FCalProgress& S) { S.Items[0].Quantity = 2; }, TEXT("Non-stackable qty 2 invalid"));
	TestInvalid([](FCalProgress& S) { AddItemRow(S, ECalItem::HealingSalve, 11); }, TEXT("Salve over stack cap invalid"));
	TestInvalid([](FCalProgress& S) { AddItemRow(S, ECalItem::HealingSalve, 0); }, TEXT("Salve qty 0 invalid"));
	TestInvalid([](FCalProgress& S)
	{
		FCalItemRow Wrong;
		Wrong.Id = FGuid::NewGuid();
		Wrong.Kind = ECalItem::ReedGaiters;
		Wrong.Equipped = ECalSlot::Head;
		S.Items.Add(Wrong);
	}, TEXT("Wrong slot equip invalid"));
	TestInvalid([](FCalProgress& S)
	{
		FCalItemRow DupSlot;
		DupSlot.Id = FGuid::NewGuid();
		DupSlot.Kind = ECalItem::WeaverCoat;
		DupSlot.Equipped = ECalSlot::Chest;
		S.Items.Add(DupSlot);
	}, TEXT("Duplicate equipped slot invalid"));
	TestInvalid([](FCalProgress& S)
	{
		FCalItemRow High;
		High.Id = FGuid::NewGuid();
		High.Kind = ECalItem::FoundryCuirass;
		High.Equipped = ECalSlot::Chest;
		for (FCalItemRow& Row : S.Items)
		{
			if (Row.Equipped == ECalSlot::Chest) { Row.Equipped = ECalSlot::None; }
		}
		S.Items.Add(High);
	}, TEXT("Over-leveled equipped item invalid"));
	TestInvalid([](FCalProgress& S)
	{
		S.Items[0].Coils = { ECalItem::FocusCoil, ECalItem::TearCoil }; // ArcSpear only has 1 socket
	}, TEXT("Exceeding socket count invalid"));
	TestInvalid([](FCalProgress& S)
	{
		S.Items[0].Coils = { ECalItem::HealingSalve };
	}, TEXT("Non-coil in Coils array invalid"));
	TestInvalid([](FCalProgress& S)
	{
		S.Items[0].Coils = { ECalItem::MendingCoil }; // Lv 3 coil on Lv 1 character
	}, TEXT("Over-leveled socketed coil invalid"));
	TestInvalid([](FCalProgress& S)
	{
		FillBagToCapacity(S);
		AddItemRow(S, ECalItem::HealingSalve, 1); // 25th bag item
	}, TEXT("Bag over BagSize invalid"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearEquipAndRollbackTest,
	"Calyx.Gear.EquipAndRollback",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearEquipAndRollbackTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;
	using namespace CalyxGearTestHelpers;

	FCalProgress State = Starter(TEXT("Ren"), FCalLook());
	FString Err;

	const FCalItemRow* StarterChest = Worn(State, ECalSlot::Chest);
	const FCalItemRow* StarterCrown = FindByKind(State, ECalItem::ReedCrown, true);
	const FCalItemRow* StarterSalve = FindByKind(State, ECalItem::HealingSalve, true);
	TestNotNull(TEXT("Has starter chest"), StarterChest);
	TestNotNull(TEXT("Has starter crown"), StarterCrown);
	TestNotNull(TEXT("Has starter salve"), StarterSalve);
	if (!StarterChest || !StarterCrown || !StarterSalve)
	{
		return false;
	}
	const FGuid ChestId = StarterChest->Id;
	const FGuid CrownId = StarterCrown->Id;
	const FGuid SalveId = StarterSalve->Id;

	// Duplicate equip rejected without mutating state.
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Duplicate equip rejected"), Equip(State, ChestId, true, Err));
		TestFalse(TEXT("Duplicate equip gives useful error"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on duplicate equip"), State == Before);
	}

	for (const ECalSlot Slot : {ECalSlot::Spear, ECalSlot::Bow})
	{
		const FCalItemRow* Held = Worn(State, Slot);
		if (!TestNotNull(TEXT("The starter has both weapons"), Held)) return false;
		const FGuid WeaponId = Held->Id;
		const FCalProgress Before = State;
		TestFalse(TEXT("A weapon slot cannot be emptied"), Equip(State, WeaponId, false, Err));
		TestTrue(TEXT("A rejected weapon change is atomic"), Before == State);
		FCalProgress Missing = State;
		for (FCalItemRow& Item : Missing.Items)
			if (Item.Id == WeaponId) Item.Equipped = ECalSlot::None;
		TestFalse(TEXT("An incomplete weapon pair cannot be restored"), CalyxGear::IsValid(Missing));
	}

	// Duplicate unequip (item already in bag) rejected without mutating state.
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Unequipping bag item rejected"), Equip(State, CrownId, false, Err));
		TestFalse(TEXT("Useful error returned"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on invalid unequip"), State == Before);
	}

	// Ownership check: unknown UUID fails cleanly.
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Unowned UUID rejected"), Equip(State, FGuid::NewGuid(), true, Err));
		TestFalse(TEXT("Useful error returned"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on unowned equip"), State == Before);
	}

	// Non-wearable (salve) fails cleanly.
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Consumable cannot be equipped"), Equip(State, SalveId, true, Err));
		TestFalse(TEXT("Useful error returned"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on consumable equip"), State == Before);
	}

	// Level-gated gear (FoundryCuirass requires Lv 2) fails at Lv 1, succeeds at Lv 2.
	const FGuid CuirassId = AddItemRow(State, ECalItem::FoundryCuirass);
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Lv 2 FoundryCuirass rejected at Lv 1"), Equip(State, CuirassId, true, Err));
		TestTrue(TEXT("Error mentions level requirement"), Err.Contains(TEXT("level 2")));
		TestTrue(TEXT("State untouched on level failure"), State == Before);
	}

	// Cancelled preview/action leaves original untouched (value semantics).
	{
		const FCalProgress Original = State;
		FCalProgress PreviewDraft = State;
		TestTrue(TEXT("Draft equips crown"), Equip(PreviewDraft, CrownId, true, Err));
		TestEqual(TEXT("Draft outfit changed"), static_cast<int32>(Outfit(PreviewDraft).Head), 1);
		// Cancel by discarding PreviewDraft.
		TestTrue(TEXT("Original state untouched after cancel"), State == Original);
		TestEqual(TEXT("Original outfit still 0"), static_cast<int32>(Outfit(State).Head), 0);
	}

	// Full bag: unequipping fails, swapping into occupied slot succeeds, equipping into empty slot succeeds.
	State.XP = LevelXP(2);
	FillBagToCapacity(State);
	TestEqual(TEXT("Bag is full"), BagCount(State), BagSize);
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Cannot unequip when bag is full"), Equip(State, ChestId, false, Err));
		TestFalse(TEXT("Full bag error non-empty"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on full bag unequip"), State == Before);
	}

	TestTrue(TEXT("Swapping Cuirass into occupied Chest succeeds at full bag"), Equip(State, CuirassId, true, Err));
	TestEqual(TEXT("Bag remains full after swap"), BagCount(State), BagSize);
	TestEqual(TEXT("Chest design updated to 2"), static_cast<int32>(Outfit(State).Chest), 2);

	TestTrue(TEXT("Equipping Crown into empty Head succeeds at full bag"), Equip(State, CrownId, true, Err));
	TestEqual(TEXT("Bag count drops to 23"), BagCount(State), BagSize - 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearBossDropAndSocketingTest,
	"Calyx.Gear.BossDropAndSocketing",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearBossDropAndSocketingTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;
	using namespace CalyxGearTestHelpers;

	// First boss kill on a fresh Level 1 Seeker.
	FCalProgress State = Starter(TEXT("Vara"), FCalLook());
	FString Err;
	TestTrue(TEXT("First bellow_bull kill awards rewards"), Award(State, TEXT("bellow_bull"), 0x03u, false, Err));
	TestEqual(TEXT("Both valves broken yields 3 salvage"), State.Salvage, 3);
	TestTrue(TEXT("First boss kill unlocks Mastery 2 skill slot 3"), SkillUnlocked(State.SpearXP, 3));

	const FCalItemRow* Gauntlets = FindByKind(State, ECalItem::BullGauntlets, true);
	const FCalItemRow* Coil = FindByKind(State, ECalItem::FocusCoil, true);
	TestNotNull(TEXT("First boss kill drops BullGauntlets"), Gauntlets);
	TestNotNull(TEXT("First boss kill drops usable FocusCoil"), Coil);
	if (!Gauntlets || !Coil)
	{
		return false;
	}

	const FGuid GauntletsId = Gauntlets->Id;
	const FGuid CoilId = Coil->Id;

	// BullGauntlets MUST be immediately wearable on first boss kill.
	const FCalGearStats BeforeWear = Stats(State, false);
	TestTrue(TEXT("BullGauntlets wearable immediately on first boss kill"), Equip(State, GauntletsId, true, Err));
	TestEqual(TEXT("Gloves silhouette updates to Design 2"), static_cast<int32>(Outfit(State).Gloves), 2);
	const FCalGearStats AfterWear = Stats(State, false);
	TestTrue(TEXT("BullGauntlets raises Armor"), AfterWear.Armor > BeforeWear.Armor);
	TestTrue(TEXT("BullGauntlets lowers DamageTaken"), AfterWear.DamageTaken < BeforeWear.DamageTaken);
	TestTrue(TEXT("BullGauntlets raises ThreatScale (Heavy)"), AfterWear.ThreatScale > BeforeWear.ThreatScale);

	// Usable boss coil MUST be socketable into ANY starter weapon (Spear or Bow) or starter chest (WeaverCoat).
	{
		FCalProgress SpearCopy = State;
		const FCalItemRow* SpearRow = Worn(SpearCopy, ECalSlot::Spear);
		if (TestNotNull(TEXT("Starter ArcSpear worn"), SpearRow))
		{
			const FGuid SpearId = SpearRow->Id;
			const FCalGearStats SpearBefore = Stats(SpearCopy, false);
			const FCalGearStats BowBefore = Stats(SpearCopy, true);
			TestTrue(TEXT("Socket boss coil into starter ArcSpear"), Socket(SpearCopy, SpearId, CoilId, Err));
			TestNull(TEXT("Consumed coil removed from inventory"), Find(SpearCopy, CoilId));
			const FCalGearStats SpearAfter = Stats(SpearCopy, false);
			const FCalGearStats BowAfter = Stats(SpearCopy, true);
			TestTrue(TEXT("Spear WeakScale boosted by FocusCoil"), SpearAfter.WeakScale > SpearBefore.WeakScale + 0.14f);
			TestEqual(TEXT("Stowed Spear coil does not alter active Bow WeakScale"), BowAfter.WeakScale, BowBefore.WeakScale, 1e-5f);
			const FCalProgress BeforeFailedRemoval = SpearCopy;
			TestFalse(TEXT("Negative socket rejected"), Unsocket(SpearCopy, SpearId, -1, Err));
			TestFalse(TEXT("Unknown host rejected"), Unsocket(SpearCopy, FGuid::NewGuid(), 0, Err));
			TestFalse(TEXT("Unfilled socket rejected"), Unsocket(SpearCopy, SpearId, 1, Err));
			TestTrue(TEXT("Failed removal leaves both bag and weapon intact"), SpearCopy == BeforeFailedRemoval);
			FCalProgress Full = SpearCopy;
			FillBagToCapacity(Full);
			TestTrue(TEXT("Full bag remains valid"), IsValid(Full));
			const FCalProgress FullBefore = Full;
			TestFalse(TEXT("Full bag cannot lose a coil"), Unsocket(Full, SpearId, 0, Err));
			TestTrue(TEXT("A full bag rolls back removal"), Full == FullBefore);
			TestTrue(TEXT("Remove coil from spear"), Unsocket(SpearCopy, SpearId, 0, Err));
			TestEqual(TEXT("Removal reverts weak hit bonus"), Stats(SpearCopy, false).WeakScale, SpearBefore.WeakScale, 1e-5f);
			TestEqual(TEXT("One loose coil"), CountKind(SpearCopy, ECalItem::FocusCoil), 1);
			TestFalse(TEXT("Duplicate removal blocked"), Unsocket(SpearCopy, SpearId, 0, Err));
			const FCalItemRow* Recovered = FindByKind(SpearCopy, ECalItem::FocusCoil, true);
			if (TestNotNull(TEXT("Recovered coil can be moved"), Recovered))
			{
				const FGuid LooseId = Recovered->Id;
				const FGuid NewHost = Worn(SpearCopy, ECalSlot::Bow)->Id;
				TestTrue(TEXT("Reinstall on bow"), Socket(SpearCopy, NewHost, LooseId, Err));
				TestTrue(TEXT("Active bow gains the benefit"), Stats(SpearCopy, true).WeakScale > BowBefore.WeakScale);
			}
		}
	}
	{
		FCalProgress BowCopy = State;
		const FCalItemRow* BowRow = Worn(BowCopy, ECalSlot::Bow);
		if (TestNotNull(TEXT("Starter HunterBow worn"), BowRow))
		{
			const FGuid BowId = BowRow->Id;
			const FCalGearStats BowBefore = Stats(BowCopy, true);
			TestTrue(TEXT("Socket boss coil into starter HunterBow"), Socket(BowCopy, BowId, CoilId, Err));
			const FCalGearStats BowAfter = Stats(BowCopy, true);
			TestTrue(TEXT("Bow WeakScale boosted by FocusCoil"), BowAfter.WeakScale > BowBefore.WeakScale + 0.14f);
		}
	}
	{
		FCalProgress ChestCopy = State;
		const FCalItemRow* ChestRow = Worn(ChestCopy, ECalSlot::Chest);
		if (TestNotNull(TEXT("Starter WeaverCoat worn"), ChestRow))
		{
			const FGuid ChestId = ChestRow->Id;
			const FCalGearStats SpearBefore = Stats(ChestCopy, false);
			const FCalGearStats BowBefore = Stats(ChestCopy, true);
			TestTrue(TEXT("Socket boss coil into starter WeaverCoat"), Socket(ChestCopy, ChestId, CoilId, Err));
			TestTrue(TEXT("Chest coil boosts Spear WeakScale"), Stats(ChestCopy, false).WeakScale > SpearBefore.WeakScale + 0.14f);
			TestTrue(TEXT("Chest coil boosts Bow WeakScale"), Stats(ChestCopy, true).WeakScale > BowBefore.WeakScale + 0.14f);
		}
	}

	// Coil restrictions: non-socketable armor, full socket cap, level-gated coils, non-coil items, ownership.
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Cannot socket into BullGauntlets (0 sockets)"), Socket(State, GauntletsId, CoilId, Err));
		TestFalse(TEXT("Error explains no sockets"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on 0-socket rejection"), State == Before);
	}
	const FCalItemRow* WornSpear = Worn(State, ECalSlot::Spear);
	const FCalItemRow* BagSalve = FindByKind(State, ECalItem::HealingSalve, true);
	if (!TestNotNull(TEXT("Worn Spear present"), WornSpear) || !TestNotNull(TEXT("Bag salve present"), BagSalve))
	{
		return false;
	}
	const FGuid SpearId = WornSpear->Id;
	{
		const FGuid SalveId = BagSalve->Id;
		const FCalProgress Before = State;
		TestFalse(TEXT("Cannot socket non-coil item"), Socket(State, SpearId, SalveId, Err));
		TestTrue(TEXT("State untouched on non-coil rejection"), State == Before);
		TestFalse(TEXT("Cannot socket item into itself"), Socket(State, SpearId, SpearId, Err));
		TestTrue(TEXT("State untouched on self-socket"), State == Before);
		TestFalse(TEXT("Cannot socket unowned coil"), Socket(State, SpearId, FGuid::NewGuid(), Err));
		TestTrue(TEXT("State untouched on unowned coil"), State == Before);
	}

	// Level-gated coils rejected at Lv 1, accepted once level requirement met.
	const FGuid FrostId = AddItemRow(State, ECalItem::FrostCoil);     // Lv 2
	const FGuid MendingId = AddItemRow(State, ECalItem::MendingCoil); // Lv 3
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Lv 2 FrostCoil rejected at Lv 1"), Socket(State, SpearId, FrostId, Err));
		TestTrue(TEXT("Error mentions level 2"), Err.Contains(TEXT("level 2")));
		TestTrue(TEXT("State untouched on coil level gate"), State == Before);
	}
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Lv 3 MendingCoil rejected at Lv 1"), Socket(State, SpearId, MendingId, Err));
		TestTrue(TEXT("Error mentions level 3"), Err.Contains(TEXT("level 3")));
		TestTrue(TEXT("State untouched on Epic coil level gate"), State == Before);
	}

	// Socket capacity: 1-socket ArcSpear rejects 2nd coil; 2-socket FoundryCuirass accepts 2 and rejects 3rd.
	TestTrue(TEXT("First coil sockets into ArcSpear"), Socket(State, SpearId, CoilId, Err));
	State.XP = LevelXP(3);
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("2nd coil rejected by 1-socket ArcSpear"), Socket(State, SpearId, FrostId, Err));
		TestFalse(TEXT("Useful socket-full error"), Err.IsEmpty());
		TestTrue(TEXT("State untouched when sockets full"), State == Before);
	}

	const FGuid CuirassId = AddItemRow(State, ECalItem::FoundryCuirass);
	const FGuid ExtraTearId = AddItemRow(State, ECalItem::TearCoil);
	TestTrue(TEXT("Cuirass socket 1 accepts Lv 2 FrostCoil"), Socket(State, CuirassId, FrostId, Err));
	TestTrue(TEXT("Cuirass socket 2 accepts Lv 3 MendingCoil"), Socket(State, CuirassId, MendingId, Err));
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Cuirass rejects 3rd coil"), Socket(State, CuirassId, ExtraTearId, Err));
		TestTrue(TEXT("State untouched on 3rd coil"), State == Before);
		TestTrue(TEXT("Remove first of two coils"), Unsocket(State, CuirassId, 0, Err));
		const FCalItemRow* Cuirass = Find(State, CuirassId);
		TestTrue(TEXT("Preserve the other socket"), Cuirass && Cuirass->Coils.Num() == 1 && Cuirass->Coils[0] == ECalItem::MendingCoil);
		TestNotNull(TEXT("Frost coil returned"), FindByKind(State, ECalItem::FrostCoil, true));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearHuntAwardsAndCapsTest,
	"Calyx.Gear.HuntAwardsAndCaps",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearHuntAwardsAndCapsTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;
	using namespace CalyxGearTestHelpers;

	FCalProgress State = Starter(TEXT("Sora"), FCalLook());
	FString Err;

	// Verify all four session test kind strings and salvage = 1 + broken parts (masked to 0x03).
	TestTrue(TEXT("hound award (0 parts -> +1 salvage)"), Award(State, TEXT("hound"), 0x00u, false, Err));
	TestEqual(TEXT("Salvage = 1"), State.Salvage, 1);
	TestNotNull(TEXT("hound awards HoundMantle"), FindByKind(State, ECalItem::HoundMantle));
	TestTrue(TEXT("SpearXP gained when bBow=false"), State.SpearXP > 0 && State.BowXP == 0);

	TestTrue(TEXT("fanear award (bit 1 -> +2 salvage)"), Award(State, TEXT("fanear"), 0x02u, true, Err));
	TestEqual(TEXT("Salvage = 3"), State.Salvage, 3);
	TestNotNull(TEXT("fanear awards ForgeVisor"), FindByKind(State, ECalItem::ForgeVisor));
	TestTrue(TEXT("BowXP gained when bBow=true"), State.BowXP > 0);

	TestTrue(TEXT("sower award (bit 0 -> +2 salvage)"), Award(State, TEXT("sower"), 0x01u, true, Err));
	TestEqual(TEXT("Salvage = 5"), State.Salvage, 5);
	TestNotNull(TEXT("sower awards FurnaceGreaves"), FindByKind(State, ECalItem::FurnaceGreaves));

	TestTrue(TEXT("bellow_bull award (0xFF masked to 0x03 -> +3 salvage)"), Award(State, TEXT("bellow_bull"), 0xFFu, false, Err));
	TestEqual(TEXT("Salvage = 8"), State.Salvage, 8);
	TestNotNull(TEXT("bellow_bull awards BullGauntlets"), FindByKind(State, ECalItem::BullGauntlets));
	TestNotNull(TEXT("bellow_bull awards FocusCoil"), FindByKind(State, ECalItem::FocusCoil));

	// Equip all 4 earned Design-2 variants to confirm real wearable silhouettes.
	const FCalItemRow* MantleRow = FindByKind(State, ECalItem::HoundMantle);
	const FCalItemRow* VisorRow = FindByKind(State, ECalItem::ForgeVisor);
	const FCalItemRow* GreavesRow = FindByKind(State, ECalItem::FurnaceGreaves);
	const FCalItemRow* GauntletsRow = FindByKind(State, ECalItem::BullGauntlets);
	if (MantleRow && VisorRow && GreavesRow && GauntletsRow)
	{
		const FGuid MantleId = MantleRow->Id;
		const FGuid VisorId = VisorRow->Id;
		const FGuid GreavesId = GreavesRow->Id;
		const FGuid GauntletsId = GauntletsRow->Id;
		TestTrue(TEXT("Equip HoundMantle"), Equip(State, MantleId, true, Err));
		TestTrue(TEXT("Equip ForgeVisor"), Equip(State, VisorId, true, Err));
		TestTrue(TEXT("Equip FurnaceGreaves"), Equip(State, GreavesId, true, Err));
		TestTrue(TEXT("Equip BullGauntlets"), Equip(State, GauntletsId, true, Err));
		const FCalOutfit FullDesign2 = Outfit(State);
		TestEqual(TEXT("Head=2"), static_cast<int32>(FullDesign2.Head), 2);
		TestEqual(TEXT("Gloves=2"), static_cast<int32>(FullDesign2.Gloves), 2);
		TestEqual(TEXT("Legs=2"), static_cast<int32>(FullDesign2.Legs), 2);
		TestEqual(TEXT("Back=2"), static_cast<int32>(FullDesign2.Back), 2);
	}

	// No duplicate junk grind across repeated hunts; salve replenishment respects stack cap (10).
	for (int32 i = 0; i < 12; ++i)
	{
		TestTrue(TEXT("Repeat hound kill"), Award(State, TEXT("hound"), 0x01u, false, Err));
		TestTrue(TEXT("Repeat fanear kill"), Award(State, TEXT("fanear"), 0x03u, true, Err));
		TestTrue(TEXT("Repeat sower kill"), Award(State, TEXT("sower"), 0x01u, true, Err));
		TestTrue(TEXT("Repeat bellow_bull kill"), Award(State, TEXT("bellow_bull"), 0x03u, false, Err));
	}
	TestEqual(TEXT("No duplicate HoundMantle"), CountKind(State, ECalItem::HoundMantle), 1);
	TestEqual(TEXT("No duplicate ForgeVisor"), CountKind(State, ECalItem::ForgeVisor), 1);
	TestEqual(TEXT("No duplicate FurnaceGreaves"), CountKind(State, ECalItem::FurnaceGreaves), 1);
	TestEqual(TEXT("No duplicate BullGauntlets"), CountKind(State, ECalItem::BullGauntlets), 1);
	TestEqual(TEXT("No duplicate FoundryCuirass"), CountKind(State, ECalItem::FoundryCuirass), 1);
	TestEqual(TEXT("No duplicate FocusCoil"), CountKind(State, ECalItem::FocusCoil), 1);
	TestEqual(TEXT("No duplicate TearCoil"), CountKind(State, ECalItem::TearCoil), 1);
	TestTrue(TEXT("Salves capped cleanly at 10 without junk stacks"), TotalSalveQuantity(State) <= 10 && CountKind(State, ECalItem::HealingSalve) <= 1);
	TestTrue(TEXT("State remains valid after extended farming"), IsValid(State));

	// Unknown or empty kind fails cleanly without mutating state.
	{
		const FCalProgress Before = State;
		TestFalse(TEXT("Empty kind rejected"), Award(State, TEXT(""), 0x00u, false, Err));
		TestFalse(TEXT("Useful error for empty kind"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on empty kind"), State == Before);

		TestFalse(TEXT("Unknown kind rejected"), Award(State, TEXT("titan"), 0x00u, false, Err));
		TestTrue(TEXT("State untouched on unknown kind"), State == Before);
	}

	// Atomic full-bag rejection on new item drops (including 2-item boss drop with only 1 free slot).
	{
		FCalProgress AlmostFull = Starter(TEXT("Kael"), FCalLook());
		while (BagCount(AlmostFull) < BagSize - 1)
		{
			AddItemRow(AlmostFull, ECalItem::HealingSalve, 10);
		}
		const FCalProgress Before = AlmostFull;
		TestFalse(TEXT("2-drop boss award fails atomically with 1 bag slot left"),
			Award(AlmostFull, TEXT("bellow_bull"), 0x03u, false, Err));
		TestFalse(TEXT("Full bag error returned"), Err.IsEmpty());
		TestTrue(TEXT("No partial XP, salvage, or single item committed"), AlmostFull == Before);
	}

	// UseSalve drains stack to zero, removes empty row, then rejects further use leaving state untouched.
	{
		FCalProgress SalveTest = Starter(TEXT("Mira"), FCalLook());
		const int32 StartSalves = TotalSalveQuantity(SalveTest);
		const int32 StartBag = BagCount(SalveTest);
		for (int32 i = 0; i < StartSalves; ++i)
		{
			TestTrue(TEXT("UseSalve succeeds while stocked"), UseSalve(SalveTest, Err));
		}
		TestEqual(TEXT("Salves depleted"), TotalSalveQuantity(SalveTest), 0);
		TestEqual(TEXT("Empty salve row removed from bag"), BagCount(SalveTest), StartBag - 1);

		const FCalProgress EmptyState = SalveTest;
		TestFalse(TEXT("UseSalve fails when none left"), UseSalve(SalveTest, Err));
		TestFalse(TEXT("Useful empty-salve error"), Err.IsEmpty());
		TestTrue(TEXT("State untouched on failed UseSalve"), SalveTest == EmptyState);
	}

	// Level cap and Mastery cap behavior on Award.
	{
		FCalProgress Capped = Starter(TEXT("Orin"), FCalLook());
		Capped.XP = LevelXP(MaxLevel);
		Capped.SpearXP = MasteryXP(MaxLevel);
		Capped.BowXP = MasteryXP(MaxLevel);
		const int32 PrevSalvage = Capped.Salvage;
		const int32 PrevShards = Capped.Shards;
		TestTrue(TEXT("Award succeeds at MaxLevel cap"), Award(Capped, TEXT("bellow_bull"), 0x03u, false, Err));
		TestEqual(TEXT("Level stays capped at MaxLevel"), Level(Capped.XP), MaxLevel);
		TestEqual(TEXT("Spear mastery stays capped at MaxLevel"), Mastery(Capped.SpearXP), MaxLevel);
		TestEqual(TEXT("XP does not exceed cap"), Capped.XP, LevelXP(MaxLevel));
		TestTrue(TEXT("Salvage and shards still awarded at cap"), Capped.Salvage == PrevSalvage + 3 && Capped.Shards > PrevShards);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxGearWeightsAndStatsTest,
	"Calyx.Gear.WeightsAndStats",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxGearWeightsAndStatsTest::RunTest(const FString& Parameters)
{
	using namespace CalyxGear;
	using namespace CalyxGearTestHelpers;

	FCalProgress LightBuild = Starter(TEXT("Lina"), FCalLook());
	LightBuild.XP = LevelXP(3);

	FCalProgress HeavyBuild = LightBuild;
	const FGuid VisorId = AddItemRow(HeavyBuild, ECalItem::ForgeVisor);
	const FGuid CuirassId = AddItemRow(HeavyBuild, ECalItem::FoundryCuirass);
	const FGuid GauntletsId = AddItemRow(HeavyBuild, ECalItem::BullGauntlets);
	const FGuid GreavesId = AddItemRow(HeavyBuild, ECalItem::FurnaceGreaves);
	FString Err;
	TestTrue(TEXT("Equip ForgeVisor"), Equip(HeavyBuild, VisorId, true, Err));
	TestTrue(TEXT("Equip FoundryCuirass"), Equip(HeavyBuild, CuirassId, true, Err));
	TestTrue(TEXT("Equip BullGauntlets"), Equip(HeavyBuild, GauntletsId, true, Err));
	TestTrue(TEXT("Equip FurnaceGreaves"), Equip(HeavyBuild, GreavesId, true, Err));

	const FCalGearStats LightStats = Stats(LightBuild, false);
	const FCalGearStats HeavyStats = Stats(HeavyBuild, false);

	TestTrue(TEXT("Heavy has higher Armor"), HeavyStats.Armor > LightStats.Armor);
	TestTrue(TEXT("Heavy takes less DamageTaken"), HeavyStats.DamageTaken < LightStats.DamageTaken);
	TestTrue(TEXT("Heavy generates higher ThreatScale"), HeavyStats.ThreatScale > LightStats.ThreatScale);
	TestTrue(TEXT("Heavy has slower RegenScale than Light"), HeavyStats.RegenScale < LightStats.RegenScale);
	TestTrue(TEXT("Light has faster CooldownScale (lower multiplier)"), LightStats.CooldownScale < HeavyStats.CooldownScale);
	TestTrue(TEXT("Light has higher HealingScale"), LightStats.HealingScale > HeavyStats.HealingScale);
	TestTrue(TEXT("Light has higher FrostScale"), LightStats.FrostScale > HeavyStats.FrostScale);

	// Medium pieces boost WeakScale and RegenScale.
	FCalProgress MediumCheck = Starter(TEXT("Niko"), FCalLook());
	const FCalGearStats BeforeMed = Stats(MediumCheck, true);
	if (const FCalItemRow* GuardsRow = FindByKind(MediumCheck, ECalItem::CopperGuards, true))
	{
		const FGuid GuardsId = GuardsRow->Id;
		TestTrue(TEXT("Equip Medium CopperGuards"), Equip(MediumCheck, GuardsId, true, Err));
		const FCalGearStats AfterMed = Stats(MediumCheck, true);
		TestTrue(TEXT("Medium increases WeakScale"), AfterMed.WeakScale > BeforeMed.WeakScale);
		TestTrue(TEXT("Medium increases RegenScale"), AfterMed.RegenScale > BeforeMed.RegenScale);
	}

	// Level and Mastery progression scales Power, HitScale, Armor, and CooldownScale safely.
	FCalProgress Maxed = HeavyBuild;
	Maxed.XP = LevelXP(MaxLevel);
	Maxed.SpearXP = MasteryXP(MaxLevel);
	const FCalGearStats MaxStats = Stats(Maxed, false);
	TestTrue(TEXT("Higher level+mastery increases Power"), MaxStats.Power > HeavyStats.Power);
	TestTrue(TEXT("Higher level+mastery increases HitScale"), MaxStats.HitScale > HeavyStats.HitScale);
	TestTrue(TEXT("Higher mastery lowers CooldownScale"), MaxStats.CooldownScale < HeavyStats.CooldownScale);
	TestTrue(TEXT("DamageTaken stays bounded in [0.35, 1.0]"), MaxStats.DamageTaken >= 0.35f && MaxStats.DamageTaken <= 1.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
