#pragma once

#include "CoreMinimal.h"
#include "CalyxCommission.h"
#include "CalyxGear.h"
#include "CalyxJournalTypes.h"
#include "CalyxPreferences.h"
#include "CalyxTown.h"
#include "InputCoreTypes.h"

class ACalyxCharacter;
class ACalyxController;
class UWorld;
struct FCalJobDef;
struct FCalGatherSpot;
struct FCalJobGoal;
struct FCalProgress;

/** How a job looks to this player. Listed in the order the journal shows them. */
enum class ECalJobShelf : uint8 { Ready, Active, Offered, Done, Hidden };

/** What the game points the player towards: the pinned job, or the first job worth hearing about. */
struct FCalJobLead
{
	const FCalJobDef* Job = nullptr;
	ECalJobShelf Shelf = ECalJobShelf::Hidden;
	/** The nearest unfinished goal. INDEX_NONE when the next step is a person or a board. */
	int32 Goal = INDEX_NONE;
	ECalJobSite Site = ECalJobSite::None;
	FVector Place = FVector::ZeroVector;
	bool bHasPlace = false;
};

/** Read-only answers shared by the keys, the HUD and the panel, so that a prompt always matches what F does. */
namespace CalyxJobUI
{
	ECalJobShelf Shelf(const FCalProgress& Player, const FCalJobDef& Job);
	int32 Count(const FCalJournal& Journal, const FCalJobDef& Job, int32 Goal);
	/** '!' for a job to take, '?' for one to hand in, 0 for neither. */
	TCHAR MarkFor(const FCalProgress& Player, ECalJobSite Giver);
	const TCHAR* SiteName(ECalJobSite Site);
	/** Where to float a marker. */
	FVector Above(ECalJobSite Site, const UWorld* World);
	/** A marker never leads to a living machine two or more levels above the Seeker. 0 is a level nobody knows. */
	bool ShouldPointAt(int32 MachineLevel, int32 SeekerLevel);
	/** Where a goal can be done now. False when there is no such place on this map. */
	bool PlaceOf(const ACalyxCharacter& Seeker, const FCalJobGoal& Goal, FVector& OutPlace);
	/** The job site that F would use. None while a rescue, a passage or a wreck comes first. */
	ECalJobSite Context(const ACalyxCharacter& Seeker);
	/** The next step of one job. */
	FCalJobLead LeadFor(const ACalyxCharacter& Seeker, const FCalJobDef& Job);
	FCalJobLead Lead(const ACalyxCharacter& Seeker);
	bool KnowsRelay(const FCalJournal& Journal);
	/** The plant or scrap pile that F would use, including one that is still regrowing. Null while anything else wants F. */
	const FCalGatherSpot* GatherSpot(const ACalyxCharacter& Seeker);
}

enum class ECalJobView : uint8 { Closed, Giver, Journal, Map, Workshop, Town };

enum class ECalJobAct : uint8 { None, Select, Accept, TurnIn, Pin, Unpin, AskAbandon, Abandon, Keep, Travel, Journal, Map, Close, Workshop, Craft, ClearWaypoint, Piece, Give };

struct FCalJobButton
{
	ECalJobAct Act = ECalJobAct::None;
	FString Label;
	int32 Id = 0;
	bool bEnabled = true;
};

/** One recipe as it stands for this player. Worked out again only when the saved progress changes. */
struct FCalRecipeState
{
	int32 Id = 0;
	int32 Owned = 0;      // Carried or socketed.
	bool bStacks = false; // Salves. Everything else is made once.
	bool bCanMake = false;
	FString Why;          // The first thing in the way, from the rules.
	bool IsDone() const { return !bStacks && Owned > 0; }
};

/**
 * The job offer, the journal, the map and the Workshop: what is open, what is chosen and what the keys and mouse do to it.
 * HuntJobsHUD.inl draws it on the HUD canvas and reports where the clickable parts are. It never changes saved state itself.
 * One per human controller.
 */
class FCalyxJobPanel
{
public:
	bool IsOpen() const { return View != ECalJobView::Closed; }
	/** Closes the panel if its player can no longer use it. Call before the other panels get their turn. */
	void Sync(ACalyxController& PC);
	/** Only while open. Owns every key and click. */
	void HandleInput(ACalyxController& PC);
	/** J, M and B from normal play. True if the panel opened. */
	bool TryOpen(ACalyxController& PC);
	/** F from normal play. True if a job site, a plant or a scrap pile took it, so nothing else should. */
	bool Interact(ACalyxController& PC);
	/** Lists the jobs and buttons for what is open now. The HUD calls it too, so a change shows on the same frame. */
	void Rebuild(const ACalyxCharacter& Seeker);

	// For drawing.
	ECalJobView Current() const { return View; }
	ECalJobSite Giver() const { return Site; }
	const TArray<int32>& Rows() const { return RowIds; }
	const TArray<FCalJobButton>& Buttons() const { return Actions; }
	int32 ChosenId() const { return Chosen; }
	int32 FocusedButton() const { return Focus; }
	bool IsAsking() const { return bAsking; }
	bool IsHovered(ECalJobAct Act, int32 Id) const { return HoverAct == Act && HoverId == Id; }
	/** A short reply from the server to the last request, or empty. */
	FString Reply(const ACalyxController& PC) const;
	/** The open recipe in the Workshop. Kept apart from the chosen job. */
	int32 RecipeId() const { return Recipe; }
	const FCalRecipeState* StateOf(int32 Id) const { return Recipes.FindByPredicate([Id](const FCalRecipeState& It) { return It.Id == Id; }); }
	/** Nell's shelf shares the Workshop list. Its rows come after the recipes and use these ids. */
	static constexpr int32 FirstShelfId = 101;
	const CalyxGear::FShelfItem* ShelfAt(int32 Id) const { return Shelf.IsValidIndex(Id - FirstShelfId) ? &Shelf[Id - FirstShelfId] : nullptr; }
	/** The Workshop's own page for raising the level of worn gear. Left and Right choose the piece. */
	static constexpr int32 TemperId = 201;
	const TArray<FGuid>& WornPieces() const { return Pieces; }
	const FGuid& ChosenPiece() const { return Piece; }
	/** Pieces Nell makes from machine parts. Left and Right choose which one. */
	static constexpr int32 FirstOrderId = 401;
	static const FCalCommission* OrderAt(int32 Id) { return CalyxCommission::Orders().IsValidIndex(Id - FirstOrderId) ? &CalyxCommission::Orders()[Id - FirstOrderId] : nullptr; }
	ECalItem ChosenKind() const { return Wanted; }
	/** What Nell last made from parts, until another kind is chosen. */
	const FGuid& Commissioned() const { return MadePiece; }
	/** The town board lists the materials of its bill under these ids, from shards on. */
	static constexpr int32 FirstSupplyId = 301;
	/** What the board is about: the first thing still to be paid for, otherwise the last one finished. */
	static int32 TownProject(const FCalTown& Town);
	ECalTownSupply Supply() const { return ECalTownSupply(FMath::Clamp(Chosen - FirstSupplyId, 0, CalTownSupplies - 1)); }
	/** Seconds since this recipe was made and saved, or a large number. */
	double MadeAge(const ACalyxController& PC, int32 Id) const;
	void BeginHits() { Hits.Reset(); CmPerPixel = 0.0; WaypointGrip = FBox2D(ForceInit); }
	void AddHit(const FBox2D& Box, ECalJobAct Act, int32 Id) { Hits.Add({ Box, Act, Id }); }
	/** A place on the Reach this player marked for themselves, in world cm. Only this screen knows it, and it goes when they leave the character. */
	const TOptional<FVector2D>& Waypoint() const { return OwnPin; }
	/** Where the map was drawn: the screen place of a world place, and how much ground one pixel covers. */
	void ReportMap(const FVector2D& Corner, const FVector2D& Origin, double Cm) { MapCorner = Corner; MapOrigin = Origin; CmPerPixel = Cm; }
	/** Where the player's own pin was drawn. A right click there takes it up again. */
	void ReportWaypoint(const FBox2D& Box) { WaypointGrip = Box; }

private:
	struct FHit { FBox2D Box; ECalJobAct Act = ECalJobAct::None; int32 Id = 0; };
	struct FRequest
	{
		ECalJobVerb Verb = ECalJobVerb::Use;
		int32 Id = 0, Run = 0, Completions = 0;
		FVector From = FVector::ZeroVector;
		FString OldNotice;
		double At = -100;
		bool bWaiting = false;
		bool bCraft = false; // Id is a recipe and Completions is how many were owned before.
		bool bGive = false;  // Id is a material's row and Completions is how much was carried before.
	};

	void Open(ACalyxController& PC, ECalJobView Want, ECalJobSite At = ECalJobSite::None);
	void Close(ACalyxController& PC);
	void Do(ACalyxController& PC, ECalJobAct Act, int32 Id);
	void Ask(ACalyxController& PC, ECalJobVerb Verb, ECalJobSite At, int32 Id);
	void AskCraft(ACalyxController& PC, int32 Id);
	void AskGive(ACalyxController& PC, int32 Amount);
	bool Gather(ACalyxController& PC, const ACalyxCharacter& Seeker);
	void CheckRecipes(const FCalProgress& Player, const FCalTown& Town);
	void Follow(ACalyxController& PC);
	void RightClickMap(const ACalyxController& PC, const FVector2D& At, bool bOnMap);
	void Hold(const ACalyxController& PC, ECalBind Bind);
	bool Tapped(const ACalyxController& PC, ECalBind Bind) const;
	void WatchHeldKey(const ACalyxController& PC);

	ECalJobView View = ECalJobView::Closed;
	ECalJobSite Site = ECalJobSite::None;
	TArray<int32> RowIds;
	TArray<FCalJobButton> Actions;
	TArray<FHit> Hits;
	int32 Chosen = 0, Focus = 0;
	bool bAsking = false, bCursorWasFree = false;
	FRequest Last;
	double OpenedAt = -100, UsedAt = -100;

	TArray<FCalRecipeState> Recipes; // then tempering, then the commissions, then what is on the shelf
	TArray<CalyxGear::FShelfItem> Shelf;
	TArray<FGuid> Pieces; // worn, in the order of the slots
	FGuid Piece;
	ECalItem Wanted = CalyxCommission::Kinds()[0];
	FGuid MadePiece;
	int32 RecipesRevision = INDEX_NONE, RecipesBuilt = 0; // how many town projects were finished then
	int32 Recipe = 0, Made = 0;
	double MadeAt = -100;

	ECalJobAct HoverAct = ECalJobAct::None, PressAct = ECalJobAct::None;
	int32 HoverId = 0, PressId = 0;
	FVector2D Mouse = FVector2D(-1, -1);

	TOptional<FVector2D> OwnPin, RightPress; // RightPress is on the screen
	FVector2D MapCorner = FVector2D::ZeroVector, MapOrigin = FVector2D::ZeroVector;
	double CmPerPixel = 0.0; // 0 while no map is drawn
	FBox2D WaypointGrip = FBox2D(ForceInit);

	// The key that opened or closed the panel repeats while it is held. It counts again only after it has been let go.
	FKey Held;
	double HeldAt = -100;
	uint64 HeldFrame = 0;
};
