import {
  useEffect,
  useRef,
  useState,
  type FormEvent,
  type KeyboardEvent,
  type MouseEvent,
  type PointerEvent,
  type RefObject,
} from 'react';
import { useHudStore } from '../store';
import {
  MAX_GUEST_NAME,
  MAX_PARTY_NAME,
  buildGuestUrl,
  sanitizeGuestName,
  sanitizePartyName,
} from '../social';
import { CloseIcon, LinkFriendsIcon } from '../icons';

interface JoinFriendsModalProps {
  triggerRef: RefObject<HTMLButtonElement | null>;
}

const FOCUSABLE_SELECTOR =
  'button:not([disabled]):not([tabindex="-1"]), input:not([disabled])';

export function JoinFriendsModal({ triggerRef }: JoinFriendsModalProps) {
  const session = useHudStore((s) => s.session);
  const joinOpen = useHudStore((s) => s.joinOpen);
  const setJoinOpen = useHudStore((s) => s.setJoinOpen);

  const [guest, setGuest] = useState('');
  const [party, setParty] = useState('');
  const [formError, setFormError] = useState('');

  const dialogRef = useRef<HTMLDivElement | null>(null);
  const guestInputRef = useRef<HTMLInputElement | null>(null);
  const wasOpenRef = useRef(false);

  useEffect(() => {
    if (joinOpen) {
      wasOpenRef.current = true;
      setFormError('');
      const frame = requestAnimationFrame(() => {
        guestInputRef.current?.focus({ preventScroll: true });
      });
      return () => cancelAnimationFrame(frame);
    }

    if (wasOpenRef.current) {
      wasOpenRef.current = false;
      triggerRef.current?.focus({ preventScroll: true });
    }
    return undefined;
  }, [joinOpen, triggerRef]);

  if (session !== null || !joinOpen) return null;

  const stopBubble = (event: PointerEvent | MouseEvent): void => {
    event.stopPropagation();
  };

  const handleClose = (): void => {
    setJoinOpen(false);
  };

  const handleKeyDown = (event: KeyboardEvent<HTMLDivElement>): void => {
    event.stopPropagation();

    if (event.key === 'Escape') {
      event.preventDefault();
      handleClose();
      return;
    }

    if (event.key === 'Tab') {
      const dialog = dialogRef.current;
      if (!dialog) return;
      const focusables = Array.from(dialog.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR));
      if (focusables.length === 0) {
        event.preventDefault();
        return;
      }
      const first = focusables[0];
      const last = focusables[focusables.length - 1];
      const active = document.activeElement as HTMLElement | null;

      if (event.shiftKey) {
        if (!active || active === first || !dialog.contains(active)) {
          event.preventDefault();
          last.focus();
        }
      } else if (!active || active === last || !dialog.contains(active)) {
        event.preventDefault();
        first.focus();
      }
    }
  };

  const handleKeyUp = (event: KeyboardEvent<HTMLDivElement>): void => {
    event.stopPropagation();
  };

  const handleSubmit = (event: FormEvent<HTMLFormElement>): void => {
    event.preventDefault();
    event.stopPropagation();

    if (!sanitizeGuestName(guest)) {
      setFormError('Enter a guest name (1–20 plain characters).');
      guestInputRef.current?.focus();
      return;
    }

    if (party.trim() && !sanitizePartyName(party)) {
      setFormError('Party name must be 1–20 plain characters.');
      return;
    }

    const nextUrl = buildGuestUrl(window.location.href, guest, party);
    if (!nextUrl) {
      setFormError('Enter a valid guest name.');
      return;
    }

    setJoinOpen(false);
    window.location.assign(nextUrl);
  };

  return (
    <div
      onPointerDown={stopBubble}
      onMouseDown={stopBubble}
      onClick={(event) => {
        event.stopPropagation();
        if (event.target === event.currentTarget) {
          handleClose();
        }
      }}
      onKeyDown={handleKeyDown}
      onKeyUp={handleKeyUp}
      className="pointer-events-auto fixed inset-0 z-40 flex items-center justify-center bg-[#060c10]/55 p-4 backdrop-blur-[4px]"
    >
      <div
        ref={dialogRef}
        id="calyx-join-dialog"
        role="dialog"
        aria-modal="true"
        aria-labelledby="calyx-join-title"
        aria-describedby="calyx-join-note"
        tabIndex={-1}
        onClick={stopBubble}
        className="calyx-panel calyx-animate-modal relative w-full max-w-[368px] rounded-2xl p-5 text-[#f5efe4] focus:outline-none sm:p-6"
      >
        <div
          aria-hidden="true"
          className="pointer-events-none absolute inset-x-6 top-0 h-px"
          style={{
            background:
              'linear-gradient(90deg, transparent, rgba(217,178,111,0.75) 50%, transparent)',
          }}
        />

        <div className="flex items-center justify-between gap-3 border-b border-[#f5efe4]/12 pb-3.5">
          <div className="flex items-center gap-2.5">
            <LinkFriendsIcon className="h-5 w-5 shrink-0" />
            <h2
              id="calyx-join-title"
              className="calyx-display text-[14.5px] font-bold tracking-[0.2em] text-[#f6f1e6] uppercase"
            >
              Join Friends
            </h2>
          </div>

          <button
            type="button"
            onClick={handleClose}
            aria-label="Close join friends"
            className="flex h-8 w-8 cursor-pointer items-center justify-center rounded-full border border-[#f5efe4]/16 text-[#e5dac6] transition-colors hover:border-[#d9b26f]/70 hover:bg-[#f5efe4]/8 hover:text-white focus-visible:border-[#4fd1c5]"
          >
            <CloseIcon className="h-4 w-4" />
          </button>
        </div>

        <form onSubmit={handleSubmit} className="mt-4 flex flex-col gap-3.5">
          <div className="flex flex-col gap-1.5">
            <label
              htmlFor="calyx-guest-name"
              className="text-[12px] font-medium tracking-[0.04em] text-[#f0e8da]"
            >
              Guest name
            </label>
            <input
              ref={guestInputRef}
              id="calyx-guest-name"
              type="text"
              required
              maxLength={MAX_GUEST_NAME}
              autoComplete="off"
              placeholder="Seeker name"
              value={guest}
              onChange={(event) => {
                setGuest(event.target.value);
                if (formError) setFormError('');
              }}
              className="calyx-field rounded-lg border border-[#f5efe4]/18 bg-[#081117]/80 px-3 py-2 text-[13px] text-[#f7f2e8] placeholder-[#cfc3ae]/50 focus:border-[#4fd1c5]/75 focus:outline-none"
            />
          </div>

          <div className="flex flex-col gap-1.5">
            <label
              htmlFor="calyx-party-name"
              className="text-[12px] font-medium tracking-[0.04em] text-[#f0e8da]"
            >
              Party <span className="text-[#cfc4b0]/65">(optional)</span>
            </label>
            <input
              id="calyx-party-name"
              type="text"
              maxLength={MAX_PARTY_NAME}
              autoComplete="off"
              placeholder="Shared party tag for /party"
              value={party}
              onChange={(event) => {
                setParty(event.target.value);
                if (formError) setFormError('');
              }}
              className="calyx-field rounded-lg border border-[#f5efe4]/18 bg-[#081117]/80 px-3 py-2 text-[13px] text-[#f7f2e8] placeholder-[#cfc3ae]/50 focus:border-[#4fd1c5]/75 focus:outline-none"
            />
          </div>

          {formError && (
            <p aria-live="polite" className="text-[11.5px] leading-snug text-[#f4aa98]">
              {formError}
            </p>
          )}

          <p
            id="calyx-join-note"
            className="rounded-lg border border-[#d9b26f]/22 bg-[#0a141a]/65 px-3 py-2 text-[11.5px] leading-relaxed text-[#ded2be]/82"
          >
            Requires the local Calyx server running on{' '}
            <span className="font-semibold text-[#f3dfb7]">127.0.0.1:2567</span>. Opens a guest
            session on this origin; stay on the plain URL for solo play.
          </p>

          <div className="mt-1 flex items-center justify-end gap-2.5 border-t border-[#f5efe4]/12 pt-3.5">
            <button
              type="button"
              onClick={handleClose}
              className="cursor-pointer rounded-lg border border-[#d9b26f]/32 bg-[#122029]/60 px-3.5 py-2 text-[12px] font-medium tracking-[0.05em] text-[#ebd9b8] transition-colors hover:border-[#d9b26f]/70 hover:text-white"
            >
              Cancel
            </button>
            <button
              type="submit"
              className="calyx-display cursor-pointer rounded-lg border border-[#4fd1c5]/70 bg-[#2ca197]/32 px-4 py-2 text-[12px] font-bold tracking-[0.16em] text-[#f8f4ec] uppercase transition-all hover:border-[#78ebe0] hover:bg-[#35b5aa]/45"
            >
              Enter Clearing
            </button>
          </div>
        </form>
      </div>
    </div>
  );
}
