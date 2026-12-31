/** The clearing's short traversal challenge. Beacon order is intentionally free. */
export class RelayTrail {
  mask = 0
  collected = 0
  distance = 0
  bearing = 0
  target = -1

  constructor(private readonly beacons: readonly { x: number, z: number }[]) {}

  reset() {
    this.mask = this.collected = this.distance = this.bearing = 0
    this.target = -1
  }

  /** Returns true once for each new contact, including the final one. */
  visit(x: number, z: number) {
    let nearest = Infinity
    let changed = false
    this.target = -1
    for (let i = 0; i < this.beacons.length; i++) {
      const bit = 1 << i
      if (this.mask & bit) continue
      const beacon = this.beacons[i]
      const dx = beacon.x - x
      const dz = beacon.z - z
      const squared = dx * dx + dz * dz
      if (squared <= 2.15 ** 2) {
        this.mask |= bit
        this.collected++
        changed = true
      } else if (squared < nearest) {
        nearest = squared
        this.target = i
        this.bearing = Math.atan2(-dx, -dz)
      }
    }
    this.distance = nearest === Infinity ? 0 : Math.sqrt(nearest)
    return changed
  }

  get complete() {
    return this.collected === this.beacons.length
  }
}
