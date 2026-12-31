import { memo } from 'react'
import { useHudStore } from '../store'
import { TOTAL_RELAYS, clamp, normalizeAngle } from '../types'
import { WayfinderDiamondIcon } from '../icons'

const SPAN = 150
const headings = ['N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW']

// At either end, the adjacent copy supplies the ticks that wrap past north.
// Turning moves a single strip without rebuilding dozens of DOM nodes per tick.
const Scale = memo(function Scale() {
  return Array.from({ length: 109 }, (_, index) => {
    const degrees = index * 5 - 270
    const cardinal = degrees % 45 === 0
    return (
      <span
        key={degrees}
        className="absolute top-0 flex -translate-x-1/2 flex-col items-center"
        style={{ left: (50 + 100 * degrees / SPAN) + '%' }}
      >
        {cardinal && (
          <span className={degrees % 90 === 0
            ? 'calyx-display text-[14px] font-bold text-amber-100'
            : 'text-[10px] font-semibold tracking-widest text-white/90'}>
            {headings[(degrees / 45 + 8) % 8]}
          </span>
        )}
        <span className={degrees % 15 === 0
          ? 'absolute top-6 h-[6px] w-px bg-amber-100/90'
          : 'absolute top-6 h-[3px] w-px bg-white/55'} />
      </span>
    )
  })
})

export function CompassRibbon() {
  const yaw = useHudStore(s => s.yaw)
  const bearing = useHudStore(s => s.targetBearing)
  const collected = useHudStore(s => s.collected)
  // The Three.js camera faces north at zero yaw and west at positive π/2.
  const shift = normalizeAngle(yaw) * 180 / Math.PI
  const relative = normalizeAngle(yaw - bearing) * 180 / Math.PI
  return (
    <div role="region" aria-label="Compass" className="calyx-compass calyx-text-shadow">
      <div className="calyx-compass-mask absolute inset-0 overflow-hidden" aria-hidden="true">
        <div className="absolute inset-x-0 top-6 h-px bg-amber-100/55" />
        <div className="absolute inset-0" style={{ transform: 'translateX(' + shift * 100 / SPAN + '%)' }}>
          <Scale />
        </div>
      </div>
      <svg viewBox="0 0 14 7" className="absolute -top-2 left-1/2 w-3 -translate-x-1/2" aria-hidden="true">
        <path d="M0 0L7 7L14 0L7 2Z" fill="#ffe6a1" />
      </svg>
      {collected < TOTAL_RELAYS && (
        <div className="absolute top-[26px] flex -translate-x-1/2 items-center text-amber-200"
          style={{ left: clamp(50 + 100 * relative / SPAN, 4, 96) + '%' }}>
          {relative < -SPAN / 2 && '‹'}
          <WayfinderDiamondIcon aligned={Math.abs(relative) < 5} className="size-[18px]" />
          {relative > SPAN / 2 && '›'}
        </div>
      )}
    </div>
  )
}
