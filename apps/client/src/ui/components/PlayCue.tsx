import { useHudActions, useHudStore } from '../store'
import { MousePlayIcon } from '../icons'

export function PlayCue() {
  const playing = useHudStore(s => s.locked || s.settingsOpen)
  const hasPlayed = useHudStore(s => s.hasPlayed)
  const actions = useHudActions()
  if (playing) return null

  return (
    <div className="pointer-events-none fixed inset-x-0 bottom-24 z-20 flex justify-center lg:bottom-7">
      <button type="button" onClick={actions.play}
        aria-label={hasPlayed ? 'Click to resume playing' : 'Click to begin playing'}
        className="calyx-play calyx-display pointer-events-auto">
        <MousePlayIcon className="h-6 w-5" />
        {hasPlayed ? 'Click to resume' : 'Click to explore'}
      </button>
    </div>
  )
}
