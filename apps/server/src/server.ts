import http from 'node:http'
import type { AddressInfo } from 'node:net'
import { Server } from '@colyseus/core'
import { WebSocketTransport } from '@colyseus/ws-transport'
import { buildArena, initPhysics, WORLD_ROOM } from '@calyx/shared'
import { createWorldRoomClass, type WorldRoomConfig } from './rooms/WorldRoom'

export const LOCALHOST = '127.0.0.1'
export const DEFAULT_PORT = 2567

export interface WorldServerOptions {
  port?: number
  greet?: boolean
  registerSignals?: boolean
  room?: Partial<WorldRoomConfig>
}

export interface WorldServerHandle {
  readonly host: typeof LOCALHOST
  readonly port: number
  readonly url: string
  readonly server: Server
  stop(): Promise<void>
}

export function parsePort(value: string | undefined, fallback = DEFAULT_PORT): number {
  if (value === undefined || value.trim() === '') return fallback
  const parsed = Number(value)
  if (!Number.isInteger(parsed) || parsed < 0 || parsed > 65535) {
    throw new Error(`Invalid PORT value: ${value}`)
  }
  return parsed
}

export async function startWorldServer(options: WorldServerOptions = {}): Promise<WorldServerHandle> {
  await initPhysics()
  buildArena()

  const requestedPort = options.port ?? parsePort(process.env.PORT, DEFAULT_PORT)

  const httpServer = http.createServer((req, res) => {
    if (req.method === 'GET' && req.url === '/health') {
      res.writeHead(200, { 'Content-Type': 'application/json' })
      res.end('{"ok":true}')
      return
    }
    res.writeHead(404, { 'Content-Type': 'application/json' })
    res.end('{"error":"not found"}')
  })

  const transport = new WebSocketTransport({
    server: httpServer,
  })

  const gameServer = new Server({
    transport,
    gracefullyShutdown: false,
    greet: options.greet ?? false,
  })

  gameServer.define(WORLD_ROOM, createWorldRoomClass(options.room))

  await gameServer.listen(requestedPort, LOCALHOST)

  const addr = httpServer.address()
  const boundPort =
    addr && typeof addr === 'object' ? (addr as AddressInfo).port : requestedPort

  let stopPromise: Promise<void> | null = null

  const onSignal = () => {
    void stop().finally(() => {
      process.exit(0)
    })
  }

  if (options.registerSignals) {
    process.once('SIGINT', onSignal)
    process.once('SIGTERM', onSignal)
  }

  const stop = (): Promise<void> => {
    if (stopPromise) return stopPromise
    stopPromise = (async () => {
      if (options.registerSignals) {
        process.off('SIGINT', onSignal)
        process.off('SIGTERM', onSignal)
      }
      const closeDone = httpServer.listening
        ? new Promise<void>((resolve) => {
            httpServer.once('close', () => resolve())
          })
        : Promise.resolve()
      await gameServer.gracefullyShutdown(false)
      httpServer.closeIdleConnections?.()
      httpServer.closeAllConnections?.()
      await closeDone
    })()
    return stopPromise
  }

  return {
    host: LOCALHOST,
    port: boundPort,
    url: `ws://${LOCALHOST}:${boundPort}`,
    server: gameServer,
    stop,
  }
}
