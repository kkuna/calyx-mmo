import type * as THREE from 'three';
import { buildBelt } from './belt';
import { buildChest } from './chest';
import { buildCloak } from './cloak';
import { SkinnedMeshBuilder } from './geometry';
import { buildGloves } from './gloves';
import { buildGather, buildHair, buildHead, buildHeadForm, buildHeadgear, buildTail } from './head';
import { buildLegs } from './legs';
import { buildShield } from './shield';
import { buildSpear } from './spear';
import { buildBlade, buildBow } from './weapons';

type Builder = (b: SkinnedMeshBuilder) => void;

/** The person beneath the gear. */
const BODY: readonly Builder[] = [buildHead, buildHair];

/** One builder per equipment slot; each depends only on the shared anatomy in `body.ts`. */
const OUTFIT = {
  head: buildHeadgear,
  chest: buildChest,
  gloves: buildGloves,
  legs: buildLegs,
  cloak: buildCloak,
  primary: buildBow,
  secondary: buildBlade,
  kit: buildBelt,
  spear: buildSpear,
  shield: buildShield,
} satisfies Record<string, Builder>;

/**
 * Bakes the Seeker into one skinned, vertex-coloured geometry. With a sculpted head the face and scalp are
 * left out, and only shade the kit that sits against them.
 */
export function buildSeekerBody(sculpted = false): THREE.BufferGeometry {
  const b = new SkinnedMeshBuilder();
  if (sculpted) {
    buildHeadForm(b);
    b.asBackdrop();
    buildGather(b);
    buildTail(b);
  } else for (const build of BODY) build(b);
  for (const build of Object.values(OUTFIT)) build(b);
  return b.build();
}
