import type { MouseEvent, PointerEvent } from 'react';
import { useHudStore } from '../store';
import { PHASE_LABEL } from '../social';
import { ReconnectIcon } from '../icons';

const PHASE_DOT_CLASS = {
  connecting: 'bg-[#f0b95b] calyx-animate-pulse-soft shadow-[0_0_8px_rgba(240,185,91,0.65)]',
  online: 'bg-[#4fd1c5] shadow-[0_0_8px_rgba(79,209,197,0.65)]',
  reconnecting: 'bg-[#f0a452] calyx-animate-pulse-soft shadow-[0_0_8px_rgba(240,164,82,0.7)]',
  disconnected: 'bg-[#f0816b] shadow-[0_0_8px_rgba(240,129,107,0.65)]',
} as const;

const PHASE_BORDER_CLASS = {
  connecting: 'border-[#d9b26f]/45',
  online: 'border-[#f5efe4]/16',
  reconnecting: 'border-[#f0a452]/55',
  disconnected: 'border-[#f0816b]/55',
} as const;

export function ConnectionBadge() {
  const session = useHudStore((s) => s.session);
  const locked = useHudStore((s) => s.locked);
  const retryConnection = useHudStore((s) => s.retryConnection);

  if (!session) return null;

  const { phase, party, notice } = session;
  const isOnline = phase === 'online';
  const isDisconnected = phase === 'disconnected';
  const label = PHASE_LABEL[phase];

  const stopBubble = (event: PointerEvent | MouseEvent): void => {
    event.stopPropagation();
  };

  return (
    <div className="pointer-events-none flex flex-col items-end gap-1.5">
      <div
        data-connection={phase}
        className={`calyx-scrim calyx-connection-pill inline-flex items-center gap-2 rounded-full border px-2.5 py-1 text-[11px] font-medium tracking-[0.04em] text-[#f5efe4] transition-opacity duration-200 ${PHASE_BORDER_CLASS[phase]} ${
          isOnline && locked ? 'opacity-72' : 'opacity-100'
        } ${isDisconnected ? 'pointer-events-auto pr-1.5' : ''}`}
      >
        <span
          aria-hidden="true"
          className={`h-2 w-2 shrink-0 rounded-full ${PHASE_DOT_CLASS[phase]}`}
        />
        <span className="calyx-text-shadow leading-none text-[#f4ede0]">{label}</span>

        {party && (
          <>
            <span aria-hidden="true" className="h-2.5 w-px bg-[#f5efe4]/22" />
            <span
              className="calyx-text-shadow max-w-[112px] truncate leading-none text-[#8ef1e7]"
              title={`Party: ${party}`}
            >
              {party}
            </span>
          </>
        )}

        {isDisconnected && (
          <button
            type="button"
            onPointerDown={stopBubble}
            onMouseDown={stopBubble}
            onClick={(event) => {
              event.stopPropagation();
              retryConnection();
            }}
            className="ml-0.5 inline-flex cursor-pointer items-center gap-1 rounded-full border border-[#4fd1c5]/60 bg-[#237f78]/45 px-2.5 py-0.5 text-[10.5px] font-semibold tracking-[0.06em] text-[#f8f4ec] uppercase transition-colors hover:border-[#84efe5] hover:bg-[#2d9c92]/60"
          >
            <ReconnectIcon className="h-3 w-3 shrink-0" />
            <span>Reconnect</span>
          </button>
        )}
      </div>

      {notice && (
        <div
          aria-live="polite"
          className="calyx-scrim calyx-text-shadow max-w-[290px] rounded-lg border border-[#d9b26f]/45 px-2.5 py-1 text-right text-[11px] leading-snug text-[#f6e3bf]"
        >
          {notice}
        </div>
      )}
    </div>
  );
}
