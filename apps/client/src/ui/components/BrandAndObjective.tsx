import { useHudStore } from '../store'
import { RELAY_GUIDE, TOTAL_RELAYS } from '../types'
import { CalyxCrestIcon, DiamondPip, RelayBeaconIcon } from '../icons'

export function BrandWordmark() {
  return (
    <div className="calyx-text-shadow inline-flex items-center gap-2.5 sm:gap-3">
      <CalyxCrestIcon className="size-9 drop-shadow-md sm:size-11" />
      <div>
        <div className="calyx-display text-[18px] leading-none font-bold tracking-[0.32em] sm:text-[23px]">
          CALYX
        </div>
        <div className="mt-1.5 text-[9px] leading-none font-semibold tracking-[0.22em] text-amber-100 uppercase sm:text-[10px]">
          Emerald Reach
        </div>
      </div>
    </div>
  )
}

export function ObjectiveTracker() {
  const collected = useHudStore(s => s.collected)
  const distance = useHudStore(s => s.distance)
  const area = useHudStore(s => RELAY_GUIDE[s.target]?.area)
  const complete = collected === TOTAL_RELAYS
  return (
    <section aria-label="Current objective" className="calyx-objective calyx-text-shadow">
      <RelayBeaconIcon active={complete} className="size-6" />
      <div>
        <div className="flex items-baseline gap-3 text-xs font-semibold tracking-wide sm:text-sm">
          {complete ? 'Relays awakened' : 'Wake the relays'}
          <span className={complete ? 'text-teal-200' : 'text-amber-200'}>
            {collected}/{TOTAL_RELAYS}
          </span>
        </div>
        <div className="mt-1 flex items-center gap-2">
          <div className="flex gap-1.5" aria-hidden="true">
            {Array.from({ length: TOTAL_RELAYS }, (_, index) =>
              <DiamondPip key={index} lit={index < collected} className="size-[9px]" />)}
          </div>
          <span className="h-px w-3 bg-amber-100/45" aria-hidden="true" />
          <span className="text-[11px] font-medium tracking-wider tabular-nums">
            {complete ? 'Free roam' : area + ' · ' + distance + ' m'}
          </span>
        </div>
      </div>
    </section>
  )
}
