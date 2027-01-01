import {
  useEffect,
  useMemo,
  useRef,
  type KeyboardEvent,
  type MouseEvent,
  type PointerEvent,
  type RefObject,
} from 'react';
import { useHudStore } from '../store';
import { sortMembers } from '../social';
import { CloseIcon, MuteIcon, PlayersIcon } from '../icons';

interface PlayersRosterProps {
  triggerRef: RefObject<HTMLButtonElement | null>;
}

export function PlayersRoster({ triggerRef }: PlayersRosterProps) {
  const session = useHudStore((s) => s.session);
  const rosterOpen = useHudStore((s) => s.rosterOpen);
  const mutedIds = useHudStore((s) => s.mutedIds);
  const setRosterOpen = useHudStore((s) => s.setRosterOpen);
  const toggleMute = useHudStore((s) => s.toggleMute);

  const panelRef = useRef<HTMLDivElement | null>(null);
  const wasOpenRef = useRef(false);

  const members = useMemo(
    () => (session ? sortMembers(session.members, session.selfId) : []),
    [session],
  );

  useEffect(() => {
    if (rosterOpen) {
      wasOpenRef.current = true;
      const frame = requestAnimationFrame(() => {
        panelRef.current?.focus({ preventScroll: true });
      });

      const handleDocumentPointerDown = (event: globalThis.PointerEvent): void => {
        const target = event.target as Node | null;
        if (!target) return;
        if (panelRef.current?.contains(target) || triggerRef.current?.contains(target)) {
          return;
        }
        setRosterOpen(false);
      };

      document.addEventListener('pointerdown', handleDocumentPointerDown);
      return () => {
        cancelAnimationFrame(frame);
        document.removeEventListener('pointerdown', handleDocumentPointerDown);
      };
    }

    if (wasOpenRef.current) {
      wasOpenRef.current = false;
      triggerRef.current?.focus({ preventScroll: true });
    }
    return undefined;
  }, [rosterOpen, setRosterOpen, triggerRef]);

  if (!session || !rosterOpen) return null;

  const onlineCount = members.filter((member) => member.online).length;

  const stopBubble = (event: PointerEvent | MouseEvent): void => {
    event.stopPropagation();
  };

  const handleKeyDown = (event: KeyboardEvent<HTMLDivElement>): void => {
    event.stopPropagation();
    if (event.key === 'Escape') {
      event.preventDefault();
      setRosterOpen(false);
    }
  };

  const handleKeyUp = (event: KeyboardEvent<HTMLDivElement>): void => {
    event.stopPropagation();
  };

  return (
    <div
      ref={panelRef}
      id="calyx-players-roster"
      role="region"
      aria-label="Players roster"
      tabIndex={-1}
      onPointerDown={stopBubble}
      onMouseDown={stopBubble}
      onClick={stopBubble}
      onKeyDown={handleKeyDown}
      onKeyUp={handleKeyUp}
      className="calyx-panel calyx-animate-modal pointer-events-auto fixed top-[94px] right-4 z-30 w-[280px] rounded-xl p-3.5 text-[#f5efe4] focus:outline-none md:top-[100px] md:right-6"
    >
      <div
        aria-hidden="true"
        className="pointer-events-none absolute inset-x-5 top-0 h-px"
        style={{
          background:
            'linear-gradient(90deg, transparent, rgba(217,178,111,0.72) 50%, transparent)',
        }}
      />

      <div className="flex items-center justify-between gap-2 border-b border-[#f5efe4]/12 pb-2.5">
        <div className="flex items-center gap-2">
          <PlayersIcon className="h-4 w-4 shrink-0" />
          <h2 className="calyx-display text-[12.5px] font-bold tracking-[0.2em] text-[#f6f1e6] uppercase">
            Seekers
          </h2>
          <span className="rounded-full border border-[#4fd1c5]/35 bg-[#122b30]/75 px-1.5 py-0.5 text-[10px] font-semibold text-[#94f2e8] tabular-nums">
            {onlineCount}/{members.length}
          </span>
        </div>

        <button
          type="button"
          onClick={() => setRosterOpen(false)}
          aria-label="Close players"
          className="flex h-6 w-6 cursor-pointer items-center justify-center rounded-full border border-[#f5efe4]/15 text-[#dfd4c0] transition-colors hover:border-[#d9b26f]/70 hover:bg-[#f5efe4]/8 hover:text-white"
        >
          <CloseIcon className="h-3.5 w-3.5" />
        </button>
      </div>

      {session.party && (
        <div className="mt-2 flex items-center justify-between rounded-lg border border-[#4fd1c5]/24 bg-[#10262c]/55 px-2.5 py-1.5 text-[11px]">
          <span className="tracking-[0.08em] text-[#d6cbb7]/80 uppercase">Party</span>
          <span className="max-w-[165px] truncate font-semibold text-[#92f2e8]">
            {session.party}
          </span>
        </div>
      )}

      {members.length === 0 ? (
        <p className="mt-3 text-center text-[11.5px] text-[#d8ccb7]/75">
          No seekers in the clearing yet.
        </p>
      ) : (
        <ul className="calyx-roster-list mt-2.5 flex max-h-[268px] flex-col gap-1 overflow-y-auto pr-0.5">
          {members.map((member) => {
            const isSelf = member.id === session.selfId;
            const isMuted = !isSelf && mutedIds.has(member.id);

            return (
              <li
                key={member.id}
                data-member-id={member.id}
                className="flex items-center justify-between gap-2 rounded-lg border border-[#f5efe4]/8 bg-[#091218]/55 px-2.5 py-1.5"
              >
                <div className="flex min-w-0 items-center gap-2">
                  <span
                    aria-hidden="true"
                    className={`h-2 w-2 shrink-0 rotate-45 ${
                      member.online
                        ? 'bg-[#4fd1c5] shadow-[0_0_6px_rgba(79,209,197,0.65)]'
                        : 'border border-[#d9b26f]/70 bg-transparent'
                    }`}
                  />
                  <span
                    className={`truncate text-[12px] font-medium ${
                      member.online ? 'text-[#f5efe4]' : 'text-[#c9bda8]/65'
                    }`}
                    title={member.name}
                  >
                    {member.name}
                  </span>
                  {isSelf && (
                    <span className="shrink-0 rounded border border-[#d9b26f]/40 bg-[#d9b26f]/12 px-1 py-[1px] text-[9.5px] font-semibold tracking-[0.06em] text-[#ebd29d] uppercase">
                      You
                    </span>
                  )}
                  {!member.online && (
                    <span className="shrink-0 text-[10px] tracking-[0.04em] text-[#d9b26f]/80">
                      Away
                    </span>
                  )}
                </div>

                {!isSelf && (
                  <button
                    type="button"
                    aria-pressed={isMuted}
                    aria-label={isMuted ? `Unmute ${member.name}` : `Mute ${member.name}`}
                    title={isMuted ? 'Unmute chat' : 'Mute chat'}
                    onClick={() => toggleMute(member.id)}
                    className={`inline-flex shrink-0 cursor-pointer items-center gap-1 rounded-md border px-2 py-1 text-[10px] font-semibold tracking-[0.05em] uppercase transition-colors ${
                      isMuted
                        ? 'border-[#f0816b]/55 bg-[#4a1e1a]/55 text-[#f9c6ba] hover:border-[#f0816b]/85'
                        : 'border-[#f5efe4]/14 bg-[#0f1d25]/70 text-[#dfd4c0] hover:border-[#d9b26f]/60 hover:text-white'
                    }`}
                  >
                    <MuteIcon muted={isMuted} className="h-3 w-3 shrink-0" />
                    <span>{isMuted ? 'Muted' : 'Mute'}</span>
                  </button>
                )}
              </li>
            );
          })}
        </ul>
      )}
    </div>
  );
}
