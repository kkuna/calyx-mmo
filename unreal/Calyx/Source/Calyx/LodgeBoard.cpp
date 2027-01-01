// The Hunter's Lodge bounty board beside Sunreach Camp. Every shape is made here and wears materials the workshop and relay already ship.
// See lodge.md. lodge_check.py reads the block between the layout marks.
#include "LodgeBoard.h"
#include "Calyx.h"
#include "CalyxProfileComponent.h"
#include "CalyxTown.h"
#include "CalyxWorld.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "SunreachTown.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"
#include "TimerManager.h"

namespace LodgeBoard
{
enum EStuff : int32 { Frame, Cloth, Stone, Sway, Ember, StuffCount };
/** One row of a texture sheet. U runs along the grain and repeats every Span cm. The rows are SunreachCamp.cpp's. */
struct FBand { EStuff Stuff; float Lo, Hi, Span; };
using FTint = FLinearColor;

// >>> layout
// Centimetres, in the board's own frame: X faces whoever reads it, Y is to their left, Z is up from the ground under its middle.
constexpr float SiteX = -408.f, SiteY = -2616.f, SiteYaw = 42.f;

const FBand Grey = { Frame, .005f, .212f, 130.f }, Warm = { Frame, .226f, .343f, 130.f }, Carved = { Frame, .351f, .403f, 110.f },
	Rope = { Frame, .411f, .464f, 34.f }, Wicker = { Frame, .473f, .559f, 150.f }, Wire = { Frame, .566f, .652f, 60.f },
	Copper = { Frame, .661f, .729f, 110.f }, Iron = { Frame, .739f, .777f, 80.f }, Enamel = { Frame, .786f, .855f, 210.f },
	Leather = { Frame, .863f, .902f, 110.f }, Clay = { Frame, .909f, .934f, 60.f },
	Red = { Cloth, .015f, .110f, 250.f }, Ochre = { Cloth, .150f, .225f, 250.f }, Cream = { Cloth, .275f, .345f, 250.f }, Teal = { Cloth, .385f, .428f, 250.f },
	Masonry = { Stone, 0.f, 1.f, 100.f }, Glow = { Ember, 0.f, 1.f, 100.f };

const FTint White(.98f, .98f, .98f), Oil(.56f, .43f, .32f), OilDark(.50f, .38f, .29f), Faded(.84f, .80f, .74f), Dull(.72f, .70f, .68f), Sand(.46f, .36f, .21f), Lamp(.85f, .40f, .10f);

enum class EShape : uint8 { Box, Round };
enum class EStops : uint8 { Everything, Camera, NotCamera };
/** Round pieces use HalfX as their radius. Their lower cap is buried, so only the top is domed. */
struct FSolid { EShape Shape; EStops Stops; float X, Y, Base, Top, HalfX, HalfY; };
const FSolid Solids[] = {
	{ EShape::Box, EStops::Everything, -3.f, 0.f, 84.f, 228.f, 7.f, 76.f },     // the board
	{ EShape::Box, EStops::Everything, 5.f, 0.f, -30.f, 91.f, 14.f, 76.f },     // woven skirt and ledge
	{ EShape::Round, EStops::NotCamera, -6.f, -70.f, -30.f, 250.f, 6.f, 6.f },  // post on the stash side
	{ EShape::Round, EStops::NotCamera, -6.f, 70.f, -30.f, 292.f, 6.f, 6.f },   // post that carries the banner
	{ EShape::Round, EStops::Everything, 38.f, -62.f, -20.f, 46.f, 15.f, 15.f }, // basket of rolled notices
	{ EShape::Box, EStops::Camera, 0.f, 0.f, 231.f, 256.f, 36.f, 84.f },        // roof
};
/** Where a Seeker reads the board. A little left of the middle, which keeps clear of the stash's own reach. */
const FVector2D Stand(105, 20);
constexpr float SignHeight = 344.f;
// For whoever posts here later. Nothing uses these yet: NpcBeside(44, 122, 12) NpcGreeting(186, 104, 6) are X, Y and a turn from the board's facing.

/** Blocks: middle, half size, turn, dye, wear on the edges. */
struct FBar { const FBand* Band; float X, Y, Z, HalfX, HalfY, HalfZ, Pitch, Yaw, Roll; const FTint* Tint; float Shade, Edge; };
const FBar Bars[] = {
	// five oiled planks, none quite alike
	{ &Warm, -2.0f, 1.f, 106.f, 1.8f, 66.f, 11.5f, 0, 0, .3f, &Oil, .92f, .8f },
	{ &Warm, -1.7f, -1.f, 130.f, 1.8f, 67.f, 11.6f, 0, 0, -.2f, &Oil, 1.08f, .8f },
	{ &Warm, -2.1f, .5f, 154.f, 1.8f, 66.f, 11.6f, 0, 0, .1f, &Oil, .84f, .8f },
	{ &Grey, -1.8f, 0.f, 178.f, 1.8f, 67.f, 11.5f, 0, 0, -.3f, &Oil, 1.16f, .8f },
	{ &Warm, -2.0f, -.5f, 202.f, 1.8f, 66.f, 11.5f, 0, 0, .2f, &Oil, 1.f, .8f },
	{ &Grey, -5.8f, -40.f, 154.f, 1.9f, 5.f, 60.f, 0, 0, 0, &OilDark, 1.2f, .6f },
	{ &Grey, -5.8f, 40.f, 154.f, 1.9f, 5.f, 60.f, 0, 0, 0, &OilDark, 1.2f, .6f },
	// head beam and ledge
	{ &Carved, -1.f, 0.f, 221.f, 4.4f, 79.f, 6.f, 0, 0, 0, &White, .9f, .8f },
	{ &Warm, 5.f, 0.f, 89.f, 13.5f, 75.f, 2.2f, 0, 0, 0, &Oil, 1.12f, .8f },
	{ &Copper, 19.f, 0.f, 88.8f, .7f, 75.5f, 2.7f, 0, 0, 0, &White, .78f, .4f },
	{ &Grey, 10.f, -48.f, 79.f, 7.f, 2.2f, 8.f, 0, 0, 0, &OilDark, 1.2f, .8f },
	{ &Grey, 10.f, 48.f, 79.f, 7.f, 2.2f, 8.f, 0, 0, 0, &OilDark, 1.2f, .8f },
	// woven skirt, a row at a time
	{ &Wicker, -4.f, 0.f, 79.f, 1.5f, 64.f, 7.f, 0, 0, 0, &Faded, .95f, .9f },
	{ &Wicker, -3.6f, 0.f, 65.2f, 1.5f, 64.f, 7.f, 0, 0, 0, &Faded, .86f, .9f },
	{ &Wicker, -4.f, 0.f, 51.4f, 1.5f, 64.f, 7.f, 0, 0, 0, &Faded, .92f, .9f },
	{ &Wicker, -3.6f, 0.f, 37.6f, 1.5f, 64.f, 7.f, 0, 0, 0, &Faded, .82f, .9f },
	{ &Wicker, -4.f, 0.f, 23.8f, 1.5f, 64.f, 7.f, 0, 0, 0, &Faded, .78f, .9f },
	{ &Grey, -4.f, 0.f, 12.f, 3.2f, 67.f, 5.f, 0, 0, 0, &OilDark, 1.2f, .9f },
	// machine hide that mends it: a glazed plate, a beaten patch, and an iron strap down each side
	{ &Enamel, .5f, -35.f, 193.f, .8f, 22.f, 18.f, 0, 0, 3.f, &White, .92f, .5f },
	{ &Copper, .5f, 36.f, 108.f, .7f, 20.f, 12.f, 0, 0, -4.f, &White, .82f, .5f },
	{ &Iron, .6f, -62.f, 154.f, .7f, 2.8f, 60.f, 0, 0, 0, &White, 1.f, .4f },
	{ &Iron, .6f, 62.f, 154.f, .7f, 2.8f, 60.f, 0, 0, 0, &White, 1.f, .4f },
	{ &Leather, 3.8f, -30.f, 221.f, .5f, 2.4f, 6.8f, 0, 0, 0, &White, 1.f, .2f },
	{ &Leather, 3.8f, 30.f, 221.f, .5f, 2.4f, 6.8f, 0, 0, 0, &White, 1.f, .2f },
};

/** Poles and bars. */
struct FRod { const FBand* Band; float AX, AY, AZ, ZX, ZY, ZZ, R0, R1; int32 Sides; const FTint* Tint; float Shade, Bend; };
const FRod Rods[] = {
	{ &Warm, -6, -70, -32, -6, -70, 250, 5.6f, 4.8f, 10, &Oil, .9f, 1.2f },
	{ &Warm, -6, 70, -32, -6, 70, 292, 5.8f, 4.4f, 10, &Oil, .9f, 1.2f },
	{ &Grey, -1.8f, -44, 6, -1.8f, -44, 86, 1.7f, 1.5f, 6, &Dull, .8f, .5f },
	{ &Grey, -1.8f, -15, 6, -1.8f, -14, 86, 1.7f, 1.5f, 6, &Dull, .8f, .5f },
	{ &Grey, -1.8f, 15, 6, -1.8f, 14, 86, 1.7f, 1.5f, 6, &Dull, .8f, .5f },
	{ &Grey, -1.8f, 44, 6, -1.8f, 44, 86, 1.7f, 1.5f, 6, &Dull, .8f, .5f },
	// ridge, rafters and eaves
	{ &Grey, -1, -87, 250, -1, 87, 251, 2.8f, 2.5f, 8, &Dull, 1.f, .8f },
	{ &Grey, 31, -85, 231, 31, 85, 231.5f, 1.9f, 1.8f, 7, &Dull, .9f, .6f },
	{ &Grey, -33, -85, 231, -33, 85, 231.5f, 1.9f, 1.8f, 7, &Dull, .9f, .6f },
	{ &Grey, -3, -56, 250, 34, -56, 230, 1.8f, 1.6f, 6, &Dull, .8f, 0 },
	{ &Grey, -3, 0, 250, 34, 0, 230, 1.8f, 1.6f, 6, &Dull, .8f, 0 },
	{ &Grey, -3, 56, 250, 34, 56, 230, 1.8f, 1.6f, 6, &Dull, .8f, 0 },
	{ &Grey, 1, -56, 250, -36, -56, 230, 1.8f, 1.6f, 6, &Dull, .8f, 0 },
	{ &Grey, 1, 0, 250, -36, 0, 230, 1.8f, 1.6f, 6, &Dull, .8f, 0 },
	{ &Grey, 1, 56, 250, -36, 56, 230, 1.8f, 1.6f, 6, &Dull, .8f, 0 },
	{ &Grey, 2, -77, 206, 29, -77, 230, 1.5f, 1.4f, 6, &Dull, .8f, 0 },
	{ &Grey, 2, 77, 206, 29, 77, 230, 1.5f, 1.4f, 6, &Dull, .8f, 0 },
	// the stand for the crest
	{ &Iron, -1, -12, 246, -1, -18, 268, 1.3f, 1.1f, 6, &White, .9f, 0 },
	{ &Iron, -1, 12, 246, -1, 18, 268, 1.3f, 1.1f, 6, &White, .9f, 0 },
	// the banner's arm
	{ &Grey, -6, 62, 282, -6, 128, 285, 2.3f, 1.9f, 7, &White, .95f, .7f },
	{ &Grey, -6, 72, 254, -6, 102, 282, 1.5f, 1.4f, 6, &White, .85f, 0 },
};

// The hunter's crest: a spearhead standing between two machine's tines. Outlines are Y and Z from the middle of the hoop.
constexpr float CrestX = -1.f, CrestZ = 292.f, HoopRadius = 30.f, ClothRadius = 25.5f;
const FVector2D Tine[] = { { 3, -19 }, { 11, -15.5 }, { 17.5, -7 }, { 18.5, 3 }, { 15, 12 }, { 9.5, 18.5 } };
const float TineThick[] = { 2.3f, 2.5f, 2.3f, 1.8f, 1.2f, .3f };
const FVector2D Barb[] = { { 18, -3 }, { 22.5, 3 }, { 23, 9.5 } };
const float BarbThick[] = { 1.6f, 1.1f, .25f };
/** The spearhead, turned and then flattened: radius and height. */
const FVector2D Blade[] = { { 1.3, -22 }, { 1.3, -9 }, { 2.6, -8 }, { 2.6, -6 }, { 1.5, -5 }, { 6.2, 2 }, { 4.2, 11 }, { .05, 22 } };

/** Roof: two courses a side. Ridge to eave in X, then the heights and how wide the plates are. */
constexpr float RoofRun = 37.f, RoofTop = 255.f, RoofEave = 235.f, RoofHalf = 86.f;
constexpr int32 RoofPlates = 8;

/** Painted signs, without a word of any language. */
enum class EMark : uint8 { None, Jaw, Coil, Horns, Target, Leaf, Tally, Tracks };
/** One sweep of the brush: four points of a curve and the width at each end. One is half the notice's shorter side. Y is to the reader's left. */
struct FStroke { EMark Mark; float Y0, Z0, Y1, Z1, Y2, Z2, Y3, Z3, W0, W1; };
const FStroke Strokes[] = {
	// a trap-jawed machine, teeth and all
	{ EMark::Jaw, -.72f, .02f, -.62f, .78f, .62f, .78f, .72f, .02f, .10f, .10f }, { EMark::Jaw, -.60f, -.26f, -.45f, -.86f, .45f, -.86f, .60f, -.26f, .10f, .10f },
	{ EMark::Jaw, -.52f, .36f, -.50f, .22f, -.47f, .12f, -.42f, .00f, .17f, .02f }, { EMark::Jaw, -.18f, .52f, -.17f, .36f, -.16f, .24f, -.14f, .12f, .17f, .02f },
	{ EMark::Jaw, .18f, .52f, .17f, .36f, .16f, .24f, .14f, .12f, .17f, .02f }, { EMark::Jaw, .52f, .36f, .50f, .22f, .47f, .12f, .42f, .00f, .17f, .02f },
	{ EMark::Jaw, -.32f, -.64f, -.31f, -.50f, -.30f, -.38f, -.28f, -.24f, .17f, .02f }, { EMark::Jaw, 0.f, -.70f, 0.f, -.54f, 0.f, -.42f, 0.f, -.28f, .17f, .02f }, { EMark::Jaw, .32f, -.64f, .31f, -.50f, .30f, -.38f, .28f, -.24f, .17f, .02f },
	// the spring worth bringing home
	{ EMark::Coil, -.55f, .74f, -.2f, .88f, .5f, .74f, .55f, .50f, .06f, .12f }, { EMark::Coil, .55f, .50f, .2f, .28f, -.5f, .42f, -.55f, .18f, .12f, .12f },
	{ EMark::Coil, -.55f, .18f, -.2f, -.02f, .5f, .10f, .55f, -.14f, .12f, .12f }, { EMark::Coil, .55f, -.14f, .2f, -.34f, -.5f, -.22f, -.55f, -.46f, .12f, .12f }, { EMark::Coil, -.55f, -.46f, -.2f, -.72f, .5f, -.56f, .62f, -.86f, .12f, .05f },
	// a bellows-chested bull
	{ EMark::Horns, .16f, .02f, .55f, .00f, .90f, .25f, .74f, .78f, .20f, .03f }, { EMark::Horns, -.16f, .02f, -.55f, .00f, -.90f, .25f, -.74f, .78f, .20f, .03f },
	{ EMark::Horns, .24f, .06f, .26f, -.30f, .12f, -.60f, 0.f, -.74f, .13f, .13f }, { EMark::Horns, -.24f, .06f, -.26f, -.30f, -.12f, -.60f, 0.f, -.74f, .13f, .13f }, { EMark::Horns, -.22f, .08f, -.1f, .16f, .1f, .16f, .22f, .08f, .12f, .12f },
	// strike here
	{ EMark::Target, .05f, .72f, .98f, .70f, .92f, -.72f, .04f, -.70f, .05f, .13f }, { EMark::Target, -.10f, -.68f, -.96f, -.66f, -.92f, .64f, -.14f, .70f, .13f, .05f },
	{ EMark::Target, -.24f, .02f, -.20f, .32f, .22f, .32f, .25f, 0.f, .09f, .09f }, { EMark::Target, .25f, 0.f, .22f, -.32f, -.20f, -.30f, -.24f, .02f, .09f, .09f },
	// something that grows
	{ EMark::Leaf, 0.f, -.86f, .06f, -.3f, -.06f, .3f, .02f, .86f, .09f, .03f }, { EMark::Leaf, .02f, -.36f, .30f, -.30f, .52f, -.06f, .56f, .24f, .15f, .02f }, { EMark::Leaf, -.02f, -.36f, -.30f, -.30f, -.52f, -.06f, -.56f, .24f, .15f, .02f },
	{ EMark::Leaf, 0.f, .08f, .22f, .14f, .36f, .34f, .38f, .60f, .13f, .02f }, { EMark::Leaf, 0.f, .08f, -.22f, .14f, -.36f, .34f, -.38f, .60f, .13f, .02f },
	// how many came back
	{ EMark::Tally, .56f, .62f, .55f, .2f, .57f, -.2f, .54f, -.62f, .13f, .09f }, { EMark::Tally, .20f, .66f, .19f, .2f, .20f, -.2f, .18f, -.60f, .13f, .09f }, { EMark::Tally, -.16f, .60f, -.15f, .2f, -.17f, -.2f, -.16f, -.66f, .13f, .09f }, { EMark::Tally, -.52f, .64f, -.52f, .2f, -.51f, -.2f, -.54f, -.60f, .13f, .09f },
	// three prints, walking away
	{ EMark::Tracks, .30f, -.80f, .34f, -.68f, .34f, -.58f, .28f, -.46f, .26f, .08f }, { EMark::Tracks, -.24f, -.20f, -.20f, -.08f, -.20f, .02f, -.26f, .14f, .26f, .08f }, { EMark::Tracks, .22f, .40f, .26f, .52f, .26f, .62f, .20f, .74f, .26f, .08f },
};
/** Notices, the lowest layer first. Z is the tacked edge. Curl is how far the foot has lifted. Picture takes the loom's hills instead of plain cloth. */
struct FNotice { float Y, Z, Width, Height, Roll, Curl; const FBand* Band; const FTint* Tint; float Shade; EMark Mark; bool bPaleInk, bPicture; };
const FNotice Notices[] = {
	{ -49.f, 181.f, 17.f, 48.f, -2.f, 3.f, &Teal, &White, 1.f, EMark::Tally, true, false },
	{ 45.f, 210.f, 34.f, 25.f, -3.f, .8f, &Cream, &White, 1.f, EMark::None, false, true },
	{ 47.f, 136.f, 24.f, 29.f, -5.f, 4.5f, &Ochre, &White, 1.f, EMark::Tracks, false, false },
	{ -34.f, 207.f, 25.f, 40.f, -3.f, 3.5f, &Ochre, &White, 1.f, EMark::Coil, false, false },
	{ 44.f, 189.f, 30.f, 40.f, 4.f, 3.5f, &Cream, &Faded, 1.1f, EMark::Horns, false, false },
	{ 19.f, 146.f, 23.f, 35.f, -4.f, 4.f, &Red, &White, 1.f, EMark::Leaf, true, false },
	{ -20.f, 153.f, 32.f, 41.f, 3.f, 4.5f, &Cream, &White, .95f, EMark::Target, false, false },
	{ 6.f, 211.f, 42.f, 54.f, 1.5f, 5.f, &Cream, &White, 1.f, EMark::Jaw, false, false },
};

/** Meadow flowers brought in around the feet of it: which mesh, where, how big. Clear of everywhere a person stands. */
struct FBloom { int32 Kind; float X, Y, Scale; }; // 0 daisy, 1 larkspur, 2 buttercup, 3 blades
const FBloom Blooms[] = {
	{ 0, 15, 84, .80f }, { 0, -18, 88, .95f }, { 2, 4, 97, .85f }, { 3, -8, 82, .80f },
	{ 1, -30, 72, .78f }, { 1, -36, 46, .85f }, { 0, -28, 20, .90f }, { 2, -33, -8, .85f }, { 1, -30, -34, .75f }, { 0, -27, -60, .85f }, { 3, -24, 34, .9f }, { 3, -25, -20, .9f },
	{ 2, 24, 62, .60f }, { 0, 23, 45, .55f }, { 3, 21, -30, .55f }, { 2, 20, -42, .55f }, { 0, 12, -86, .65f }, { 3, -10, -84, .8f },
};
/** Flat stones to read it from: middle, half size, turn. */
struct FFlag { float X, Y, HalfX, HalfY, Yaw; };
const FFlag Paving[] = { { 52, 20, 19, 24, 7 }, { 96, 2, 20, 21, -12 }, { 94, 48, 18, 20, 21 }, { 136, 27, 17, 22, 5 } };
const FVector LanternAt(24, -66, 0), LightAt(58, -24, 200);
/** The top of the stash's tall post, for the cord between them: SunreachCamp.cpp's Stash site and its sign post. */
const FVector2D StashSite(-190, -2715), StashPost(-263.9, -2598.9);
constexpr float StashPostTop = 312.f;
// <<< layout

// ---- the town board, in its own frame, and the line of lanterns along the lane
constexpr float TownX = 400.f, TownY = -2060.f, TownYaw = -90.f; // on the sunny side of the lane, between the old gate's spur and the dyer's
const FSolid TownSolids[] = {
	{ EShape::Box, EStops::Everything, -2.f, 0.f, -30.f, 214.f, 9.f, 66.f },
	{ EShape::Round, EStops::NotCamera, -4.f, -66.f, -30.f, 262.f, 6.f, 6.f },
	{ EShape::Round, EStops::NotCamera, -4.f, 66.f, -30.f, 262.f, 6.f, 6.f },
	{ EShape::Round, EStops::Everything, 34.f, -74.f, -20.f, 34.f, 17.f, 17.f }, // the crate of lanterns
};
const FVector2D TownStand(102, 0);
constexpr float TownSign = 300.f;
constexpr double MastTop = 408, LineSag = 46, LanternDrop = 15, LanternEvery = 98; // cm. The lowest lantern still hangs 3 m over the lane

const FTint Ink(.13f, .10f, .085f), Chalk(.97f, .94f, .84f);
// For the plain weave of the swaying cloth
const FTint Rust(.66f, .17f, .10f), Gold(.95f, .62f, .22f), Milk(.98f, .97f, .92f), Lake(.14f, .38f, .46f), Char(.07f, .07f, .08f);

const TCHAR* const Materials[] = {
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopCloth.M_WorkshopCloth"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopStone.M_WorkshopStone"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCloth.M_RelayCloth"), // vertex alpha is how far it sways
	TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"),   // breathes by itself, in the vertex colour
};
static_assert(UE_ARRAY_COUNT(Materials) == StuffCount);
static_assert(UE_ARRAY_COUNT(Tine) == UE_ARRAY_COUNT(TineThick) && UE_ARRAY_COUNT(Barb) == UE_ARRAY_COUNT(BarbThick));

double Ground(const FVector& P) { return ReachTraversal::SurfaceZ(FVector2D(P.X, P.Y)); }

FTransform SiteAt()
{
	return FTransform(FRotator(0, SiteYaw, 0), FVector(SiteX, SiteY, ReachTraversal::SurfaceZ(FVector2D(SiteX, SiteY))));
}

FTransform TownAt()
{
	return FTransform(FRotator(0, TownYaw, 0), FVector(TownX, TownY, ReachTraversal::SurfaceZ(FVector2D(TownX, TownY))));
}

/** A point beside the board in the world, standing on the ground there. */
FVector Standing(const FVector2D& At)
{
	FVector P = SiteAt().TransformPosition(FVector(At, 0));
	P.Z = Ground(P);
	return P;
}

void BuildSolids(ACalyxClearing* Clearing, USceneComponent* Root, const FTransform& Here, TConstArrayView<FSolid> Parts, const TCHAR* Prefix)
{
	const bool bAffectNav = ReachNavigation::IsAuthorityNavWorld(Clearing->GetWorld());
	int32 Count = 0;
	for (const FSolid& S : Parts)
	{
		const FName Name(*FString::Printf(TEXT("%s%d"), Prefix, Count++));
		UShapeComponent* C = nullptr;
		double Middle = (S.Base + S.Top) * 0.5;
		if (S.Shape == EShape::Box)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(Clearing, Name);
			Box->InitBoxExtent(FVector(S.HalfX, S.HalfY, (S.Top - S.Base) * 0.5f));
			C = Box;
		}
		else
		{
			const float Low = S.Base - S.HalfX;
			UCapsuleComponent* Round = NewObject<UCapsuleComponent>(Clearing, Name);
			Round->InitCapsuleSize(S.HalfX, (S.Top - Low) * 0.5f);
			Round->CanCharacterStepUpOn = ECB_No;
			Middle = (Low + S.Top) * 0.5;
			C = Round;
		}
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Static);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		if (S.Stops == EStops::Camera) C->SetCollisionResponseToAllChannels(ECR_Ignore);
		if (S.Stops != EStops::Everything) C->SetCollisionResponseToChannel(ECC_Camera, S.Stops == EStops::Camera ? ECR_Block : ECR_Ignore);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(bAffectNav && S.Stops != EStops::Camera);
		C->SetupAttachment(Root);
		C->SetRelativeLocationAndRotation(Here.TransformPosition(FVector(S.X, S.Y, Middle)), Here.Rotator());
		C->RegisterComponent();
	}
	UE_LOG(LogCalyx, Display, TEXT("%s: %d solids at %s"), Prefix, Count, *Here.GetLocation().ToCompactString());
}

// ---------------------------------------------------------------- the camp's kit, as in SunreachCamp.cpp

FTint Dim(const FTint& C, const float K) { return FTint(FMath::Min(C.R * K, 1.f), FMath::Min(C.G * K, 1.f), FMath::Min(C.B * K, 1.f), C.A); }

struct FPoint
{
	FVector P = FVector::ZeroVector;
	FVector Out = FVector::UpVector;    // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D::ZeroVector;
	FTint C = White;
	FVector N = FVector::ZeroVector;    // zero: worked out from the neighbours
};

/** Collects every piece into one list of triangles per material. */
class FCraft
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FRandomStream Dice{ 907 };
	FTransform At;              // the piece being made, in the world
	double Floor = -1e9;        // things darken a little where they meet this height
	float Damp = .3f;           // the aged stone's moss and stain

	float Roll(const float A, const float B) { return float(Dice.FRandRange(A, B)); }

	void Begin(const FTransform& Where) { Site = Where; At = Site; Floor = Site.GetLocation().Z; }
	/** Measured from the ground under the middle of the board. */
	void Put(const FVector& Where, const FRotator& Turn = FRotator::ZeroRotator) { At = FTransform(Turn, Where) * Site; Floor = Site.GetLocation().Z; }
	/** Standing on the ground under the piece. */
	void Stand(const double X, const double Y, const double Yaw = 0)
	{
		At = FTransform(FRotator(0, Yaw, 0), FVector(X, Y, 0)) * Site;
		FVector P = At.GetLocation();
		P.Z = Floor = Ground(P);
		At.SetLocation(P);
	}
	FVector Local(const FVector& World) const { return At.InverseTransformPosition(World); }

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
			for (int32 J = 0; J <= NV; ++J) Sum[J * Wide] = Sum[J * Wide + NU] = Sum[J * Wide] + Sum[J * Wide + NU];
		const double Flip = Facing < 0 ? -1 : 1;

		FSection& S = Sections[Stuff];
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FPoint& P = Q[K];
				const FVector N = (P.N.IsZero() ? Sum[K] * Flip : P.N).GetSafeNormal(UE_SMALL_NUMBER, P.Out.GetSafeNormal());
				// The normal maps need to know which way U and V run across the surface.
				const FPoint &L = Q[K - (I > 0)], &R = Q[K + (I < NU)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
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
				if (Stuff != Ember && Stuff != Sway) C = Dim(C, FMath::Lerp(.58f, 1.f, FMath::SmoothStep(0.f, 18.f, float(P.P.Z - Floor))));
				S.V.Add({ FVector3f(P.P - Origin()), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, FVector2f(P.UV), C });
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
	void Block(const FBand& B, const FVector& Centre, const FVector& Half, const FTint& Tint, const float Edge = .6f, const FQuat& Turn = FQuat::Identity)
	{
		const double Bevel = FMath::Min3((double)Edge, Half.GetMin() * .45, 6.0);
		const FVector In = Half - FVector(Bevel);
		const int32 Long = Half.X >= Half.Y && Half.X >= Half.Z ? 0 : Half.Y >= Half.Z ? 1 : 2;
		const float U0 = Roll(0, 1), V0 = Roll(0, 1);
		const FTint Worn = Dim(Tint, 1.25f);
		const auto Map = [&](const FVector& P, const int32 Axis)
		{
			if (B.Stuff == Stone) return FVector2D(Damp, V0);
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
					FVector P;
					P[Axis] = Sign * Half[Axis]; P[One] = (I * 2 - 1) * In[One]; P[Two] = (J * 2 - 1) * In[Two];
					return Corner(P, Out, Axis, Tint);
				});
				for (const double Other : { -1., 1. }) // the four edges that run along Axis
				{
					FVector Lean = FVector::ZeroVector;
					Lean[One] = Sign; Lean[Two] = Other;
					Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
					{
						FVector P;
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
				const double A = UE_TWO_PI * (I % Sides) / Sides;
				const FVector Round(FMath::Cos(A), FMath::Sin(A), 0);
				FPoint Q;
				Q.P = Own.TransformPosition(Round * Line[K + J].X + FVector(0, 0, Line[K + J].Y));
				Q.N = Q.Out = Own.TransformVectorNoScale(Round * Ends[J].X + FVector(0, 0, Ends[J].Y));
				Q.UV = B.Stuff == Stone ? FVector2D(Damp, Mossy) : FVector2D(U0 + Turns * I / Sides, B.Hi - Take * J);
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** A round bar along a path. The grain runs along it. */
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
		const double U0 = Roll(0, 1), Room = B.Hi - B.Lo, Take = FMath::Min(UE_TWO_PI * Radius(0) / B.Span, Room), V0 = B.Lo + (Room - Take) * Roll(0, 1);
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = UE_TWO_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		Grid(B.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FPoint Q;
			Q.N = Q.Out = Spoke(I, K);
			Q.P = Path[K] + Q.N * Radius(K);
			Q.UV = B.Stuff == Stone ? FVector2D(Damp, V0) : FVector2D(U0 + Length[K] / B.Span, V0 + Take * I / Sides);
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
				const double A = UE_TWO_PI * (I % Sides) / Sides, R = J * Radius(K);
				FPoint Q;
				Q.N = Q.Out = Out;
				Q.P = Path[K] + Spoke(I, K) * R;
				Q.UV = FVector2D(U0 + FMath::Cos(A) * R * Fit, (B.Lo + B.Hi) * .5 + FMath::Sin(A) * R * Fit);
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
		const FVector Off = X * Roll(-1, 1) + Y * Roll(-1, 1);
		TArray<FVector> Path;
		TArray<double> Radii;
		for (int32 K = 0; K <= 6; ++K)
		{
			const double T = K / 6.;
			Path.Add(FMath::Lerp(A, Z, T) + (Off * FMath::Sin(T * UE_PI) + X * .35 * FMath::Sin(T * 8)) * Bend);
			Radii.Add(FMath::Lerp(R0, R1, T) * (1 + .05 * FMath::Sin(T * 11 + Off.X * 5)));
		}
		Tube(B, Path, Radii, Sides, Tint);
	}

	/** Cord wound round a joint. */
	void Coil(const FVector& Centre, const FVector& Axis, const double Radius, const int32 Turns, const double Thick = .9, const FBand& B = Rope, const FTint& Tint = White)
	{
		FVector X, Y;
		const FVector D = Axis.GetSafeNormal();
		D.FindBestAxisVectors(X, Y);
		TArray<FVector> Path;
		for (int32 K = 0; K <= Turns * 10; ++K)
		{
			const double A = UE_TWO_PI * K / 10;
			Path.Add(Centre + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * Radius + D * Thick * 1.9 * (K / 10. - Turns * .5));
		}
		Tube(B, Path, { Thick }, 5, Tint, false);
	}


	/** A cloth on a pole's arm, hung from the local origin and facing +X. Shapes are sewn to both sides: centimetres, Z down from the top. */
	struct FShape { TArray<FVector2D> Outline; FTint C; };
	void Banner(const double Width, const double Height, const FTint& Field, const TArray<FShape>& Sign)
	{
		const double Trim = 15;
		const auto Hang = [&](const double Y, const double Z, const double Lift)
		{
			const double Down = FMath::Clamp(-Z / Height, 0., 1.3);
			FPoint Q;
			// Everything sewn on shares the field's normal and sway, so the layers move as one.
			Q.P = FVector(1.7 * Down * FMath::Sin(Y * .115 + Z * .045) + Lift, Y * (1 - .05 * Down), Z);
			Q.N = Q.Out = FVector::ForwardVector;
			Q.C.A = float(.30 * Down);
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
		const int32 Tassels = FMath::RoundToInt32(Width / 8);
		for (int32 K = 0; K < Tassels; ++K)
			Grid(Sway, 1, 3, false, [&](const int32 I, const int32 J)
			{
				const double Y = Width * ((K + .5) / Tassels - .5), Z = -Height + 1 - 3.2 * J;
				FPoint Q = Dyed(Hang(Y + (I - .5) * (3.4 - .8 * FMath::Abs(J - 1.)), Z, .2), K & 1 ? Gold : Rust);
				Q.UV = Weave(Y + I * 2, Z + 30);
				return Q;
			});
		for (const double Face : { -.9, .9 })
			for (const FShape& S : Sign)
			{
				FVector2D Middle = FVector2D::ZeroVector;
				for (const FVector2D& P : S.Outline) Middle += P / S.Outline.Num();
				const int32 Num = S.Outline.Num();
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
	void Garland(const FVector& A, const FVector& Z, const double Sag, const int32 Flags)
	{
		At = FTransform::Identity;
		Floor = -1e9;
		const auto Along = [&](const double T) { return FMath::Lerp(A, Z, T) - FVector(0, 0, Sag * 4 * T * (1 - T)); };
		TArray<FVector> Path;
		for (int32 K = 0; K <= 14; ++K) Path.Add(Along(K / 14.));
		Tube(Rope, Path, { .55 }, 5, White, false);
		const FTint Dyes[] = { Gold, Milk, Lake, Rust };
		const FVector Out = FVector::CrossProduct(FVector::UpVector, Z - A).GetSafeNormal();
		for (int32 F = 0; F < Flags; ++F)
		{
			const double T0 = (F + 1.) / (Flags + 1), Half = 7.5 / (Z - A).Size(), Tall = Roll(17, 23), U0 = .702 + .03 * (F % 2), V0 = Roll(.715f, .80f);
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

	/** What the meshes are measured from, in the world. */
	FVector Origin() const { return Site.GetLocation(); }

private:
	FTransform Site;
};

// ---------------------------------------------------------------- the board

/** A domed stud facing the reader. */
void Stud(FCraft& M, const FVector& At, const double R, const FBand& B, const FTint& Tint)
{
	static const FQuat Facing = FRotationMatrix::MakeFromZ(FVector::ForwardVector).ToQuat();
	M.Lathe(B, { { R, -.5 }, { R, .15 * R }, { R * .6, R * .5 }, { .02, R * .62 } }, 7, Tint, FTransform(Facing, At));
}

void MakeFrame(FCraft& M)
{
	for (const FBar& B : Bars)
		M.Block(*B.Band, FVector(B.X, B.Y, B.Z), FVector(B.HalfX, B.HalfY, B.HalfZ), Dim(*B.Tint, B.Shade), B.Edge, FRotator(B.Pitch, B.Yaw, B.Roll).Quaternion());
	for (const FRod& R : Rods)
		M.Pole(*R.Band, FVector(R.AX, R.AY, R.AZ), FVector(R.ZX, R.ZY, R.ZZ), R.R0, R.R1, R.Sides, Dim(*R.Tint, R.Shade), R.Bend);

	// What holds it together: studs down the straps and round the patches, cord at every joint
	for (const double Y : { -62., 62. })
		for (const double Z : { 106., 130., 154., 178., 202. }) Stud(M, FVector(1.3, Y, Z), 1.3, Iron, White);
	for (const double Y : { -1., 1. })
		for (const double Z : { -1., 1. })
		{
			Stud(M, FVector(1.3, -35 + Y * 19.5, 193 + Z * 15.5 - Y * 1.1), 1.1, Copper, White);
			Stud(M, FVector(1.2, 36 + Y * 17.5, 108 + Z * 9.5 + Y * 1.2), 1.0, Iron, White);
		}
	for (const double Y : { -30., 30. })
		for (const double Z : { 217., 225. }) Stud(M, FVector(4.3, Y, Z), .9, Copper, White);
	for (const double Y : { -70., 70. })
	{
		M.Coil(FVector(-6, Y, 221), FVector::UpVector, 6.3, 5);
		M.Coil(FVector(-6, Y, 89), FVector::UpVector, 6.6, 3);
		for (const double X : { -33., 31. }) M.Coil(FVector(X, Y * .8, 231), FVector::RightVector, 2.9, 3, .6);
	}
	M.Coil(FVector(-6, 70, 282), FVector::UpVector, 5.5, 5);
	M.Coil(FVector(-6, 70, 255), FVector::UpVector, 5.6, 3);
	M.Lathe(Copper, { { 4.3, 289 }, { 5.2, 292 }, { 4.2, 297 }, { .05, 306 } }, 10, White, FTransform(FVector(-6, 70, 0)));

	// Packed stone round the posts
	for (const double Y : { -70., 70. })
		for (int32 K = 0; K < 3; ++K)
		{
			const double Turn = 120 * K + (Y > 0 ? 80 : 40);
			M.Damp = M.Roll(.15f, .34f);
			M.Block(Masonry, FVector(-6, Y, 1) + FRotator(0, Turn, 0).RotateVector(FVector(11, 0, 0)), FVector(6, 8, 6), Dim(Sand, M.Roll(.7f, 1.f)), 2, FRotator(0, Turn + 4, 8).Quaternion());
		}
}

/** Shakes of weathered oak between plates off old machines. The seams fall in different places on each course. */
void MakeRoof(FCraft& M)
{
	const double Long = FMath::Sqrt(FMath::Square(RoofRun) + FMath::Square(RoofTop - RoofEave));
	for (const double Side : { -1., 1. })
	{
		const FVector Out = FVector(Side * (RoofTop - RoofEave), 0, RoofRun) / Long, Fall = FVector(Side * RoofRun, 0, RoofEave - RoofTop) / Long;
		for (int32 Course = 0; Course < 2; ++Course) // the eave, then the course that laps over it
			for (int32 K = 0; K < RoofPlates; ++K)
			{
				const double Wide = 2. * RoofHalf / RoofPlates, Slip = Course ? 0 : M.Roll(-1.2f, 1.6f);
				const double Y = -RoofHalf + Wide * (K + .5);
				const int32 Pick = (K * 3 + Course * 2 + (Side > 0 ? 0 : 1)) % 7;
				const FBand& B = Pick == 1 || Pick == 4 ? Enamel : Pick == 2 ? Copper : Pick == 5 ? Warm : Grey;
				const FTint Tint = Dim(&B == &Grey ? Dull : White, M.Roll(.78f, 1.f));
				M.Block(B, FVector(0, Y, RoofTop) + Fall * (Long * (Course ? .27 : .74) + Slip) + Out * (Course ? 1.9 : .2), FVector(12.4, Wide / 2 - (Course ? .2 : .5), .9), Tint, .5f,
					FQuat(Out, M.Roll(-.02f, .02f)) * FRotationMatrix::MakeFromZY(Out, FVector::RightVector).ToQuat());
			}
	}
	M.Block(Copper, FVector(0, 0, RoofTop + 2.6), FVector(4.6, RoofHalf + 1.5, 1.), Dim(White, .84f), .6f);
	for (const double Y : { -60., -20., 20., 60. }) M.Block(Leather, FVector(0, Y, RoofTop + 3.1), FVector(5.2, 2.2, 1.), White, .4f);
}

/** The crest stands over the ridge with nothing behind it. The late sun is at its back, so the cloth glows and the iron stays dark. */
void MakeCrest(FCraft& M)
{
	M.Put(FVector(CrestX, 0, CrestZ));
	TArray<FVector> Rim;
	for (int32 K = 0; K <= 32; ++K) { const double A = UE_TWO_PI * (K % 32) / 32 - UE_HALF_PI; Rim.Add(FVector(0, FMath::Cos(A), FMath::Sin(A)) * HoopRadius); }
	M.Tube(Warm, Rim, { 1.9 }, 8, Dim(Oil, 1.15f), false);
	constexpr int32 Ties = 16;
	const auto Edge = [](const int32 I) { return I & 1 ? .945 : 1.; }; // drawn in between one lace and the next
	M.Grid(Cloth, Ties * 2, 3, true, [&](const int32 I, const int32 J)
	{
		const double A = UE_TWO_PI * (I % (Ties * 2)) / (Ties * 2), R = ClothRadius * Edge(I) * J / 3;
		FPoint Q;
		Q.P = FVector(0, R * FMath::Cos(A), R * FMath::Sin(A));
		Q.N = Q.Out = FVector::ForwardVector;
		Q.UV = FVector2D(.32 - Q.P.Y / 340, .3125 - Q.P.Z / 680); // the plain linen between two woven bars
		Q.C = Dim(White, J == 3 ? .8f : 1.f);
		return Q;
	});
	for (int32 K = 0; K < Ties; ++K)
	{
		const FVector D(0, FMath::Cos(UE_TWO_PI * K / Ties), FMath::Sin(UE_TWO_PI * K / Ties));
		M.Pole(Rope, D * (ClothRadius - 1.4), D * HoopRadius, .45, .45, 5, White);
		if (K % 4 == 2) M.Coil(D * HoopRadius, FVector::CrossProduct(FVector::ForwardVector, D), 2.3, 4, .5, Leather);
	}
	for (const double Side : { -1., 1. })
	{
		TArray<FVector> Path;
		TArray<double> Radii;
		for (const FVector2D& P : Tine) Path.Add(FVector(0, P.X * Side, P.Y));
		for (const float R : TineThick) Radii.Add(R);
		M.Tube(Iron, Path, Radii, 8, Dim(White, .8f));
		Path.Reset();
		Radii.Reset();
		for (const FVector2D& P : Barb) Path.Add(FVector(0, P.X * Side, P.Y));
		for (const float R : BarbThick) Radii.Add(R);
		M.Tube(Iron, Path, Radii, 7, Dim(White, .8f));
	}
	TArray<FVector2D> Line;
	for (const FVector2D& P : Blade) Line.Add(P);
	M.Lathe(Copper, Line, 12, Dim(White, .85f), FTransform(FQuat::Identity, FVector::ZeroVector, FVector(.42, 1, 1)));
	M.Pole(Iron, FVector(0, 0, -HoopRadius), FVector(0, 0, -8), 1.3, 1.2, 7, White);
	M.Coil(FVector(0, 0, -18.5), FVector::UpVector, 3.4, 4, .6, Leather);
	M.Put(FVector::ZeroVector);
}

/** Where a point of a notice lies. Y and Z are centimetres from the middle of its tacked edge, before it is turned. */
FVector OnNotice(const FNotice& N, const int32 Layer, const double Y, const double Z, const double Lift)
{
	const double Down = FMath::Clamp(-Z / N.Height, 0., 1.), Across = 2 * Y / N.Width, A = FMath::DegreesToRadians(N.Roll), C = FMath::Cos(A), S = FMath::Sin(A);
	const double Off = 1.9 + .5 * Layer + N.Curl * Down * Down * (.35 + .65 * Down) * (.75 + .25 * Across * Across) + .12 * FMath::Sin(Y * .31 + Layer) * Down;
	return FVector(Off + Lift, N.Y + Y * C + Z * S, N.Z - Y * S + Z * C);
}

void MakeNotices(FCraft& M)
{
	int32 Layer = 0;
	for (const FNotice& N : Notices)
	{
		const double Middle = Layer & 1 || N.Width > 36 ? .545 : .32, Tall = FMath::Min(double(N.Band->Hi - N.Band->Lo), N.Height / 500.); // between the cloth's woven bars
		float Torn[7];
		for (float& T : Torn) T = M.Roll(-1.3f, .5f);
		M.Grid(Cloth, 6, 8, false, [&](const int32 I, const int32 J)
		{
			const double Y = N.Width * (.5 - I / 6.), T = J / 8.;
			FPoint Q;
			Q.P = OnNotice(N, Layer, Y, -N.Height * T + (J == 8 ? Torn[I] : 0), 0);
			Q.Out = FVector::ForwardVector;
			Q.UV = N.bPicture ? FVector2D(.18 - .32 * Y / N.Width, FMath::Lerp(.702, .811, T)) : FVector2D(Middle - Y / 250, N.Band->Lo + Tall * T);
			Q.C = Dim(*N.Tint, N.Shade * (I == 0 || I == 6 || J == 8 ? .86f : 1.f)); // handled edges
			return Q;
		});
		const double Unit = FMath::Min(N.Width, N.Height) * .48;
		for (const FStroke& S : Strokes)
		{
			if (S.Mark != N.Mark) continue;
			const FVector2D P[] = { { S.Y0, S.Z0 }, { S.Y1, S.Z1 }, { S.Y2, S.Z2 }, { S.Y3, S.Z3 } };
			M.Grid(Cloth, 2, 10, false, [&](const int32 I, const int32 J)
			{
				const double T = J / 10., O = 1 - T;
				const FVector2D At = P[0] * (O * O * O) + P[1] * (3 * O * O * T) + P[2] * (3 * O * T * T) + P[3] * (T * T * T);
				const FVector2D Way = ((P[1] - P[0]) * (O * O) + (P[2] - P[1]) * (2 * O * T) + (P[3] - P[2]) * (T * T)).GetSafeNormal();
				const double Press = J == 0 || J == 10 ? .55 : 1 + .10 * FMath::Sin(J * 2.3 + S.Y0 * 9), Width = FMath::Lerp(S.W0, S.W1, float(T)) * Press; // a loaded brush
				const FVector2D On = (At + FVector2D(-Way.Y, Way.X) * (Width * .5 * (I - 1))) * Unit;
				FPoint Q;
				Q.P = OnNotice(N, Layer, On.X, On.Y - N.Height * .5, .24);
				Q.Out = FVector::ForwardVector;
				Q.UV = FVector2D(.545 - On.X / 250, .31 - On.Y / 500);
				Q.C = N.bPaleInk ? Chalk : Ink;
				return Q;
			});
		}
		for (const double Side : { -1., 1. }) Stud(M, OnNotice(N, Layer, Side * N.Width * .42, -2.2, .25), .95, Side * N.Roll > 0 ? Copper : Iron, White);
		++Layer;
	}
}

/** Small things people left: what you need to post a notice, and proof of a few that were answered. */
void MakeLeavings(FCraft& M)
{
	// On the ledge
	const double Top = 91.2;
	M.Lathe(Clay, { { 3.4, 0 }, { 4.6, 2 }, { 4.7, 5 }, { 3, 7.4 }, { 3.5, 8.6 }, { 2.8, 8.6 }, { 2.4, 6.8 } }, 12, FTint(.72f, .62f, .55f), FTransform(FVector(11, -50, Top)));
	M.Lathe(Clay, { { 2.6, 7 }, { .05, 7 } }, 10, FTint(.05f, .04f, .04f), FTransform(FVector(11, -50, Top)));
	M.Pole(Warm, FVector(11, -49, Top + 4), FVector(8, -43, Top + 17), .55, .35, 6, White); // the brush
	M.Lathe(Copper, { { 2.6, 0 }, { 5, 1.6 }, { 6.2, 4.4 }, { 5.7, 4.4 }, { 4.4, 2 }, { .05, 1.4 } }, 14, Dim(White, .85f), FTransform(FVector(12, -32, Top)));
	for (int32 K = 0; K < 9; ++K) // tacks in the bowl
		M.Block(Iron, FVector(12 + 2.9 * FMath::Cos(K * 2.4), -32 + 2.9 * FMath::Sin(K * 2.4), Top + 2.9), FVector(.9, .35, .3), White, .1f, FRotator(M.Roll(-30, 30), M.Roll(0, 360), 0).Quaternion());
	const auto Rolled = [&M](const FBand& B, const FVector& A, const FVector& Z, const double R)
	{
		M.Tube(B, { A, FMath::Lerp(A, Z, .5), Z }, { R * .96, R, R * .97 }, 10, White);
		M.Coil(FMath::Lerp(A, Z, .5), Z - A, R + .3, 2, .4, Leather);
	};
	Rolled(Cream, FVector(10, -8, Top + 2.6), FVector(12, 17, Top + 2.6), 2.6);
	Rolled(Ochre, FVector(15, -5, Top + 2.1), FVector(16, 15, Top + 2.1), 2.1);
	Rolled(Teal, FVector(13, -3, Top + 6.3), FVector(13.6, 16, Top + 6.3), 2.1);
	M.Coil(FVector(12, 50, Top + 4.9), FVector(.25, 1, 0), 4, 5, .9, Wire); // a jaw spring, brought in

	// Tokens on a cord, one for each hunt that is done
	M.Tube(Rope, { { -.4, 70, 212 }, { .8, 70, 196 }, { .8, 70.6, 150 } }, { .5 }, 5, White, false);
	const FQuat Facing = FRotationMatrix::MakeFromZ(FVector::ForwardVector).ToQuat();
	int32 Count = 0;
	for (const double Z : { 196., 185., 174.5, 163., 152. })
	{
		const double R = 4.6 - .35 * (Count % 3);
		M.Lathe(Count % 3 == 1 ? Enamel : Copper, { { R, 0 }, { R, .9 }, { R * .78, 1.5 }, { R * .3, 1.2 }, { .05, 1.2 } }, 12, Count % 3 == 1 ? FTint(.45f, .80f, .76f) : White, FTransform(Facing, FVector(1, 70.2, Z)));
		++Count;
	}

	// The basket, with what has been taken down
	M.Put(FVector(38, -62, 0));
	M.Lathe(Wicker, { { 11, -6 }, { 12.4, 2 }, { 14.4, 14 }, { 14.8, 26 }, { 13.8, 34 } }, 16, White);
	M.Lathe(Rope, { { 13.6, 33 }, { 15.2, 34.4 }, { 14.2, 36.4 }, { 12.4, 35.4 }, { 12, 26 } }, 16, White);
	M.Lathe(Wicker, { { 12.4, 27 }, { .05, 28 } }, 12, Dim(White, .3f));
	Rolled(Cream, FVector(-4, -3, 16), FVector(-8, -6, 58), 2.7);
	Rolled(Red, FVector(4, -4, 16), FVector(9, -7, 53), 2.4);
	Rolled(Cream, FVector(0, 4, 16), FVector(-1, 9, 62), 2.6);
	Rolled(Ochre, FVector(5, 3, 16), FVector(10, 6, 49), 2.3);

	// The lantern under the eave
	M.Put(LanternAt);
	M.Tube(Rope, { { 2, 0, 231 }, { 0, 0, 222 }, { 0, 0, 212 } }, { .6 }, 5, White, false);
	M.Lathe(Copper, { { 8, 199 }, { 8.4, 200 }, { 5, 205 }, { 1.6, 208 }, { 1.4, 212 }, { .05, 213 } }, 12, White);
	M.Lathe(Glow, { { .05, 183 }, { 4.6, 183 }, { 5.2, 190 }, { 4.4, 199 } }, 12, Lamp);
	M.Lathe(Copper, { { .05, 178 }, { 6.4, 179 }, { 7, 181.5 }, { 6, 183 }, { .05, 183.2 } }, 12, White);
	for (int32 K = 0; K < 4; ++K) { const FVector D = FRotator(0, 90 * K + 45, 0).Vector() * 6.2; M.Pole(Iron, D + FVector(0, 0, 182), D + FVector(0, 0, 200), .5, .5, 5, White); }

	for (const FFlag& F : Paving)
	{
		M.Stand(F.X, F.Y, F.Yaw);
		M.Floor = -1e9; // in the open, so not darkened
		M.Damp = M.Roll(.08f, .22f);
		M.Block(Masonry, FVector(0, 0, -2.6), FVector(F.HalfX, F.HalfY, 4), Dim(Sand, M.Roll(.9f, 1.15f)), 2.2f);
	}
}

/** The same crest in cloth, for anyone coming along the camp from the other side. */
void MakeCloths(FCraft& M)
{
	M.Put(FVector(-6, 105, 281));
	for (const double Y : { -15., -5., 5., 15. }) M.Coil(FVector(0, Y, 1.6 + Y * .05), FVector::RightVector, 2.5, 1, .5);
	TArray<FCraft::FShape> Sign;
	constexpr double Size = .62, Middle = -37;
	const auto Ribbon = [&](const TConstArrayView<FVector2D> Line, const TConstArrayView<float> Thick, const double Side)
	{
		for (int32 K = 0; K + 1 < Line.Num(); ++K)
		{
			const FVector2D A = Line[K] * Size, B = Line[K + 1] * Size, D = (B - A).GetSafeNormal(), Over = D * .4, Wide(-D.Y * 1.15, D.X * 1.15);
			TArray<FVector2D> Outline;
			for (const FVector2D& P : { A - Over + Wide * Thick[K], B + Over + Wide * Thick[K + 1], B + Over - Wide * Thick[K + 1], A - Over - Wide * Thick[K] }) Outline.Add(FVector2D(P.X * Side, P.Y + Middle));
			Sign.Add({ Outline, Char });
		}
	};
	for (const double Side : { -1., 1. }) { Ribbon(Tine, TineThick, Side); Ribbon(Barb, BarbThick, Side); }
	Sign.Add({ { { 0, Middle + 14 }, { -4, Middle + 1.5 }, { -1, Middle - 3.5 }, { 1, Middle - 3.5 }, { 4, Middle + 1.5 } }, Rust });
	Sign.Add({ { { -.9, Middle - 3 }, { .9, Middle - 3 }, { .9, Middle - 15 }, { -.9, Middle - 15 } }, Rust });
	M.Banner(36, 84, Gold, Sign);

	// A cord of flags to the stash's own post, so the two belong together
	const FVector Post(StashPost, ReachTraversal::SurfaceZ(StashSite) + StashPostTop);
	M.Garland(Post, SiteAt().TransformPosition(FVector(-1, -86, 252)), 9, 3);
}

// ---------------------------------------------------------------- the town board and the lanterns

/** Hangs by its ring from the local origin: a copper cap, four iron bars round an amber glass, and a copper foot. */
void MakeLantern(FCraft& M, const double Size, const bool bLit)
{
	const auto Scaled = [Size](TArray<FVector2D> Line) { for (FVector2D& P : Line) P *= Size; return Line; };
	M.Lathe(Copper, Scaled({ { 8, -16 }, { 8.4, -15 }, { 5, -10 }, { 1.6, -7 }, { 1.4, -3 }, { .05, -2 } }), 10, White);
	M.Lathe(Glow, Scaled({ { .05, -32 }, { 4.9, -32 }, { 5.9, -25 }, { 4.9, -16 } }), 10, bLit ? Dim(Lamp, 1.15f) : FTint(.030f, .022f, .014f));
	M.Lathe(Copper, Scaled({ { .05, -37 }, { 6.4, -36 }, { 7, -33.5 }, { 6, -32 }, { .05, -31.8 } }), 10, White);
	for (int32 K = 0; K < 4; ++K)
	{
		const FVector D = FRotator(0, 90 * K + 45, 0).Vector() * 6.3 * Size;
		M.Pole(Iron, D + FVector(0, 0, -33 * Size), D + FVector(0, 0, -15 * Size), .5 * Size, .5 * Size, 4, White);
	}
}

/** Two posts, four planks, the drawing of the work on linen, a tally of copper tokens, and the first lanterns waiting in a crate. */
void MakeTownBoard(FCraft& M)
{
	for (const double Y : { -66., 66. })
	{
		M.Pole(Warm, FVector(-4, Y, -32), FVector(-4, Y, 262), 5.6, 4.6, 10, Dim(Oil, .95f), 1.1);
		M.Coil(FVector(-4, Y, 208), FVector::UpVector, 6.1, 5);
		M.Coil(FVector(-4, Y, 74), FVector::UpVector, 6.5, 3);
		M.Lathe(Copper, { { 4.6, 258 }, { 5.6, 262 }, { 4.4, 267 }, { .05, 274 } }, 10, White, FTransform(FVector(-4, Y, 0)));
		for (int32 K = 0; K < 3; ++K) // packed stone round its foot
		{
			const double Turn = 120 * K + (Y > 0 ? 70 : 25);
			M.Damp = M.Roll(.15f, .34f);
			M.Block(Masonry, FVector(-4, Y, 1) + FRotator(0, Turn, 0).RotateVector(FVector(11, 0, 0)), FVector(6, 8, 6), Dim(Sand, M.Roll(.7f, 1.f)), 2, FRotator(0, Turn + 4, 8).Quaternion());
		}
	}
	const float Shade[] = { .96f, 1.12f, .88f, 1.04f };
	for (int32 K = 0; K < 4; ++K) M.Block(K == 1 ? Grey : Warm, FVector(-.4 - .3 * (K & 1), (K & 1) ? 1. : -.8, 98 + 27.4 * K), FVector(1.9, 63, 13.2), Dim(Oil, Shade[K]), .8f, FRotator(0, 0, K & 1 ? .25 : -.2).Quaternion());
	M.Block(Carved, FVector(0, 0, 202), FVector(4.6, 74, 6.4), Dim(White, .92f), .8f);
	M.Block(Warm, FVector(8, 0, 78), FVector(13, 68, 2.2), Dim(Oil, 1.1f), .8f);
	M.Block(Copper, FVector(21.4, 0, 77.8), FVector(.7, 68.4, 2.7), Dim(White, .8f), .4f);
	for (const double Y : { -44., 44. })
	{
		M.Block(Grey, FVector(9, Y, 68), FVector(8, 2.2, 8), Dim(OilDark, 1.2f), .8f);
		M.Block(Iron, FVector(2, Y * 1.28, 139), FVector(.7, 2.6, 52), White, .4f);
		for (const double Z : { 98., 125., 152., 180. }) Stud(M, FVector(2.8, Y * 1.28, Z), 1.3, Iron, White);
	}

	// The drawing: two posts, the line between them, and five lanterns on it. Painted straight on the linen
	const double Wide = 74, Tall = 62, Mid = 148;
	const auto OnCloth = [&](const double Y, const double Z, const double Lift)
	{
		const double Down = FMath::Clamp(.5 - Z / Tall, 0., 1.);
		return FVector(2.1 + 2.6 * Down * Down * Down + .18 * FMath::Sin(Y * .2) * Down + Lift, Y - 7, Mid + Z);
	};
	M.Grid(Cloth, 8, 8, false, [&](const int32 I, const int32 J)
	{
		FPoint Q;
		const double Y = Wide * (.5 - I / 8.), Z = Tall * (.5 - J / 8.);
		Q.P = OnCloth(Y, Z, 0);
		Q.Out = FVector::ForwardVector;
		Q.UV = FVector2D(.545 - Y / 400, .285 + .05 * J / 8.);
		Q.C = Dim(White, I == 0 || I == 8 || J == 8 ? .84f : 1.f);
		return Q;
	});
	const auto Brush = [&](const TArray<FVector2D>& Line, const double Thick, const FTint& Dye)
	{
		M.Grid(Cloth, 2, Line.Num() - 1, false, [&](const int32 I, const int32 J)
		{
			const FVector2D Way = (Line[FMath::Min(J + 1, Line.Num() - 1)] - Line[FMath::Max(J - 1, 0)]).GetSafeNormal();
			const FVector2D On = Line[J] + FVector2D(-Way.Y, Way.X) * Thick * .5 * (I - 1);
			FPoint Q;
			Q.P = OnCloth(On.X, On.Y, .26);
			Q.Out = FVector::ForwardVector;
			Q.UV = FVector2D(.545 - On.X / 400, .31 - On.Y / 800);
			Q.C = Dye;
			return Q;
		});
	};
	const auto Sag = [](const double Y) { return 15 - 11 * (1 - FMath::Square(Y / 29.)); };
	for (const double Y : { -29., 29. }) Brush({ { Y, -24 }, { Y + .4, -6 }, { Y, 19 } }, 2.3, Ink);
	TArray<FVector2D> Cord;
	for (int32 K = 0; K <= 12; ++K) Cord.Add(FVector2D(-29 + 58 * K / 12., Sag(-29 + 58 * K / 12.)));
	Brush(Cord, 1.1, Ink);
	for (const double Y : { -19.5, -9.75, 0., 9.75, 19.5 })
	{
		const double Z = Sag(Y);
		Brush({ { Y, Z }, { Y, Z - 4 } }, .9, Ink);
		Brush({ { Y, Z - 4 }, { Y, Z - 7.5 }, { Y, Z - 11 } }, 5.4, FTint(.90f, .46f, .10f));
		Brush({ { Y - 3.2, Z - 11.4 }, { Y + 3.2, Z - 11.4 } }, 1.1, Ink);
	}
	Brush({ { -33, -24.5 }, { 0, -25.4 }, { 33, -24.2 } }, 1.5, Ink); // the lane
	for (const double Y : { -33., 33. }) Stud(M, OnCloth(Y, Tall * .5 - 2.4, .3), 1.1, Copper, White);
	M.Pole(Warm, OnCloth(-Wide * .5 - 3, Tall * .5, 0), OnCloth(Wide * .5 + 3, Tall * .5, 0), 1.3, 1.2, 7, Oil);

	// The tally beside it: one token for everyone who came with something
	M.Tube(Rope, { { 2.6, 44, 190 }, { 3.2, 44, 150 }, { 3.2, 44.6, 104 } }, { .5 }, 5, White, false);
	const FQuat Facing = FRotationMatrix::MakeFromZ(FVector::ForwardVector).ToQuat();
	for (int32 K = 0; K < 7; ++K)
		M.Lathe(K % 3 == 1 ? Enamel : Copper, { { 4.3, 0 }, { 4.3, .9 }, { 3.3, 1.5 }, { 1.3, 1.2 }, { .05, 1.2 } }, 12, K % 3 == 1 ? FTint(.45f, .80f, .76f) : White, FTransform(Facing, FVector(3.4, 44.2, 180 - 11.2 * K)));

	// On the ledge, a bowl for shards and a few that somebody left
	M.Lathe(Copper, { { 4, 0 }, { 8, 2 }, { 10, 7 }, { 9.3, 7 }, { 7, 2.8 }, { .05, 2 } }, 16, Dim(White, .9f), FTransform(FVector(10, 20, 80.2)));
	for (int32 K = 0; K < 8; ++K)
		M.Block(Iron, FVector(10 + 4.6 * FMath::Cos(K * 2.4), 20 + 4.6 * FMath::Sin(K * 2.4), 84.2), FVector(2.6, 1., .5), FTint(.62f, .80f, .88f), .2f, FRotator(M.Roll(-25, 25), M.Roll(0, 360), 0).Quaternion());

	// A lantern on each end of the beam, lit from the start, so the board can be found
	for (const double Y : { -70., 70. })
	{
		M.Put(FVector(0, 0, 0));
		M.Pole(Iron, FVector(0, Y, 203), FVector(20, Y, 205), 1.2, 1., 6, White);
		M.Tube(Rope, { { 18, Y, 205 }, { 18, Y, 198 } }, { .6 }, 5, White, false);
		M.Put(FVector(18, Y, 200));
		MakeLantern(M, 1.05, true);
	}
	// The crate: what has been made so far, unlit
	M.Put(FVector(34, -74, 0), FRotator(0, 14, 0));
	for (const double Side : { -1., 1. })
		for (const double Z : { 6., 18., 30. })
		{
			M.Block(Grey, FVector(Side * 15, 0, Z), FVector(1.1, 17, 4.6), Dim(Dull, M.Roll(.8f, 1.f)), .5f);
			M.Block(Grey, FVector(0, Side * 17, Z), FVector(15, 1.1, 4.6), Dim(Dull, M.Roll(.8f, 1.f)), .5f);
		}
	M.Block(Grey, FVector(0, 0, 3), FVector(14, 16, 1.5), Dim(Dull, .7f), .4f);
	for (const FVector2D& P : { FVector2D(-6, -8), FVector2D(6, 2), FVector2D(-5, 9) })
	{
		M.Put(FVector(34 + P.X, -74 + P.Y, 46 + P.X * .3), FRotator(0, P.Y * 9, P.X));
		MakeLantern(M, 1., false);
	}
	M.Put(FVector::ZeroVector);
	for (const FFlag& F : { FFlag{ 50, 8, 20, 25, 5 }, FFlag{ 94, -14, 21, 21, -11 }, FFlag{ 92, 32, 18, 20, 18 } })
	{
		M.Stand(F.X, F.Y, F.Yaw);
		M.Floor = -1e9;
		M.Damp = M.Roll(.08f, .22f);
		M.Block(Masonry, FVector(0, 0, -2.6), FVector(F.HalfX, F.HalfY, 4), Dim(Sand, M.Roll(.9f, 1.15f)), 2.2f);
	}
}

/** Where the line is tied: a mast lashed to each of the lane's lamp posts. */
FVector MastAt(const int32 Post)
{
	const FVector2D& P = SunreachTown::Lamps[Post];
	return FVector(P, ReachTraversal::SurfaceZ(P) + MastTop);
}

FVector AlongSpan(const int32 Span, const double T)
{
	return FMath::Lerp(MastAt(Span), MastAt(Span + 1), T) - FVector(0, 0, LineSag * 4 * T * (1 - T));
}

/** One span of the line with its lanterns, and the mast at its near end. The last span brings the last mast too. */
void MakeSpan(FCraft& M, const int32 Span, const bool bLast)
{
	M.Floor = -1e9;
	M.At = FTransform::Identity;
	for (int32 Post = Span; Post <= Span + (bLast ? 1 : 0); ++Post)
	{
		const FVector Top = MastAt(Post), Foot = Top - FVector(0, 0, MastTop - 196);
		M.Pole(Grey, Foot + FVector(6.5, 0, 0), Top + FVector(1.5, 0, 6), 3.4, 2.4, 8, Dim(White, .92f), .8);
		for (const double Z : { 16., 52. }) M.Coil(Foot + FVector(3, 0, Z), FVector::UpVector, 8.6, 5, 1.);
		M.Coil(Top, FVector::UpVector, 3.6, 4, .9);
		M.Lathe(Copper, { { 2.8, 4 }, { 3.6, 7 }, { 2.8, 11 }, { .05, 17 } }, 8, White, FTransform(Top + FVector(1.5, 0, 0)));
	}
	TArray<FVector> Cord;
	for (int32 K = 0; K <= 20; ++K) Cord.Add(AlongSpan(Span, K / 20.));
	M.Tube(Rope, Cord, { .9 }, 5, White, false);
	const double Long = (MastAt(Span + 1) - MastAt(Span)).Size();
	const int32 Count = FMath::Max(2, FMath::RoundToInt32(Long / LanternEvery) - 1);
	for (int32 K = 1; K <= Count; ++K)
	{
		const FVector Hook = AlongSpan(Span, double(K) / (Count + 1));
		const double Drop = LanternDrop + (K & 1 ? 0 : 7);
		M.At = FTransform::Identity;
		M.Tube(Rope, { Hook, Hook - FVector(0, 0, Drop) }, { .5 }, 4, White, false);
		M.At = FTransform(FRotator(0, 37 * K, 0), Hook - FVector(0, 0, Drop - 3));
		MakeLantern(M, 1.45 + .12 * (K % 3), true);
	}
}

// ---------------------------------------------------------------- into the world

UStaticMesh* Assemble(UObject* Owner, const TCHAR* Name, const FCraft& Craft, TConstArrayView<EStuff> Wanted, UMaterialInterface* const (&Skins)[StuffCount])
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
		const FName Slot(*FString::Printf(TEXT("Lodge%d"), int32(S)));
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
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner, Name, RF_Transient);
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

void Dress(UPrimitiveComponent* C, const bool bShadow)
{
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	if (!bShadow) C->SetAffectDistanceFieldLighting(false);
}

void BuildView(ACalyxClearing* Clearing, USceneComponent* Root)
{
	const double Began = FPlatformTime::Seconds();
	int32 Missing = 0;
	UMaterialInterface* Skins[StuffCount] = {};
	for (int32 S = 0; S < StuffCount; ++S)
	{
		Skins[S] = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skins[S]) ++Missing;
	}
	if (Skins[Ember])
	{
		UMaterialInstanceDynamic* Flame = UMaterialInstanceDynamic::Create(Skins[Ember], Clearing);
		Flame->SetScalarParameterValue(TEXT("Glow"), 2.4f);
		Skins[Ember] = Flame;
	}

	FCraft Craft;
	Craft.Begin(SiteAt());
	MakeFrame(Craft);
	MakeRoof(Craft);
	MakeCrest(Craft);
	MakeNotices(Craft);
	MakeLeavings(Craft);
	MakeCloths(Craft);

	const auto Show = [&](const TCHAR* Name, TConstArrayView<EStuff> Wanted, const bool bStill)
	{
		UStaticMesh* Mesh = Assemble(Clearing, Name, Craft, Wanted, Skins);
		if (!Mesh) return;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, bStill);
		if (!bStill)
		{
			C->SetWorldPositionOffsetDisableDistance(3500);
			C->SetCullDistance(9000.f);
		}
		C->SetupAttachment(Root);
		C->SetRelativeLocation(Craft.Origin());
		C->RegisterComponent();
	};
	const EStuff Still[] = { Frame, Cloth, Stone }, Moving[] = { Sway, Ember };
	Show(TEXT("LodgeStill"), Still, true);    // never moves, so its shadows stay cached
	Show(TEXT("LodgeMoving"), Moving, false); // stirs or glows, and casts nothing

	// ---- borrowed: the meadow's own flowers, thicker where nobody mows
	const TCHAR* const Flowers[] = {
		TEXT("/Game/Hunt/Meadow/Meshes/SM_MeadowDaisyA.SM_MeadowDaisyA"), TEXT("/Game/Hunt/Meadow/Meshes/SM_MeadowBellA.SM_MeadowBellA"),
		TEXT("/Game/Hunt/Meadow/Meshes/SM_MeadowButter.SM_MeadowButter"), TEXT("/Game/Hunt/Meadow/Meshes/SM_MeadowBladeA.SM_MeadowBladeA") };
	constexpr int32 Kinds = UE_ARRAY_COUNT(Flowers);
	for (int32 Kind = 0; Kind < Kinds; ++Kind)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Flowers[Kind], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) { ++Missing; continue; }
		TArray<FTransform> Places;
		int32 Turn = 0;
		for (const FBloom& B : Blooms)
		{
			Turn += 47;
			if (B.Kind != Kind) continue;
			Places.Add(FTransform(FRotator(0, 238 + Turn % 110 - 55, 0), Standing(FVector2D(B.X, B.Y)) - FVector(0, 0, 1.5), FVector(B.Scale))); // they face the sun, as the meadow does
		}
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, false);
		C->SetCullDistances(4000, 5600);
		C->SetWorldPositionOffsetDisableDistance(3000);
		C->SetupAttachment(Root);
		C->RegisterComponent();
		C->AddInstances(Places, false);
	}

	// ---- the lantern's warmth on the notices, which face away from the sun. One small light that never changes and casts nothing
	UPointLightComponent* Light = NewObject<UPointLightComponent>(Clearing, TEXT("LodgeLight"));
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(SiteAt().TransformPosition(LightAt));
	Light->SetUseInverseSquaredFalloff(false); // on the sun's scale, like the camp's
	Light->SetLightFalloffExponent(2.f);
	Light->SetIntensity(1.3f);
	Light->SetLightColor(FLinearColor(1.f, .68f, .40f));
	Light->SetAttenuationRadius(250.f);
	Light->SetSourceRadius(18.f);
	Light->SetSpecularScale(.35f);
	Light->SetVolumetricScatteringIntensity(0.f);
	Light->SetCastShadows(false);
	Light->SetAffectGlobalIllumination(false); // without shadows it would leak through the planks
	Light->SetMaxDrawDistance(3200.f);
	Light->SetMaxDistanceFadeRange(900.f);
	Light->RegisterComponent();

	int32 Triangles = 0;
	for (const FCraft::FSection& S : Craft.Sections) Triangles += S.I.Num() / 3;
	UE_LOG(LogCalyx, Display, TEXT("Lodge Board: %d triangles made in %.0f ms"), Triangles, (FPlatformTime::Seconds() - Began) * 1000);
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Lodge Board: %d borrowed assets missing. Run workshop_import.py, relay_import.py and meadow_import.py in the editor."), Missing);
}
}

namespace LodgeBoard
{
void LoadSkins(UMaterialInterface* (&Skins)[StuffCount], ACalyxClearing* Clearing)
{
	for (int32 S = 0; S < StuffCount; ++S) Skins[S] = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Skins[Ember]) return;
	UMaterialInstanceDynamic* Flame = UMaterialInstanceDynamic::Create(Skins[Ember], Clearing);
	Flame->SetScalarParameterValue(TEXT("Glow"), 2.4f);
	Skins[Ember] = Flame;
}

void Place(ACalyxClearing* Clearing, const TCHAR* Name, const FCraft& Craft, UMaterialInterface* (&Skins)[StuffCount], const FName Tag, const float Cull)
{
	const EStuff Still[] = { Frame, Cloth, Stone }, Moving[] = { Sway, Ember };
	for (const bool bStill : { true, false })
	{
		UStaticMesh* Mesh = Assemble(Clearing, *FString::Printf(TEXT("%s%s"), Name, bStill ? TEXT("Still") : TEXT("Glow")), Craft,
			bStill ? TConstArrayView<EStuff>(Still) : TConstArrayView<EStuff>(Moving), Skins);
		if (!Mesh) continue;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		Dress(C, bStill);
		C->SetCullDistance(Cull);
		if (!Tag.IsNone()) C->ComponentTags.Add(Tag);
		C->SetupAttachment(Clearing->GetRootComponent());
		C->SetRelativeLocation(Craft.Origin());
		C->RegisterComponent();
	}
}

/** Small, steady and without shadows, like the board's. The far ones are not drawn at all. */
void Shine(ACalyxClearing* Clearing, const FVector& At, const float Radius, const float Strength, const FName Tag)
{
	UPointLightComponent* Light = NewObject<UPointLightComponent>(Clearing);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(Clearing->GetRootComponent());
	Light->SetRelativeLocation(At);
	Light->SetUseInverseSquaredFalloff(false);
	Light->SetLightFalloffExponent(2.f);
	Light->SetIntensity(Strength);
	Light->SetLightColor(FLinearColor(1.f, .68f, .40f));
	Light->SetAttenuationRadius(Radius);
	Light->SetSourceRadius(18.f);
	Light->SetSpecularScale(.35f);
	Light->SetVolumetricScatteringIntensity(0.f);
	Light->SetCastShadows(false);
	Light->SetAffectGlobalIllumination(false);
	Light->SetMaxDrawDistance(3600.f);
	Light->SetMaxDistanceFadeRange(900.f);
	if (!Tag.IsNone()) Light->ComponentTags.Add(Tag);
	Light->RegisterComponent();
}

const FName LaneTag(TEXT("SunreachLane"));
constexpr int32 Spans = UE_ARRAY_COUNT(SunreachTown::Lamps) - 1;

void HangSpan(ACalyxClearing* Clearing, const int32 Span)
{
	UMaterialInterface* Skins[StuffCount] = {};
	LoadSkins(Skins, Clearing);
	FCraft Craft;
	Craft.Dice.Initialize(1300 + Span);
	Craft.Begin(FTransform(AlongSpan(Span, .5)));
	MakeSpan(Craft, Span, Span == Spans - 1);
	Place(Clearing, *FString::Printf(TEXT("LaneSpan%d"), Span), Craft, Skins, LaneTag, 14000.f);
	Shine(Clearing, AlongSpan(Span, .5) - FVector(0, 0, 70), 430.f, 1.5f, LaneTag);
}

void BuildTownBoard(ACalyxClearing* Clearing)
{
	const double Began = FPlatformTime::Seconds();
	UMaterialInterface* Skins[StuffCount] = {};
	LoadSkins(Skins, Clearing);
	FCraft Craft;
	Craft.Dice.Initialize(411);
	Craft.Begin(TownAt());
	MakeTownBoard(Craft);
	Place(Clearing, TEXT("TownBoard"), Craft, Skins, NAME_None, 9000.f);
	Shine(Clearing, TownAt().TransformPosition(FVector(56, 0, 188)), 250.f, 1.3f, NAME_None);
	int32 Triangles = 0;
	for (const FCraft::FSection& S : Craft.Sections) Triangles += S.I.Num() / 3;
	UE_LOG(LogCalyx, Display, TEXT("Town board: %d triangles made in %.0f ms"), Triangles, (FPlatformTime::Seconds() - Began) * 1000);
}
}

FVector TownBoardStand()
{
	FVector P = LodgeBoard::TownAt().TransformPosition(FVector(LodgeBoard::TownStand, 0));
	P.Z = LodgeBoard::Ground(P);
	return P;
}

FVector TownBoardSign() { return LodgeBoard::TownAt().TransformPosition(FVector(0, 0, LodgeBoard::TownSign)); }

void SetLaneLit(ACalyxClearing* Clearing, const bool bWatched)
{
	// The pawn can hear of it before the ground has begun. BuildLodgeBoard asks again then.
	if (!Clearing || !Clearing->GetRootComponent() || !Clearing->IsActorBeginningPlay() && !Clearing->HasActorBegunPlay()) return;
	if (Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) || Clearing->Tags.Contains(LodgeBoard::LaneTag)) return;
	Clearing->Tags.Add(LodgeBoard::LaneTag);
	UE_LOG(LogCalyx, Display, TEXT("Lanterns over the lane: %s"), bWatched ? TEXT("going up") : TEXT("already lit"));
	for (int32 Span = 0; Span < LodgeBoard::Spans; ++Span)
	{
		if (!bWatched) { LodgeBoard::HangSpan(Clearing, Span); continue; }
		FTimerHandle Later;
		Clearing->GetWorldTimerManager().SetTimer(Later, FTimerDelegate::CreateWeakLambda(Clearing, [Clearing, Span]() { LodgeBoard::HangSpan(Clearing, Span); }), .5f + .7f * Span, false);
	}
}

FVector LodgeBoardStand() { return LodgeBoard::Standing(LodgeBoard::Stand); }
bool LodgeBoardCovers(const FVector2D& Ground)
{
	if (FMath::Abs(Ground.X - LodgeBoard::TownX) < 92. && Ground.Y < LodgeBoard::TownY + 24. && Ground.Y > LodgeBoard::TownY - 135.) return true;
	const double X = Ground.X + 408., Y = Ground.Y + 2616.;
	return FMath::Abs(X * .7431 + Y * .6691 - 60.) < 75. && FMath::Abs(Y * .7431 - X * .6691) < 82.;
}

FVector LodgeBoardSign() { return LodgeBoard::SiteAt().TransformPosition(FVector(0, 0, LodgeBoard::SignHeight)); }

void BuildLodgeBoard(ACalyxClearing* Clearing)
{
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	if (!Root || !Clearing->GetWorld()) return;
	LodgeBoard::BuildSolids(Clearing, Root, LodgeBoard::SiteAt(), LodgeBoard::Solids, TEXT("LodgeSolid"));
	LodgeBoard::BuildSolids(Clearing, Root, LodgeBoard::TownAt(), LodgeBoard::TownSolids, TEXT("TownBoardSolid"));
	if (Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	LodgeBoard::BuildView(Clearing, Root);
	LodgeBoard::BuildTownBoard(Clearing);
	if (UCalyxProfileComponent::TownBuiltIn(Clearing->GetWorld(), CalyxTown::Lanterns)) SetLaneLit(Clearing, false);
}
