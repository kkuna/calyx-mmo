import {
  useEffect,
  useRef,
  type MouseEvent,
  type PointerEvent,
} from 'react';
import type { FittingView } from '../../engine/fitting';
import '../wardrobe.css';

export interface WardrobeProps {
  crown: boolean;
  guards: boolean;
  view: FittingView;
  onFit: (crown: boolean, guards: boolean) => void;
  onTurn: (step: -1 | 1) => void;
  onInspect: (view: FittingView) => void;
  onClose: (keep: boolean) => void;
}

// Only the type is imported, which keeps the engine out of the first download.
const VIEWS: readonly { view: FittingView; label: string; name: string }[] = [
  { view: 'outfit', label: 'Outfit', name: 'View full outfit' },
  { view: 'face', label: 'Face', name: 'View face and crown' },
  { view: 'guards', label: 'Arms', name: 'View forearms and guards' },
];

const FOCUSABLE_SELECTOR = 'button:not([disabled]):not([tabindex="-1"])';

/**
 * Hand-drawn line emblem for the loom header (woven shuttle & diamond knot).
 */
function LoomEmblemIcon() {
  return (
    <svg
      viewBox="0 0 22 22"
      width="20"
      height="20"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
    >
      <path
        d="M11 2.4L19.6 11L11 19.6L2.4 11L11 2.4Z"
        stroke="#D9B26F"
        strokeWidth="1.2"
        strokeOpacity="0.82"
      />
      <path
        d="M7.4 11H14.6M11 7.4V14.6"
        stroke="#F5EFE4"
        strokeWidth="1.1"
        strokeLinecap="round"
        strokeOpacity="0.8"
      />
      <path d="M11 8.6L13.4 11L11 13.4L8.6 11L11 8.6Z" fill="#4FD1C5" />
    </svg>
  );
}

/**
 * Original hand-drawn line SVG: Reed crown (teal and bone woven headdress).
 */
function ReedCrownIcon({ active }: { active: boolean }) {
  const teal = active ? '#79EAE0' : '#4FD1C5';
  return (
    <svg
      viewBox="0 0 36 36"
      width="30"
      height="30"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
    >
      {/* Carved upright bone tines fanning from the woven brow band */}
      <path
        d="M18 22.8V7.2M13.2 22.4L11.4 10.6M22.8 22.4L24.6 10.6M9.2 21.8L6.8 14.5M26.8 21.8L29.2 14.5"
        stroke="#F4EBDA"
        strokeWidth="1.35"
        strokeLinecap="round"
      />
      {/* Bone tine tips */}
      <path
        d="M16.8 9.2L18 6.6L19.2 9.2"
        stroke="#F4EBDA"
        strokeWidth="1.1"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      {/* Woven muted-teal cord lacing across the tines */}
      <path
        d="M8.1 17.6C13.5 20.3 22.5 20.3 27.9 17.6"
        stroke={teal}
        strokeWidth="1.35"
        strokeLinecap="round"
      />
      <path
        d="M10.4 14.4C14.8 16.4 21.2 16.4 25.6 14.4"
        stroke={teal}
        strokeWidth="1.1"
        strokeOpacity="0.78"
        strokeLinecap="round"
      />
      {/* Braided river-reed brow circlet */}
      <path
        d="M5.6 22.6C10.5 26.5 25.5 26.5 30.4 22.6"
        stroke="#DFBD7F"
        strokeWidth="1.45"
        strokeLinecap="round"
      />
      <path
        d="M6.6 25.4C11.4 28.9 24.6 28.9 29.4 25.4"
        stroke="#DFBD7F"
        strokeWidth="1.25"
        strokeOpacity="0.82"
        strokeLinecap="round"
      />
      {/* Diagonal weave lashings along the brow band */}
      <path
        d="M10.6 24.6L12.4 26.8M14.8 25.6L16.3 27.6M21.2 25.6L19.7 27.6M25.4 24.6L23.6 26.8"
        stroke="#F4EBDA"
        strokeWidth="1"
        strokeOpacity="0.72"
        strokeLinecap="round"
      />
      {/* Center woven teal diamond knot */}
      <path
        d="M18 16.2L20.4 18.8L18 21.4L15.6 18.8L18 16.2Z"
        fill={teal}
        fillOpacity={active ? '0.35' : '0.2'}
        stroke={teal}
        strokeWidth="1.15"
        strokeLinejoin="round"
      />
    </svg>
  );
}

/**
 * Original hand-drawn line SVG: Spool guards (pair of copper and enamel bracers).
 */
function SpoolGuardsIcon({ active }: { active: boolean }) {
  const enamel = active ? '#79EAE0' : '#4FD1C5';
  return (
    <svg
      viewBox="0 0 36 36"
      width="30"
      height="30"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
    >
      {/* Left curved forearm bracer */}
      <path
        d="M7.8 9.2C10.4 8.2 13.7 8.4 16 9.6L14.8 26.6C12.2 27.7 8.8 27.5 6.4 26.1L7.8 9.2Z"
        stroke="#E09B6B"
        strokeWidth="1.35"
        strokeLinejoin="round"
        fill="#D98A5B"
        fillOpacity="0.1"
      />
      {/* Left cuff spool ribs */}
      <path
        d="M7.4 13.4C10 14.3 13 14.4 15.6 13.6M6.9 22.4C9.5 23.3 12.6 23.4 15 22.6"
        stroke="#DFBD7F"
        strokeWidth="1.05"
        strokeLinecap="round"
      />
      {/* Left inlaid enamel diamond plate */}
      <path
        d="M11.3 15.5L13.4 18L11.1 20.5L9.1 18L11.3 15.5Z"
        fill={enamel}
        fillOpacity={active ? '0.36' : '0.2'}
        stroke={enamel}
        strokeWidth="1.1"
        strokeLinejoin="round"
      />

      {/* Right curved forearm bracer */}
      <path
        d="M20 9.6C22.3 8.4 25.6 8.2 28.2 9.2L29.6 26.1C27.2 27.5 23.8 27.7 21.2 26.6L20 9.6Z"
        stroke="#E09B6B"
        strokeWidth="1.35"
        strokeLinejoin="round"
        fill="#D98A5B"
        fillOpacity="0.1"
      />
      {/* Right cuff spool ribs */}
      <path
        d="M20.4 13.6C23 14.4 26 14.3 28.6 13.4M21 22.6C23.4 23.4 26.5 23.3 29.1 22.4"
        stroke="#DFBD7F"
        strokeWidth="1.05"
        strokeLinecap="round"
      />
      {/* Right inlaid enamel diamond plate */}
      <path
        d="M24.7 15.5L26.9 18L24.9 20.5L22.6 18L24.7 15.5Z"
        fill={enamel}
        fillOpacity={active ? '0.36' : '0.2'}
        stroke={enamel}
        strokeWidth="1.1"
        strokeLinejoin="round"
      />

      {/* Fine copper cuff rivets */}
      <circle cx="11.6" cy="11.1" r="0.85" fill="#F4EBDA" />
      <circle cx="24.4" cy="11.1" r="0.85" fill="#F4EBDA" />
      <circle cx="10.7" cy="24.9" r="0.85" fill="#F4EBDA" />
      <circle cx="25.3" cy="24.9" r="0.85" fill="#F4EBDA" />
    </svg>
  );
}

/**
 * Minimal curved arrow for rotating the character preview.
 */
function TurnArrowIcon({ direction }: { direction: 'left' | 'right' }) {
  return (
    <svg
      viewBox="0 0 18 18"
      width="15"
      height="15"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      style={direction === 'right' ? { transform: 'scaleX(-1)' } : undefined}
    >
      <path
        d="M14.2 11.4C13.3 8.1 10.6 6.2 7.2 6.6C5.6 6.8 4.4 7.6 3.6 8.7"
        stroke="#D9B26F"
        strokeWidth="1.3"
        strokeLinecap="round"
      />
      <path
        d="M3.5 5.4V8.9H7"
        stroke="#F5EFE4"
        strokeWidth="1.3"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    </svg>
  );
}

/**
 * Subtle bottom-center proximity prompt shown near the weaver's loom during captured play.
 */
export function FittingPrompt() {
  return (
    <div className="calyx-fit-prompt-wrap">
      <div className="calyx-fit-prompt">
        <kbd className="calyx-fit-key">C</kbd>
        <span className="calyx-fit-label">Try on gear</span>
      </div>
    </div>
  );
}

/**
 * Right-aligned desktop fitting panel for the weaver's loom.
 * Keeps the center-left character unobstructed and traps keyboard navigation while open.
 */
export function Wardrobe({ crown, guards, view, onFit, onTurn, onInspect, onClose }: WardrobeProps) {
  const dialogRef = useRef<HTMLDivElement | null>(null);
  const onTurnRef = useRef(onTurn);
  const onCloseRef = useRef(onClose);
  const nextViewRef = useRef(() => {});
  onTurnRef.current = onTurn;
  onCloseRef.current = onClose;
  nextViewRef.current = () => {
    const index = VIEWS.findIndex((option) => option.view === view);
    onInspect(VIEWS[(index + 1) % VIEWS.length].view);
  };

  useEffect(() => {
    const dialog = dialogRef.current;
    if (dialog) {
      const firstFocusable = dialog.querySelector<HTMLElement>(FOCUSABLE_SELECTOR);
      if (firstFocusable) {
        firstFocusable.focus({ preventScroll: true });
      } else {
        dialog.focus({ preventScroll: true });
      }
    }

    const handleDocumentKeyDown = (event: KeyboardEvent): void => {
      event.stopPropagation();

      if (event.key === 'Escape') {
        event.preventDefault();
        if (!event.repeat) onCloseRef.current(false);
        return;
      }

      if (event.key === 'Tab') {
        const container = dialogRef.current;
        if (!container) return;
        const focusables = Array.from(container.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR));
        if (focusables.length === 0) {
          event.preventDefault();
          return;
        }
        const first = focusables[0];
        const last = focusables[focusables.length - 1];
        const active = document.activeElement as HTMLElement | null;

        if (event.shiftKey) {
          if (!active || active === first || !container.contains(active)) {
            event.preventDefault();
            last.focus({ preventScroll: true });
          }
        } else if (!active || active === last || !container.contains(active)) {
          event.preventDefault();
          first.focus({ preventScroll: true });
        }
        return;
      }

      if (!event.ctrlKey && !event.metaKey && !event.altKey) {
        if (
          event.code === 'KeyA' ||
          event.key === 'a' ||
          event.key === 'A' ||
          event.key === 'ArrowLeft'
        ) {
          event.preventDefault();
          onTurnRef.current(-1);
          return;
        }

        if (
          event.code === 'KeyD' ||
          event.key === 'd' ||
          event.key === 'D' ||
          event.key === 'ArrowRight'
        ) {
          event.preventDefault();
          onTurnRef.current(1);
          return;
        }

        if (event.code === 'KeyV') {
          event.preventDefault();
          if (!event.repeat) nextViewRef.current();
          return;
        }

        if (event.key === 'ArrowUp' || event.key === 'ArrowDown') {
          event.preventDefault();
          return;
        }
      }

      const container = dialogRef.current;
      const inDialog =
        container !== null &&
        event.target instanceof Node &&
        container.contains(event.target);
      if (!inDialog && (event.key === ' ' || event.key === 'Enter')) {
        event.preventDefault();
      }
    };

    const handleDocumentKeyUp = (event: KeyboardEvent): void => {
      event.stopPropagation();
    };

    document.addEventListener('keydown', handleDocumentKeyDown);
    document.addEventListener('keyup', handleDocumentKeyUp);
    return () => {
      document.removeEventListener('keydown', handleDocumentKeyDown);
      document.removeEventListener('keyup', handleDocumentKeyUp);
    };
  }, []);

  const stopPointerBubble = (event: PointerEvent | MouseEvent): void => {
    event.stopPropagation();
  };

  const handleOverlayMouseDown = (event: MouseEvent<HTMLDivElement>): void => {
    event.stopPropagation();
    const target = event.target;
    if (!(target instanceof Element) || !target.closest('button')) {
      event.preventDefault();
      const dialog = dialogRef.current;
      if (dialog && !dialog.contains(document.activeElement)) {
        dialog.focus({ preventScroll: true });
      }
    }
  };

  return (
    <div
      className="calyx-wardrobe-overlay"
      onPointerDown={stopPointerBubble}
      onMouseDown={handleOverlayMouseDown}
      onClick={stopPointerBubble}
    >
      <div
        ref={dialogRef}
        id="calyx-wardrobe-dialog"
        role="dialog"
        aria-modal="true"
        aria-labelledby="calyx-wardrobe-title"
        aria-describedby="calyx-wardrobe-note"
        tabIndex={-1}
        className="calyx-wardrobe-panel"
        onClick={stopPointerBubble}
      >
        <div aria-hidden="true" className="calyx-wardrobe-filigree" />

        <header className="calyx-wardrobe-header">
          <div className="calyx-wardrobe-title-group">
            <LoomEmblemIcon />
            <h2 id="calyx-wardrobe-title" className="calyx-wardrobe-title">
              Weaver&apos;s Loom
            </h2>
          </div>
          <span className="calyx-wardrobe-eyebrow">Fitting</span>
        </header>

        <div className="calyx-wardrobe-pieces" role="group" aria-label="Woven gear">
          <button
            type="button"
            role="switch"
            aria-checked={crown}
            aria-labelledby="calyx-wardrobe-crown-name"
            aria-describedby="calyx-wardrobe-crown-desc"
            className="calyx-wardrobe-item"
            onClick={() => onFit(!crown, guards)}
          >
            <span className="calyx-wardrobe-icon-frame">
              <ReedCrownIcon active={crown} />
            </span>
            <span className="calyx-wardrobe-item-copy">
              <span id="calyx-wardrobe-crown-name" className="calyx-wardrobe-item-name">
                Reed crown
              </span>
              <span id="calyx-wardrobe-crown-desc" className="calyx-wardrobe-item-desc">
                Teal and bone woven headdress
              </span>
            </span>
            <span className="calyx-wardrobe-state" aria-hidden="true">
              <span className="calyx-wardrobe-pip" />
              {crown ? 'Worn' : 'Removed'}
            </span>
          </button>

          <button
            type="button"
            role="switch"
            aria-checked={guards}
            aria-labelledby="calyx-wardrobe-guards-name"
            aria-describedby="calyx-wardrobe-guards-desc"
            className="calyx-wardrobe-item"
            onClick={() => onFit(crown, !guards)}
          >
            <span className="calyx-wardrobe-icon-frame">
              <SpoolGuardsIcon active={guards} />
            </span>
            <span className="calyx-wardrobe-item-copy">
              <span id="calyx-wardrobe-guards-name" className="calyx-wardrobe-item-name">
                Spool guards
              </span>
              <span id="calyx-wardrobe-guards-desc" className="calyx-wardrobe-item-desc">
                Copper and enamel bracers
              </span>
            </span>
            <span className="calyx-wardrobe-state" aria-hidden="true">
              <span className="calyx-wardrobe-pip" />
              {guards ? 'Worn' : 'Removed'}
            </span>
          </button>
        </div>

        <div className="calyx-wardrobe-view-bar" role="group" aria-label="Preview view">
          {VIEWS.map((option) => (
            <button
              key={option.view}
              type="button"
              aria-label={option.name}
              aria-pressed={view === option.view}
              className="calyx-wardrobe-view-btn"
              onClick={() => onInspect(option.view)}
            >
              {option.label}
            </button>
          ))}
          <kbd className="calyx-wardrobe-kbd" title="Next view">V</kbd>
        </div>

        <div className="calyx-wardrobe-turn-bar" role="group" aria-label="Turn preview">
          <button
            type="button"
            aria-label="Turn left"
            className="calyx-wardrobe-turn-btn"
            onClick={() => onTurn(-1)}
          >
            <TurnArrowIcon direction="left" />
            <span>Left</span>
            <kbd className="calyx-wardrobe-kbd" aria-hidden="true">A</kbd>
          </button>

          <span className="calyx-wardrobe-turn-divider" aria-hidden="true">Turn</span>

          <button
            type="button"
            aria-label="Turn right"
            className="calyx-wardrobe-turn-btn"
            onClick={() => onTurn(1)}
          >
            <kbd className="calyx-wardrobe-kbd" aria-hidden="true">D</kbd>
            <span>Right</span>
            <TurnArrowIcon direction="right" />
          </button>
        </div>

        <p id="calyx-wardrobe-note" className="calyx-wardrobe-note">
          <span className="calyx-wardrobe-note-pip" aria-hidden="true" />
          <span>Applies to this run only.</span>
        </p>

        <div className="calyx-wardrobe-actions">
          <button
            type="button"
            className="calyx-wardrobe-cancel"
            onClick={() => onClose(false)}
          >
            <span>Cancel</span>
            <kbd className="calyx-wardrobe-kbd" aria-hidden="true">Esc</kbd>
          </button>

          <button
            type="button"
            className="calyx-wardrobe-wear"
            onClick={() => onClose(true)}
          >
            Wear
          </button>
        </div>
      </div>
    </div>
  );
}
