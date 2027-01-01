#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CalyxGear.h"
#include "CalyxGearLooks.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"

using namespace CalyxGearLooks;

namespace CalyxGearLooksTest
{
	FString MeshName(ECalItem Kind, ECalRarity Quality) { return Of(Kind, Quality).Mesh.GetAssetName(); }
	FString FinishName(ECalItem Kind, ECalRarity Quality) { return Of(Kind, Quality).Material.GetAssetName(); }

	/** A Seeker with one rolled piece in each slot that can change shape. */
	FCalProgress Wearing(ECalRarity Quality, ECalItem Back = ECalItem::None)
	{
		FCalProgress State = CalyxGear::Starter(TEXT("Tala"), FCalLook());
		State.Items.Reset();
		const auto Put = [&State, Quality](ECalItem Kind, ECalSlot Slot)
		{
			FRandomStream Dice(7);
			FCalItemRow Row = CalyxGear::Roll(Kind, 1, Quality, Dice);
			Row.Id = FGuid::NewGuid();
			Row.Equipped = Slot;
			State.Items.Add(Row);
		};
		Put(ECalItem::ArcSpear, ECalSlot::Secondary);
		Put(ECalItem::ShockMaul, ECalSlot::Primary);
		Put(ECalItem::ForgeVisor, ECalSlot::Head);
		Put(ECalItem::FoundryCuirass, ECalSlot::Chest);
		if (Back != ECalItem::None) Put(Back, ECalSlot::Back);
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxGearLooksTableTest, "Calyx.GearLooks.Table", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCalyxGearLooksTableTest::RunTest(const FString&)
{
	using namespace CalyxGearLooksTest;
	// Four qualities, three shapes, and no two qualities alike.
	TestEqual(TEXT("Common spear"), MeshName(ECalItem::ArcSpear, ECalRarity::Common), FString(TEXT("SM_ArcSpear_Common")));
	TestEqual(TEXT("Uncommon keeps the common shape"), MeshName(ECalItem::ArcSpear, ECalRarity::Uncommon), FString(TEXT("SM_ArcSpear_Common")));
	TestEqual(TEXT("Uncommon has a finish of its own"), FinishName(ECalItem::ArcSpear, ECalRarity::Uncommon), FString(TEXT("MI_ArcSpear_Uncommon")));
	TestEqual(TEXT("Rare spear"), MeshName(ECalItem::ArcSpear, ECalRarity::Rare), FString(TEXT("SM_ArcSpear_Rare")));
	TestEqual(TEXT("Epic spear"), MeshName(ECalItem::ArcSpear, ECalRarity::Epic), FString(TEXT("SM_ArcSpear_Epic")));
	TestTrue(TEXT("The other three keep the finish in their mesh"), Of(ECalItem::ArcSpear, ECalRarity::Common).Material.IsNull()
		&& Of(ECalItem::ArcSpear, ECalRarity::Rare).Material.IsNull() && Of(ECalItem::ArcSpear, ECalRarity::Epic).Material.IsNull());
	for (int32 W = 0; W < CalyxRoster::WeaponCount; ++W)
		for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
			TestFalse(FString::Printf(TEXT("Weapon %d has a mesh at quality %d"), W, Q), Of(CalyxGear::WeaponKind(ECalyxWeapon(W)), ECalRarity(Q)).Mesh.IsNull());

	// Hard armour changes shape at Rare and finish at Epic.
	for (const ECalItem Kind : { ECalItem::ForgeVisor, ECalItem::FoundryCuirass })
	{
		TestTrue(TEXT("Below Rare the wardrobe's own piece stays"), Of(Kind, ECalRarity::Common) == FLook() && Of(Kind, ECalRarity::Uncommon) == FLook());
		TestTrue(TEXT("Rare and Epic share one mesh"), !Of(Kind, ECalRarity::Rare).Mesh.IsNull() && Of(Kind, ECalRarity::Rare).Mesh == Of(Kind, ECalRarity::Epic).Mesh);
		TestEqual(TEXT("Epic has a finish of its own"), FinishName(Kind, ECalRarity::Epic), FString(TEXT("MI_Salvor_Epic")));
	}
	for (const ECalItem Soft : { ECalItem::ReedCrown, ECalItem::WeaverCoat, ECalItem::ReedGaiters, ECalItem::HoundMantle, ECalItem::HealingSalve, ECalItem::None })
		TestTrue(TEXT("Nothing else changes"), Of(Soft, ECalRarity::Epic) == FLook());
	TestTrue(TEXT("A quality from a newer server reads as Common"), Of(ECalItem::ArcSpear, ECalRarity::Count) == Of(ECalItem::ArcSpear, ECalRarity::Common));

	// Whatever the table can name is really there.
	for (const FSoftObjectPath& Path : All())
	{
		const UObject* Asset = Path.TryLoad();
		const FString Name = Path.GetAssetName();
		const bool bRight = Name.StartsWith(TEXT("SM_")) ? Asset && Asset->IsA<UStaticMesh>() : Name.StartsWith(TEXT("SKM_")) ? Asset && Asset->IsA<USkeletalMesh>() : Asset && Asset->IsA<UMaterialInterface>();
		TestTrue(FString::Printf(TEXT("%s is imported"), *Path.ToString()), bRight);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxGearLooksOutfitTest, "Calyx.GearLooks.Outfit", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCalyxGearLooksOutfitTest::RunTest(const FString&)
{
	using namespace CalyxGearLooksTest;
	// The quality bits keep seven slots apart.
	FCalOutfit Bits;
	for (int32 S = 1; S <= int32(ECalSlot::Back); ++S) Bits.SetQuality(ECalSlot(S), ECalRarity(S % 4));
	for (int32 S = 1; S <= int32(ECalSlot::Back); ++S) TestEqual(FString::Printf(TEXT("Slot %d"), S), int32(Bits.QualityOf(ECalSlot(S))), S % 4);
	Bits.SetQuality(ECalSlot::Head, ECalRarity::Common);
	TestTrue(TEXT("A slot can go down again, alone"), Bits.QualityOf(ECalSlot::Head) == ECalRarity::Common && Bits.QualityOf(ECalSlot::Secondary) == ECalRarity::Rare);

	for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
	{
		const ECalRarity Quality = ECalRarity(Q);
		const FCalOutfit Out = CalyxGear::Outfit(Wearing(Quality));
		TestTrue(TEXT("The public outfit carries the quality of both weapons"), CalyxGearLooks::QualityOf(Out, ECalyxWeapon::Spear) == Quality && CalyxGearLooks::QualityOf(Out, ECalyxWeapon::Maul) == Quality);
		TestTrue(TEXT("A weapon she does not carry is Common"), CalyxGearLooks::QualityOf(Out, ECalyxWeapon::Bow) == ECalRarity::Common);
		const FDress Top = Dress(Out);
		TestTrue(TEXT("Helm and pauldrons start at Rare"), Top.Head.Mesh.IsNull() == (Q < 2) && Top.Shoulders.Mesh.IsNull() == (Q < 2));
		TestTrue(TEXT("Shoulder pieces and the cape never meet"), Top.bShoulders && !Top.bCape);

		const FDress Under = Dress(CalyxGear::Outfit(Wearing(Quality, ECalItem::HoundMantle)));
		TestTrue(TEXT("The mantle takes the shoulders, not the helm"), !Under.bShoulders && Under.Shoulders == FLook() && Under.Head == Top.Head && !Under.bCape);
		TestTrue(TEXT("A charm on the back leaves them"), Dress(CalyxGear::Outfit(Wearing(Quality, ECalItem::ReedCharm))).bShoulders);
	}

	FCalProgress Hidden = Wearing(ECalRarity::Epic);
	const FCalGearStats Before = CalyxGear::Stats(Hidden, ECalyxWeapon::Spear);
	Hidden.Look.bHideHelmet = true;
	TestTrue(TEXT("A hidden helm shows nothing"), Dress(CalyxGear::Outfit(Hidden)).Head == FLook());
	TestEqual(TEXT("And keeps its armour"), CalyxGear::Stats(Hidden, ECalyxWeapon::Spear).Armor, Before.Armor);

	// Plain catalogue pieces use the quality they are listed with, and a guest carries the plain kit in the cape.
	FCalProgress Plain = Wearing(ECalRarity::Common);
	for (FCalItemRow& Row : Plain.Items) { Row.ItemLevel = 0; Row.Quality = ECalRarity::Common; Row.Affixes.Reset(); }
	TestFalse(TEXT("The first visor from a Fanear is Rare and shows it"), Dress(CalyxGear::Outfit(Plain)).Head.Mesh.IsNull());
	const FCalOutfit Guest;
	TestTrue(TEXT("Guest"), CalyxGearLooks::QualityOf(Guest, ECalyxWeapon::Spear) == ECalRarity::Common && Dress(Guest).bCape && !Dress(Guest).bShoulders);
	return true;
}

#endif
