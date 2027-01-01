#include "CalyxGearLooks.h"
#include "CalyxGear.h"

namespace CalyxGearLooks
{
namespace
{
	/**
	 * Four qualities, three shapes. Uncommon is the common shape with a dyed material of its own, so it costs no mesh and no sheets.
	 * The names are parts of asset names: SM_<Name>_<Shape> and MI_<Name>_<Finish>.
	 */
	const TCHAR* const Shape[] = { TEXT("Common"), TEXT("Common"), TEXT("Rare"), TEXT("Epic") };
	const TCHAR* const Finish[] = { TEXT("Common"), TEXT("Uncommon"), TEXT("Rare"), TEXT("Epic") };
	static_assert(UE_ARRAY_COUNT(Shape) == int32(ECalRarity::Count) && UE_ARRAY_COUNT(Finish) == int32(ECalRarity::Count));

	/** To give a weapon its looks: import them under /Game/Hunt/<Name> and put that name here in place of nullptr. */
	struct FWeaponRow { ECalItem Kind; const TCHAR* Name; const TCHAR* Plain; };
	const FWeaponRow Weapons[] =
	{
		{ ECalItem::ArcSpear,    TEXT("ArcSpear"), TEXT("/Game/Calyx/Meshes/SM_Spear") },
		{ ECalItem::HunterBow,   TEXT("HunterBow"), TEXT("/Game/Calyx/Meshes/SM_Bow") },
		{ ECalItem::ShockMaul,   TEXT("ShockMaul"), TEXT("/Game/Hunt/Implements/Meshes/SM_Implement_Maul") },
		{ ECalItem::PulseStaff,  TEXT("PulseStaff"), TEXT("/Game/Hunt/Implements/Meshes/SM_Implement_Sling") },
		{ ECalItem::MenderStaff, TEXT("MenderStaff"), TEXT("/Game/Hunt/Implements/Meshes/SM_Implement_Mender") },
	};

	/** Hard armour made with Tripo. Below From the piece keeps its wardrobe mesh. The cuirass lends its row to the shoulders. */
	struct FArmourRow { ECalItem Kind; const TCHAR* Set; const TCHAR* Piece; ECalRarity From; };
	const FArmourRow Armours[] =
	{
		{ ECalItem::ForgeVisor,     TEXT("Salvor"), TEXT("Helm"),      ECalRarity::Rare },
		{ ECalItem::FoundryCuirass, TEXT("Salvor"), TEXT("Pauldrons"), ECalRarity::Rare },
	};

	FSoftObjectPath Asset(const FString& Folder, const FString& Name) { return FSoftObjectPath(Folder / Name + TEXT(".") + Name); }
	ECalRarity Known(ECalRarity Quality) { return Quality < ECalRarity::Count ? Quality : ECalRarity::Common; } // a newer server may know more
}

FLook Of(ECalItem Kind, ECalRarity Quality)
{
	const int32 Q = int32(Known(Quality));
	for (const FWeaponRow& Row : Weapons)
	{
		if (Row.Kind != Kind) continue;
		if (!Row.Name) return { Asset(FPaths::GetPath(Row.Plain), FPaths::GetCleanFilename(Row.Plain)), {} };
		const FString Folder = FString(TEXT("/Game/Hunt")) / Row.Name;
		FLook Look{ Asset(Folder / TEXT("Meshes"), FString::Printf(TEXT("SM_%s_%s"), Row.Name, Shape[Q])), {} };
		if (FCString::Strcmp(Shape[Q], Finish[Q])) Look.Material = Asset(Folder / TEXT("Materials"), FString::Printf(TEXT("MI_%s_%s"), Row.Name, Finish[Q]));
		return Look;
	}
	for (const FArmourRow& Row : Armours)
	{
		if (Row.Kind != Kind || Q < int32(Row.From)) continue;
		const FString Folder = FString(TEXT("/Game/Hunt")) / Row.Set;
		FLook Look{ Asset(Folder, FString::Printf(TEXT("SKM_%s%s"), Row.Set, Row.Piece)), {} };
		if (Q > int32(Row.From)) Look.Material = Asset(Folder, FString::Printf(TEXT("MI_%s_%s"), Row.Set, Finish[Q]));
		return Look;
	}
	return {};
}

ECalItem KindOf(ECalSlot Slot, uint8 Design)
{
	if (Design == 0) return ECalItem::None;
	for (int32 I = 1; I < int32(ECalItem::Count); ++I)
		if (const FCalItemInfo& Info = CalyxGear::Info(ECalItem(I)); Info.Slot == Slot && Info.Design == Design) return ECalItem(I);
	return ECalItem::None;
}

ECalRarity QualityOf(const FCalOutfit& Outfit, ECalyxWeapon Weapon)
{
	if (!Outfit.bActive) return ECalRarity::Common; // a guest carries the plain kit
	if (Outfit.Primary == Weapon) return Outfit.QualityOf(ECalSlot::Primary);
	return Outfit.Secondary == Weapon ? Outfit.QualityOf(ECalSlot::Secondary) : ECalRarity::Common;
}

FDress Dress(const FCalOutfit& Outfit)
{
	FDress Out;
	if (!Outfit.bActive) return Out;
	if (!Outfit.Look.bHideHelmet) Out.Head = Of(KindOf(ECalSlot::Head, Outfit.Head), Outfit.QualityOf(ECalSlot::Head));
	const ECalItem Chest = KindOf(ECalSlot::Chest, Outfit.Chest);
	Out.bShoulders = Chest != ECalItem::None && KindOf(ECalSlot::Back, Outfit.Back) != ECalItem::HoundMantle;
	if (Out.bShoulders) Out.Shoulders = Of(Chest, Outfit.QualityOf(ECalSlot::Chest));
	Out.bCape = Outfit.Chest == 0 && !Out.bShoulders;
	return Out;
}

TArray<FSoftObjectPath> Armour()
{
	TArray<FSoftObjectPath> Out;
	for (const FArmourRow& Row : Armours)
		for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
		{
			const FLook Look = Of(Row.Kind, ECalRarity(Q));
			if (!Look.Mesh.IsNull()) Out.AddUnique(Look.Mesh);
			if (!Look.Material.IsNull()) Out.AddUnique(Look.Material);
		}
	return Out;
}

TArray<FSoftObjectPath> All()
{
	TArray<FSoftObjectPath> Out = Armour();
	for (const FWeaponRow& Row : Weapons)
		for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
		{
			const FLook Look = Of(Row.Kind, ECalRarity(Q));
			Out.AddUnique(Look.Mesh);
			if (!Look.Material.IsNull()) Out.AddUnique(Look.Material);
		}
	return Out;
}
}
