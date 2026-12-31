import assert from 'node:assert/strict'
import { readdirSync, readFileSync } from 'node:fs'
import test from 'node:test'
import { createAudio } from '../src/engine/audio'
import { CreekMix } from '../src/engine/audio/creek'
import {
  AMBIENCE_CREEK_FILE, AMBIENCE_FOREST_FILE, CLOTH_SPECS, IMPACT_HEAVY_SPECS, IMPACT_SOFT_SPECS,
  LAND_WATER_SPECS, STEP_GRASS_SPECS, STEP_STONE_SPECS, STEP_WATER_SPECS,
} from '../src/engine/audio/samples'

test('the local sound library contains each Ogg sample exactly once', () => {
  const directory = new URL('../public/sfx/', import.meta.url)
  const samples = [
    ...STEP_GRASS_SPECS, ...STEP_STONE_SPECS, ...STEP_WATER_SPECS, ...LAND_WATER_SPECS,
    ...IMPACT_HEAVY_SPECS, ...IMPACT_SOFT_SPECS, ...CLOTH_SPECS,
  ]
  const names = samples.map(sample => sample.file)
  names.push(AMBIENCE_FOREST_FILE, AMBIENCE_CREEK_FILE)
  assert.deepEqual(names.sort(), readdirSync(directory).filter(f => f.endsWith('.ogg')).sort())
  for (const name of names) {
    const data = readFileSync(new URL(name, directory))
    assert.equal(data.toString('ascii', 0, 4), 'OggS', name)
  }
})

test('the game stays playable without Web Audio', () => {
  const audio = createAudio({ points: [], halfWidths: [] })
  audio.setActive(true)
  audio.update(1 / 60, 4, true, -1, 0, false)
  audio.footstep(-1, 4, false, true)
  audio.update(1 / 60, 8, false, 0, -3, false)
  audio.relay(false, 0)
  audio.setActive(false)
  audio.dispose()
  audio.dispose()
})

test('the creek is quiet at distance and moves across the stereo field as the player turns', () => {
  const mix = new CreekMix({ points: [{ x: 0, z: -15 }, { x: 0, z: 15 }], halfWidths: [2, 2] })
  mix.sample(-22, 0, 0)
  assert.equal(mix.level, 0)
  mix.sample(-8, 0, 0)
  const distant = mix.level
  assert.ok(mix.pan > 0)
  mix.sample(-8, 0, Math.PI)
  assert.ok(mix.pan < 0)
  mix.sample(0, 0, 0)
  assert.equal(mix.pan, 0)
  assert.ok(mix.level > distant && distant > 0)
  mix.sample(2, 0, 0)
  assert.ok(mix.pan < 0)
})
