#include "CalyxJobWorld.h"
#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxExperience.h"
#include "CalyxGear.h"
#include "CalyxHuntCredit.h"
#include "CalyxMachineData.h"
#include "CalyxProfileComponent.h"
#include "CalyxRescue.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "LodgeBoard.h"
#include "ReachMachine.h"
#include "RoadCart.h"
#include "ScrapHound.h"
#include "SignalPost.h"
#include "SunreachCamp.h"
#include "SunreachPeople.h"
#include "WestReach.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"

namespace CalyxJobPlaces // named, since a unity build shares short names between files
{
/** How far a place reaches over the ground, and how much further the server allows for what moved while the key press travelled. */
struct FReach { ECalJobSite Site; double Near, Late; double Own = 0; }; // Own: anything solid this close to the middle is the place itself
const FReach Reaches[] = {
	{ ECalJobSite::Mechanic, 210, 45 }, // across the anvil and round both sides of it
	{ ECalJobSite::Lodge, 155, 45 },    // from the reading spot, clear of the stash
	{ ECalJobSite::Cart, 165, 90 },     // from the edge of the cart, so its length does not matter
	{ ECalJobSite::Relay, 190, 45 },    // the landing and the nearest slabs, well short of the Foundry passage
	{ ECalJobSite::LostCart, 230, 45, 170 }, // all the way round a cart lying on its side
	{ ECalJobSite::WestDepot, 200, 45, 90 }, // in front of the shift board
	{ ECalJobSite::TownBoard, 155, 45 },     // from the reading spot, clear of the Sunleaf along the lane
};
/** What the cart covers, in its own frame: X forward from midway between the axles. RoadCart.cpp's deck and wheels. */
constexpr double CartBack = -130, CartFront = 80, CartSide = 70;
constexpr double Step = 130;        // higher or lower than this is another level: the creek bed is 1 m under the landing
constexpr double Chest = 115;       // where to look for the place, above its ground. Over the anvil, the desk and the baskets
constexpr double Eyes = 60;         // above the middle of a Seeker
constexpr double Shoulder = 28;     // leaning this far to either side sees past a pole
constexpr double PartyNear = 3000;  // as far as a party member can be and still share the hunt

const FReach* Find(const ECalJobSite Site)
{
	for (const FReach& R : Reaches) if (R.Site == Site) return &R;
	return nullptr;
}

double Clock(const UWorld* World)
{
	if (!World) return 0;
	const AGameStateBase* State = World->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

/** In the world, connected and not just being held for somebody who dropped out. */
bool IsHere(const ACalyxCharacter& Seeker)
{
	if (!IsValid(&Seeker) || Seeker.IsActorBeingDestroyed() || Seeker.IsHidden() || !Seeker.HasEnteredWorld()) return false;
	const ACalyxPlayerState* State = Seeker.GetPlayerState<ACalyxPlayerState>();
	return State && !State->IsAway() && !State->IsInactive();
}

bool MayUse(const ACalyxCharacter& Seeker)
{
	return IsHere(Seeker) && Seeker.CanAct() && Seeker.Profile && Seeker.Profile->Playing()
		&& !CalyxRescue::IsInFoundry(Seeker.GetActorLocation());
}

/** How far over the ground to the place, or a huge number when it is on another level. */
double Gap(const ACalyxCharacter& Seeker, const ECalJobSite Site, const UWorld* World, FVector& OutPlace)
{
	const FVector Body = Seeker.GetActorLocation();
	const double Feet = Body.Z - Seeker.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	double Away;
	if (Site == ECalJobSite::Cart)
	{
		const FTransform Cart = SampleRoadCart(Clock(World)).Cart;
		OutPlace = Cart.GetLocation();
		const FVector P = Cart.InverseTransformPosition(FVector(Body.X, Body.Y, OutPlace.Z));
		Away = FVector2D(P.X - FMath::Clamp(P.X, CartBack, CartFront), P.Y - FMath::Clamp(P.Y, -CartSide, CartSide)).Size();
	}
	else
	{
		OutPlace = CalyxJobWorld::At(Site, World);
		Away = FVector::Dist2D(Body, OutPlace);
	}
	return FMath::Abs(Feet - OutPlace.Z) <= Step ? Away : UE_BIG_NUMBER;
}

/** Only the world's own solids get in the way. People and machines do not, and one clear line out of three is enough. */
bool InSight(const ACalyxCharacter& Seeker, const UWorld& World, const FVector& Place, const double Own)
{
	const FVector From = Seeker.GetActorLocation() + FVector(0, 0, Eyes), To = Place + FVector(0, 0, Chest);
	const FVector Along = (To - From).GetSafeNormal2D(), Side(-Along.Y * Shoulder, Along.X * Shoulder, 0);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxJobSight), false);
	Params.AddIgnoredActor(&Seeker);
	for (const double Lean : { 0., 1., -1. })
	{
		FHitResult Hit;
		if (!World.LineTraceSingleByObjectType(Hit, From + Side * Lean, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params)) return true;
		if (Own > 0 && FVector::Dist2D(Hit.ImpactPoint, Place) <= Own) return true;
	}
	return false;
}
}

namespace CalyxJobPlaces
{
/** What this machine is worth, from its own row, place and tier. False for anything that pays no experience. */
bool Weigh(const AActor& Machine, CalyxExperience::FKill& Out)
{
	const auto Ordinary = [&Out](const ECalMachine Kind, const ECalTier Tier, const int32 Level, const uint8 Broken)
	{
		Out.Level = Level;
		Out.Weight = CalyxMachines::Get(Kind).XpWeight;
		Out.Tier = CalyxMachines::Tier(Tier).Xp;
		Out.Parts = FMath::CountBits(Broken);
		return true;
	};
	if (const AScrapHound* Hound = Cast<AScrapHound>(&Machine))
	{
		Out.Machine = TEXT("hound");
		return Ordinary(ECalMachine::Hound, Hound->Tier(), Hound->Level(), Hound->BrokenMask());
	}
	if (const AReachMachine* Animal = Cast<AReachMachine>(&Machine))
	{
		Out.Machine = Animal->Kind() == ECalMachine::Sower ? TEXT("sower") : TEXT("fanear");
		return Ordinary(Animal->Kind(), Animal->Tier(), Animal->Level(), Animal->BrokenMask());
	}
	if (const ABellowBull* Bull = Cast<ABellowBull>(&Machine))
	{
		Out.Machine = TEXT("bellow_bull");
		Out.Level = Bull->Level();
		Out.BossKills = CalyxExperience::BullKills;
		return true;
	}
	return false;
}

/** Experience for everybody in Here who has earned it. Wrecks are claimed later and by hand; this is paid at the kill. */
void PayKill(const AActor& Machine, const FCalyxHuntCredit& Helpers, const TConstArrayView<ACalyxCharacter*> Here)
{
	CalyxExperience::FKill Kill;
	if (!Weigh(Machine, Kill)) return;
	Kill.Life = Helpers.LifeKey();

	TArray<ACalyxCharacter*, TInlineAllocator<20>> Seekers;
	TArray<CalyxExperience::FHunter, TInlineAllocator<20>> Hunters;
	TSet<FString> Seen;
	for (ACalyxCharacter* Seeker : Here)
	{
		const FString Id = Seeker->HuntGuestId();
		if (Id.IsEmpty() || Seen.Contains(Id) || !Seeker->Profile || !Seeker->Profile->Playing()) continue;
		Seen.Add(Id);
		CalyxExperience::FHunter& Hunter = Hunters.AddDefaulted_GetRef();
		Hunter.Level = CalyxGear::Level(Seeker->Profile->Progress().XP);
		Hunter.DistanceCm = FVector::Dist2D(Seeker->GetActorLocation(), Machine.GetActorLocation());
		Hunter.bStruck = Helpers.CanClaim(Id);
		// A party is known by its first member here.
		const ACalyxPlayerState* Mine = Seeker->GetPlayerState<ACalyxPlayerState>();
		const int32 First = Seekers.IndexOfByPredicate([Mine](const ACalyxCharacter* Other) { return Mine->IsInSameParty(Other->GetPlayerState<ACalyxPlayerState>()); });
		Hunter.Party = First != INDEX_NONE ? Hunters[First].Party : Seekers.Num();
		Seekers.Add(Seeker);
	}
	TArray<FCalGain> Gains = CalyxExperience::Share(Kill, Hunters);
	int32 Paid = 0;
	for (int32 I = 0; I < Gains.Num(); ++I)
	{
		if (Gains[I].Amount <= 0) continue;
		++Paid;
		Seekers[I]->Profile->ServerGain(MoveTemp(Gains[I]));
	}
	FCalyxTelemetry::Event(Machine.GetWorld(), TEXT("kill_experience"), FString::Printf(TEXT("\"machine\":\"%s\",\"level\":%d,\"worth\":%.0f,\"paid\":%d"),
		*Kill.Machine, Kill.Level, CalyxExperience::Worth(Kill), Paid));
}
}

FVector CalyxJobWorld::At(const ECalJobSite Site, const UWorld* World)
{
	switch (Site)
	{
	case ECalJobSite::Mechanic: return SunreachMechanicStand();
	case ECalJobSite::Lodge: return LodgeBoardStand();
	case ECalJobSite::Cart: return SampleRoadCart(CalyxJobPlaces::Clock(World)).Cart.GetLocation();
	case ECalJobSite::Relay: return ReachSignalStand();
	case ECalJobSite::Camp: return SunreachCampSpawn().GetLocation() - FVector(0, 0, 95); // a 92 cm half height and the 3 cm it arrives above the ground
	case ECalJobSite::LostCart: return WestReach::Feet(WestReach::LostCart);
	case ECalJobSite::WestDepot: return WestReach::Feet(WestReach::Depot);
	case ECalJobSite::TownBoard: return TownBoardStand();
	default: return FVector::ZeroVector;
	}
}

ECalJobSite CalyxJobWorld::Nearby(const ACalyxCharacter& Seeker)
{
	using namespace CalyxJobPlaces;
	const UWorld* World = Seeker.GetWorld();
	if (!World || !MayUse(Seeker)) return ECalJobSite::None;
	ECalJobSite Best = ECalJobSite::None;
	double Least = 1; // as a share of each place's own reach
	for (const FReach& R : Reaches)
	{
		FVector Place;
		const double Share = Gap(Seeker, R.Site, World, Place) / R.Near;
		if (Share <= Least && InSight(Seeker, *World, Place, R.Own)) { Best = R.Site; Least = Share; }
	}
	return Best;
}

bool CalyxJobWorld::CanUse(const ACalyxCharacter& Seeker, const ECalJobSite Site)
{
	using namespace CalyxJobPlaces;
	const UWorld* World = Seeker.GetWorld();
	const FReach* Reach = Find(Site);
	if (!World || !Reach || !MayUse(Seeker)) return false;
	FVector Place;
	return Gap(Seeker, Site, World, Place) <= Reach->Near + Reach->Late && InSight(Seeker, *World, Place, Reach->Own);
}

void CalyxJobWorld::Credit(const AActor& Machine, const FCalyxHuntCredit& Helpers, const ECalJobEvent Event, const FName Target)
{
	using namespace CalyxJobPlaces;
	UWorld* World = Machine.GetWorld();
	if (!World || World->bIsTearingDown || !Machine.HasAuthority()) return;
	const FVector Where = Machine.GetActorLocation();
	const bool bFoundry = CalyxRescue::IsInFoundry(Where);

	// The credit still holds everybody who helped: nothing can be claimed before the machine is down.
	TArray<ACalyxCharacter*, TInlineAllocator<20>> Here;
	TArray<const ACalyxPlayerState*, TInlineAllocator<20>> Helped;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (!IsHere(**It) || !It->GetController() || CalyxRescue::IsInFoundry(It->GetActorLocation()) != bFoundry) continue;
		Here.Add(*It);
		if (Helpers.CanClaim(It->HuntGuestId())) Helped.Add(It->GetPlayerState<ACalyxPlayerState>());
	}

	if (Event == ECalJobEvent::Kill) PayKill(Machine, Helpers, Here);

	TSet<FString> Told;
	for (ACalyxCharacter* Seeker : Here)
	{
		const FString Id = Seeker->HuntGuestId();
		if (Id.IsEmpty() || Told.Contains(Id) || !Seeker->Profile || !Seeker->Profile->Playing()) continue;
		bool bShares = Helpers.CanClaim(Id);
		if (!bShares && FVector::DistSquared2D(Seeker->GetActorLocation(), Where) <= FMath::Square(PartyNear))
		{
			const ACalyxPlayerState* Mine = Seeker->GetPlayerState<ACalyxPlayerState>();
			bShares = Helped.ContainsByPredicate([Mine](const ACalyxPlayerState* Friend) { return Mine->IsInSameParty(Friend); });
		}
		if (!bShares) continue;
		Told.Add(Id);
		Seeker->Profile->ServerJobEvent(Event, Target);
	}
	FCalyxTelemetry::Event(World, TEXT("job_credit"), FString::Printf(TEXT("\"target\":\"%s\",\"event\":%d,\"helped\":%d,\"told\":%d"),
		*Target.ToString(), int32(Event), Helped.Num(), Told.Num()));
}
