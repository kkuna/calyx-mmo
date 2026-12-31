import {
  useEffect,
  useRef,
  type ChangeEvent,
  type KeyboardEvent,
  type MouseEvent,
  type PointerEvent,
  type RefObject,
} from 'react';
import { useHudActions, useHudStore } from '../store';
import { MAX_SENSITIVITY, MIN_SENSITIVITY, type QualityLevel } from '../types';
import { CloseIcon, OrnateGearIcon, ResetTrailIcon } from '../icons';

interface SettingsModalProps {
  gearButtonRef: RefObject<HTMLButtonElement | null>;
}

const QUALITY_OPTIONS: { value: QualityLevel; label: string }[] = [
  { value: 'low', label: 'Low' },
  { value: 'medium', label: 'Medium' },
  { value: 'high', label: 'High' },
];

const FOCUSABLE_SELECTOR =
  'button:not([disabled]):not([tabindex="-1"]), input:not([disabled])';

export function SettingsModal({ gearButtonRef }: SettingsModalProps) {
  const settingsOpen = useHudStore((s) => s.settingsOpen);
  const sensitivity = useHudStore((s) => s.settings.sensitivity);
  const invertY = useHudStore((s) => s.settings.invertY);
  const audio = useHudStore((s) => s.settings.audio);
  const quality = useHudStore((s) => s.settings.quality);
  const setSettingsOpen = useHudStore((s) => s.setSettingsOpen);
  const configureSetting = useHudStore((s) => s.configureSetting);
  const triggerReset = useHudStore((s) => s.triggerReset);
  const actions = useHudActions();

  const dialogRef = useRef<HTMLDivElement | null>(null);
  const wasOpenRef = useRef(false);
  const restoreFocusRef = useRef(true);

  useEffect(() => {
    if (settingsOpen) {
      wasOpenRef.current = true;
      restoreFocusRef.current = true;
      const frame = requestAnimationFrame(() => {
        const dialog = dialogRef.current;
        if (!dialog) return;
        const firstFocusable = dialog.querySelector<HTMLElement>(FOCUSABLE_SELECTOR);
        if (firstFocusable) {
          firstFocusable.focus();
        } else {
          dialog.focus();
        }
      });
      return () => cancelAnimationFrame(frame);
    }

    if (wasOpenRef.current) {
      wasOpenRef.current = false;
      if (restoreFocusRef.current) {
        gearButtonRef.current?.focus();
      }
    }
    return undefined;
  }, [settingsOpen, gearButtonRef]);

  if (!settingsOpen) return null;

  const stopBubble = (e: PointerEvent | MouseEvent): void => {
    e.stopPropagation();
  };

  const handleClose = (): void => {
    restoreFocusRef.current = true;
    setSettingsOpen(false);
  };

  const handleResume = (): void => {
    restoreFocusRef.current = false;
    setSettingsOpen(false);
    actions.play();
  };

  const handleReset = (): void => {
    restoreFocusRef.current = false;
    triggerReset();
  };

  const handleSensitivityChange = (e: ChangeEvent<HTMLInputElement>): void => {
    const parsed = Number.parseFloat(e.target.value);
    if (Number.isFinite(parsed)) {
      configureSetting({ sensitivity: parsed });
    }
  };

  const handleKeyDown = (e: KeyboardEvent<HTMLDivElement>): void => {
    e.stopPropagation();

    if (e.key === 'Escape') {
      e.preventDefault();
      handleClose();
      return;
    }

    if (e.key === 'Tab') {
      const dialog = dialogRef.current;
      if (!dialog) return;
      const focusables = Array.from(dialog.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR));
      if (focusables.length === 0) {
        e.preventDefault();
        return;
      }
      const first = focusables[0];
      const last = focusables[focusables.length - 1];
      const active = document.activeElement as HTMLElement | null;

      if (e.shiftKey) {
        if (!active || active === first || !dialog.contains(active)) {
          e.preventDefault();
          last.focus();
        }
      } else if (!active || active === last || !dialog.contains(active)) {
        e.preventDefault();
        first.focus();
      }
    }
  };

  const handleKeyUp = (e: KeyboardEvent<HTMLDivElement>): void => {
    e.stopPropagation();
  };

  const sliderProgress =
    ((sensitivity - MIN_SENSITIVITY) / (MAX_SENSITIVITY - MIN_SENSITIVITY)) * 100;

  return (
    <div
      onPointerDown={stopBubble}
      onMouseDown={stopBubble}
      onClick={(e) => {
        e.stopPropagation();
        if (e.target === e.currentTarget) {
          handleClose();
        }
      }}
      onKeyDown={handleKeyDown}
      onKeyUp={handleKeyUp}
      className="pointer-events-auto fixed inset-0 z-40 flex items-center justify-center bg-[#060c10]/55 p-3 backdrop-blur-[4px] sm:p-4"
    >
      <div
        ref={dialogRef}
        id="calyx-settings-dialog"
        role="dialog"
        aria-modal="true"
        aria-labelledby="calyx-settings-title"
        tabIndex={-1}
        onClick={stopBubble}
        className="calyx-panel calyx-animate-modal relative max-h-[calc(100dvh-2rem)] w-full max-w-[392px] overflow-y-auto rounded-2xl p-5 text-[#f5efe4] focus:outline-none sm:p-6"
      >
        {/* Ornamental gold top corner hairlines */}
        <div
          aria-hidden="true"
          className="pointer-events-none absolute inset-x-6 top-0 h-[1px]"
          style={{
            background:
              'linear-gradient(90deg, transparent, rgba(217,178,111,0.75) 50%, transparent)',
          }}
        />

        {/* Header */}
        <div className="flex items-center justify-between gap-3 border-b border-[#f5efe4]/12 pb-3.5">
          <div className="flex items-center gap-2.5">
            <OrnateGearIcon className="h-5 w-5 shrink-0" />
            <h2
              id="calyx-settings-title"
              className="calyx-display text-[15px] font-bold tracking-[0.22em] text-[#f6f1e6] uppercase sm:text-[16px]"
            >
              Settings
            </h2>
          </div>

          <button
            type="button"
            onClick={handleClose}
            aria-label="Close settings"
            className="flex h-8 w-8 cursor-pointer items-center justify-center rounded-full border border-[#f5efe4]/16 text-[#e5dac6] transition-colors hover:border-[#d9b26f]/70 hover:bg-[#f5efe4]/8 hover:text-[#ffffff] focus-visible:border-[#4fd1c5]"
          >
            <CloseIcon className="h-4 w-4" />
          </button>
        </div>

        {/* Settings Controls */}
        <div className="mt-4 flex flex-col gap-4 sm:mt-5 sm:gap-5">
          {/* Mouse Sensitivity */}
          <div className="flex flex-col gap-2">
            <div className="flex items-center justify-between gap-2">
              <label
                htmlFor="calyx-sensitivity-slider"
                className="text-[12.5px] font-medium tracking-[0.04em] text-[#f0e8da]"
              >
                Mouse Sensitivity
              </label>
              <span className="text-[12px] font-semibold text-[#e6c37f] tabular-nums">
                {sensitivity.toFixed(2)}×
              </span>
            </div>
            <input
              id="calyx-sensitivity-slider"
              type="range"
              min={MIN_SENSITIVITY}
              max={MAX_SENSITIVITY}
              step={0.05}
              value={sensitivity}
              onChange={handleSensitivityChange}
              aria-valuemin={MIN_SENSITIVITY}
              aria-valuemax={MAX_SENSITIVITY}
              aria-valuenow={sensitivity}
              aria-valuetext={`${sensitivity.toFixed(2)} times`}
              className="calyx-slider"
              style={{
                background: `linear-gradient(90deg, #4fd1c5 0%, #4fd1c5 ${sliderProgress.toFixed(1)}%, rgba(245,239,228,0.16) ${sliderProgress.toFixed(1)}%, rgba(245,239,228,0.16) 100%)`,
              }}
            />
            <div className="flex justify-between text-[10px] tracking-[0.08em] text-[#cfc4b0]/70 uppercase">
              <span>0.2×</span>
              <span>1.0×</span>
              <span>2.0×</span>
            </div>
          </div>

          {/* Quality Preset */}
          <div className="flex flex-col gap-2">
            <span
              id="calyx-quality-label"
              className="text-[12.5px] font-medium tracking-[0.04em] text-[#f0e8da]"
            >
              Graphics Quality
            </span>
            <div
              role="radiogroup"
              aria-labelledby="calyx-quality-label"
              className="grid grid-cols-3 gap-1.5 rounded-lg border border-[#f5efe4]/12 bg-[#081016]/70 p-1"
            >
              {QUALITY_OPTIONS.map((option, index) => {
                const selected = quality === option.value;
                return (
                  <button
                    key={option.value}
                    type="button"
                    role="radio"
                    aria-checked={selected}
                    tabIndex={selected ? 0 : -1}
                    onKeyDown={(event) => {
                      if (!['ArrowLeft', 'ArrowRight', 'ArrowDown', 'ArrowUp'].includes(event.key)) return;
                      event.preventDefault();
                      const step = event.key === 'ArrowLeft' || event.key === 'ArrowUp' ? -1 : 1;
                      const next = (index + step + QUALITY_OPTIONS.length) % QUALITY_OPTIONS.length;
                      configureSetting({ quality: QUALITY_OPTIONS[next].value });
                      event.currentTarget.parentElement?.querySelectorAll('button')[next]?.focus();
                    }}
                    onClick={() => configureSetting({ quality: option.value })}
                    className={`flex cursor-pointer items-center justify-center gap-1.5 rounded-md py-1.5 text-[12px] font-medium tracking-[0.04em] transition-all ${
                      selected
                        ? 'border border-[#4fd1c5]/55 bg-[#4fd1c5]/16 text-[#f8f4ec] shadow-[inset_0_1px_0_rgba(141,244,234,0.22)]'
                        : 'border border-transparent text-[#d7ccb8]/80 hover:bg-[#f5efe4]/6 hover:text-[#f5efe4]'
                    }`}
                  >
                    <span
                      aria-hidden="true"
                      className={`h-1.5 w-1.5 rotate-45 transition-colors ${
                        selected ? 'bg-[#4fd1c5]' : 'bg-[#d9b26f]/35'
                      }`}
                    />
                    {option.label}
                  </button>
                );
              })}
            </div>
          </div>

          {/* Toggles: Invert Y & Audio */}
          <div className="flex flex-col divide-y divide-[#f5efe4]/10 rounded-lg border border-[#f5efe4]/12 bg-[#081016]/45 px-3.5">
            <div className="flex items-center justify-between py-2.5">
              <span id="calyx-invert-y-label" className="text-[12.5px] font-medium text-[#f0e8da]">
                Invert Y-Axis
              </span>
              <button
                type="button"
                role="switch"
                aria-checked={invertY}
                aria-labelledby="calyx-invert-y-label"
                onClick={() => configureSetting({ invertY: !invertY })}
                className={`relative inline-flex h-6 w-11 shrink-0 cursor-pointer items-center rounded-full border transition-colors ${
                  invertY
                    ? 'border-[#4fd1c5]/70 bg-[#2d9c92]/60'
                    : 'border-[#f5efe4]/22 bg-[#111e26]'
                }`}
              >
                <span
                  aria-hidden="true"
                  className={`inline-block h-4 w-4 rounded-full transition-transform duration-150 ${
                    invertY
                      ? 'translate-x-[22px] bg-[#9bf5ec]'
                      : 'translate-x-[3px] bg-[#dfd4c0]'
                  }`}
                />
              </button>
            </div>

            <div className="flex items-center justify-between py-2.5">
              <span id="calyx-audio-label" className="text-[12.5px] font-medium text-[#f0e8da]">
                Audio
              </span>
              <button
                type="button"
                role="switch"
                aria-checked={audio}
                aria-labelledby="calyx-audio-label"
                onClick={() => configureSetting({ audio: !audio })}
                className={`relative inline-flex h-6 w-11 shrink-0 cursor-pointer items-center rounded-full border transition-colors ${
                  audio
                    ? 'border-[#4fd1c5]/70 bg-[#2d9c92]/60'
                    : 'border-[#f5efe4]/22 bg-[#111e26]'
                }`}
              >
                <span
                  aria-hidden="true"
                  className={`inline-block h-4 w-4 rounded-full transition-transform duration-150 ${
                    audio
                      ? 'translate-x-[22px] bg-[#9bf5ec]'
                      : 'translate-x-[3px] bg-[#dfd4c0]'
                  }`}
                />
              </button>
            </div>
          </div>
        </div>

        {/* Footer Actions */}
        <div className="mt-5 flex flex-col-reverse gap-2.5 border-t border-[#f5efe4]/12 pt-4 sm:flex-row sm:items-center sm:justify-between">
          <button
            type="button"
            onClick={handleReset}
            className="inline-flex cursor-pointer items-center justify-center gap-2 rounded-lg border border-[#d9b26f]/35 bg-[#122029]/60 px-3.5 py-2 text-[12px] font-medium tracking-[0.06em] text-[#ebd9b8] transition-colors hover:border-[#d9b26f]/75 hover:bg-[#192b36] hover:text-[#ffffff]"
          >
            <ResetTrailIcon className="h-4 w-4 shrink-0" />
            <span>Reset Trail</span>
          </button>

          <button
            type="button"
            onClick={handleResume}
            className="calyx-display inline-flex cursor-pointer items-center justify-center rounded-lg border border-[#4fd1c5]/70 bg-[#2ca197]/30 px-5 py-2 text-[12px] font-bold tracking-[0.18em] text-[#f8f4ec] uppercase transition-all hover:border-[#78ebe0] hover:bg-[#35b5aa]/42"
          >
            Resume
          </button>
        </div>
      </div>
    </div>
  );
}
