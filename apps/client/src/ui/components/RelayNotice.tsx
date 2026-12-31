import { useHudStore } from '../store';
import { RELAY_GUIDE, TOTAL_RELAYS } from '../types';
import { CalyxCrestIcon, DiamondPip, RelayBeaconIcon } from '../icons';

export function RelayNotice() {
  const notice = useHudStore((s) => s.notice);
  const error = useHudStore((s) => s.error);

  if (!notice || error) return null;

  const isComplete = notice.kind === 'complete';
  const isReset = notice.kind === 'reset';

  let title = 'Relay Awakened';
  let subtitle = RELAY_GUIDE[notice.target]?.hint ?? 'Follow the gold diamond on your compass.';

  if (isComplete) {
    title = 'Emerald Reach Restored';
    subtitle = 'The signal is clear. Explore the valley.';
  } else if (isReset) {
    title = 'Trail Reset';
    subtitle = 'Approach a glowing relay to wake it.';
  }

  return (
    <div
      role="status"
      aria-live="polite"
      className="pointer-events-none fixed inset-x-0 top-[174px] z-20 flex justify-center px-4 sm:top-[146px] lg:top-[88px]"
    >
      <div
        key={notice.id}
        className={`calyx-animate-notice calyx-scrim flex max-w-[360px] flex-col items-center rounded-xl border px-5 py-3 text-center sm:px-7 sm:py-3.5 ${
          isComplete ? 'border-[#4fd1c5]/55' : 'border-[#d9b26f]/42'
        }`}
      >
        <div className="mb-1.5 flex items-center gap-2.5">
          <span
            aria-hidden="true"
            className="h-[1px] w-7 sm:w-9"
            style={{
              background: isComplete
                ? 'linear-gradient(90deg, transparent, #4fd1c5)'
                : 'linear-gradient(90deg, transparent, #d9b26f)',
            }}
          />
          {isComplete ? (
            <CalyxCrestIcon className="h-6 w-6 drop-shadow-[0_0_10px_rgba(79,209,197,0.6)]" />
          ) : (
            <RelayBeaconIcon
              active={!isReset}
              className="h-5 w-5 drop-shadow-[0_0_8px_rgba(79,209,197,0.45)]"
            />
          )}
          <span
            aria-hidden="true"
            className="h-[1px] w-7 sm:w-9"
            style={{
              background: isComplete
                ? 'linear-gradient(270deg, transparent, #4fd1c5)'
                : 'linear-gradient(270deg, transparent, #d9b26f)',
            }}
          />
        </div>

        <div
          className={`calyx-display calyx-text-shadow text-[13px] leading-tight font-bold tracking-[0.2em] uppercase sm:text-[15px] ${
            isComplete ? 'text-[#89f0e6]' : 'text-[#f6f0e4]'
          }`}
        >
          {title}
        </div>

        <div className="calyx-text-shadow mt-1 text-[11px] leading-snug tracking-[0.04em] text-[#e6dcc9]/92 sm:text-[12px]">
          {subtitle}
        </div>

        {!isReset && (
          <div className="mt-2 flex items-center gap-1.5" aria-hidden="true">
            {Array.from({ length: TOTAL_RELAYS }, (_, index) => (
              <DiamondPip
                key={index}
                lit={index < notice.collected}
                className="h-2.5 w-2.5"
              />
            ))}
          </div>
        )}
      </div>
    </div>
  );
}
