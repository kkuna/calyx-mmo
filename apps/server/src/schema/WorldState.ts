import { MapSchema, schema, type SchemaType } from '@colyseus/schema'
import type { MovementState, OutfitBits, Peer } from '@calyx/shared'

export const PeerState = schema({
  id: { type: 'string', default: '' },
  name: { type: 'string', default: '' },
  online: { type: 'boolean', default: true },
  x: { type: 'float32', default: 0 },
  y: { type: 'float32', default: 0 },
  z: { type: 'float32', default: 0 },
  yaw: { type: 'float32', default: 0 },
  speed: { type: 'float32', default: 0 },
  verticalSpeed: { type: 'float32', default: 0 },
  grounded: { type: 'boolean', default: false },
  roll: { type: 'float32', default: -1 },
  stamina: { type: 'float32', default: 100 },
  crown: { type: 'boolean', default: false },
  guards: { type: 'boolean', default: false },
}, 'PeerState')

export type PeerState = SchemaType<typeof PeerState>

export const WorldState = schema({
  tick: { type: 'uint32', default: 0 },
  players: { map: PeerState },
}, 'WorldState')

export type WorldState = SchemaType<typeof WorldState>

// Compile-time check that PeerState structurally satisfies shared Peer.
type AssertAssignable<To, _From extends To> = true
const _peerMatchesContract: AssertAssignable<Peer, PeerState> = true
void _peerMatchesContract

export function createPeerState(
  id: string,
  name: string,
  state: MovementState,
  outfit: OutfitBits,
  online = true,
): PeerState {
  const peer = new PeerState()
  peer.id = id
  peer.name = name
  peer.online = online
  syncPeerState(peer, state, outfit, online)
  return peer
}

export function syncPeerState(
  peer: PeerState,
  state: MovementState,
  outfit: OutfitBits,
  online: boolean,
): void {
  peer.online = online
  peer.x = state.x
  peer.y = state.y
  peer.z = state.z
  peer.yaw = state.yaw
  peer.speed = state.speed
  peer.verticalSpeed = state.verticalSpeed
  peer.grounded = state.grounded
  peer.roll = state.roll
  peer.stamina = state.stamina
  peer.crown = outfit.crown
  peer.guards = outfit.guards
}

export { MapSchema }
