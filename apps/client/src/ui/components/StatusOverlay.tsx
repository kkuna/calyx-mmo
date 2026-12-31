import { useEffect, useState, type KeyboardEvent, type MouseEvent, type PointerEvent } from 'react';
import { useHudActions, useHudStore } from '../store';
import { CalyxCrestIcon, ResetTrailIcon, SignalLostIcon } from '../icons';

export function StatusOverlay() {
  const ready = useHudStore((s) => s.ready);
  const error = useHudStore((s) => s.error);
  const quality = useHudStore((s) => s.settings.quality);
  const configureSetting = useHudStore((s) => s.configureSetting);
  const actions = useHudActions();

  const [renderLoading, setRenderLoading] = useState(!ready);

  useEffect(() => {
    if (!ready) {
      setRenderLoading(true);
      return undefined;
    }
    const timer = setTimeout(() => {
      setRenderLoading(false);
    }, 420);
    return () => clearTimeout(timer);
  }, [ready]);

  const stopBubble = (e: PointerEvent | MouseEvent): void => {
    e.stopPropagation();
  };

  const stopKeyBubble = (e: KeyboardEvent<HTMLDivElement>): void => {
    e.stopPropagation();
  };

  if (error) {
    return (
      <div
        role="alertdialog"
        aria-modal="true"
        aria-labelledby="calyx-error-title"
        aria-describedby="calyx-error-message"
        onPointerDown={stopBubble}
        onMouseDown={stopBubble}
        onClick={stopBubble}
        onKeyDown={stopKeyBubble}
        onKeyUp={stopKeyBubble}
        className="pointer-events-auto fixed inset-0 z-50 flex items-center justify-center bg-[#070e13]/78 p-4 backdrop-blur-md"
      >
        <div className="calyx-panel calyx-animate-modal flex w-full max-w-[380px] flex-col items-center rounded-2xl p-6 text-center">
          <SignalLostIcon className="h-10 w-10" />

          <h2
            id="calyx-error-title"
            className="calyx-display mt-3 text-[16px] font-bold tracking-[0.2em] text-[#f6f1e6] uppercase"
          >
            Signal Interrupted
          </h2>

          <p
            id="calyx-error-message"
            className="mt-2.5 text-[12.5px] leading-relaxed text-[#e1d6c3]/90"
          >
            {error}
          </p>

          <div className="mt-5 flex w-full flex-col gap-2 sm:flex-row sm:justify-center">
            {quality !== 'low' && (
              <button
                type="button"
                onClick={() => {
                  configureSetting({ quality: 'low' });
                  window.location.reload();
                }}
                className="inline-flex cursor-pointer items-center justify-center rounded-lg border border-[#d9b26f]/40 bg-[#122029]/70 px-4 py-2 text-[12px] font-medium tracking-[0.06em] text-[#ebd9b8] transition-colors hover:border-[#d9b26f]/80 hover:bg-[#192b36]"
              >
                Switch to Low &amp; Reload
              </button>
            )}

            <button
              type="button"
              onClick={() => {
                actions.reset();
                window.location.reload();
              }}
              className="calyx-display inline-flex cursor-pointer items-center justify-center gap-2 rounded-lg border border-[#4fd1c5]/65 bg-[#2ca197]/28 px-5 py-2 text-[12px] font-bold tracking-[0.16em] text-[#f8f4ec] uppercase transition-colors hover:border-[#78ebe0] hover:bg-[#35b5aa]/40"
            >
              <ResetTrailIcon className="h-4 w-4" />
              <span>Reload</span>
            </button>
          </div>
        </div>
      </div>
    );
  }

  if (!renderLoading) {
    return null;
  }

  return (
    <div
      role="status"
      aria-live="polite"
      onPointerDown={ready ? undefined : stopBubble}
      onMouseDown={ready ? undefined : stopBubble}
      onClick={ready ? undefined : stopBubble}
      className={`fixed inset-0 z-30 flex items-center justify-center bg-[#091217]/72 p-4 backdrop-blur-[5px] transition-opacity duration-400 ${
        ready ? 'pointer-events-none opacity-0' : 'pointer-events-auto opacity-100'
      }`}
    >
      <div className="calyx-scrim flex flex-col items-center rounded-2xl border border-[#d9b26f]/30 px-8 py-6 text-center">
        <div className="relative flex h-12 w-12 items-center justify-center">
          <div
            aria-hidden="true"
            className="calyx-animate-spin-slow absolute inset-0 rounded-full border border-dashed border-[#d9b26f]/40"
          />
          <CalyxCrestIcon className="h-10 w-10 drop-shadow-[0_0_12px_rgba(79,209,197,0.4)]" />
        </div>

        <div className="calyx-display calyx-text-shadow mt-3.5 text-[18px] font-bold tracking-[0.32em] text-[#f6f1e6]">
          CALYX
        </div>

        <div className="mt-2 flex items-center gap-2">
          <span className="h-[1px] w-5 bg-[#d9b26f]/55" aria-hidden="true" />
          <span className="text-[10.5px] font-medium tracking-[0.18em] text-[#e1d6c3]/90 uppercase">
            Awakening Emerald Reach
          </span>
          <span className="h-[1px] w-5 bg-[#d9b26f]/55" aria-hidden="true" />
        </div>
      </div>
    </div>
  );
}
