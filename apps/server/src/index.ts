import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { DEFAULT_PORT, parsePort, startWorldServer } from './server'

export { DEFAULT_PORT, LOCALHOST, parsePort, startWorldServer, type WorldServerHandle, type WorldServerOptions } from './server'
export { createWorldRoomClass, DEFAULT_WORLD_ROOM_CONFIG, WorldRoom, type WorldRoomConfig } from './rooms/WorldRoom'
export { PeerState, WorldState } from './schema/WorldState'

const isDirectEntry =
  process.argv[1] !== undefined &&
  path.resolve(fileURLToPath(import.meta.url)).toLowerCase() ===
    path.resolve(process.argv[1]).toLowerCase()

if (isDirectEntry) {
  const port = parsePort(process.env.PORT, DEFAULT_PORT)
  startWorldServer({ port, registerSignals: true })
    .then((handle) => {
      console.log(`Calyx world server listening on ${handle.url}`)
    })
    .catch((err: unknown) => {
      console.error('Failed to start Calyx world server:', err)
      process.exit(1)
    })
}
