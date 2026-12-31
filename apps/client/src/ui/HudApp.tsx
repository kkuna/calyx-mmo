import { useRef } from 'react';
import { useHudStore } from './store';
import { BrandWordmark, ObjectiveTracker } from './components/BrandAndObjective';
import { CompassRibbon } from './components/CompassRibbon';
import { TopRightControls } from './components/TopRightControls';
import { StaminaGauge } from './components/StaminaGauge';
import { ControlsHint } from './components/ControlsHint';
import { PlayCue } from './components/PlayCue';
import { Reticle } from './components/Reticle';
import { RelayNotice } from './components/RelayNotice';
import { SettingsModal } from './components/SettingsModal';
import { StatusOverlay } from './components/StatusOverlay';

export function HudApp() {
  const ready = useHudStore((s) => s.ready);
  const error = useHudStore((s) => s.error);
  const gearButtonRef = useRef<HTMLButtonElement | null>(null);

  const showPlayHud = ready && !error;

  return (
    <div className="calyx-hud pointer-events-none fixed inset-0 z-20 overflow-hidden select-none">
      {showPlayHud && (
        <>
          {/* Top HUD Region: Responsive 3-column on sm+, stacked non-overlapping down to 320px */}
          <header className="pointer-events-none fixed inset-x-0 top-0 z-10 px-3 pt-2.5 sm:px-4 sm:pt-4 md:px-6 md:pt-5">
            <div className="grid grid-cols-[1fr_auto] items-start gap-y-1.5 sm:grid-cols-[1fr_auto_1fr] sm:gap-x-3 sm:gap-y-0">
              <div className="col-start-1 row-start-1 justify-self-start">
                <BrandWordmark />
              </div>

              <div className="col-start-2 row-start-1 justify-self-end sm:col-start-3">
                <TopRightControls gearButtonRef={gearButtonRef} />
              </div>

              <div className="col-span-2 row-start-2 justify-self-center sm:col-span-1 sm:col-start-2 sm:row-start-1 sm:pt-0.5">
                <CompassRibbon />
              </div>

              <div className="col-span-2 row-start-3 justify-self-start sm:col-span-1 sm:col-start-1 sm:row-start-2 sm:mt-2.5">
                <ObjectiveTracker />
              </div>
            </div>
          </header>

          {/* Center Subtle Ivory Reticle */}
          <Reticle />

          {/* Brief Tasteful Relay Activation & Completion Notices */}
          <RelayNotice />

          {/* Bottom-Center Click-to-Play / Resume Cue (unlocked only) */}
          <PlayCue />

          {/* Bottom HUD Region: Stamina Left + Concise Controls Right */}
          <footer className="pointer-events-none fixed inset-x-0 bottom-0 z-10 flex items-end justify-between gap-2 px-3 pb-3 sm:px-5 sm:pb-5 md:px-6 md:pb-6">
            <StaminaGauge />
            <ControlsHint />
          </footer>

          {/* Settings Dialog — opens strictly on explicit gear activation */}
          <SettingsModal gearButtonRef={gearButtonRef} />
        </>
      )}

      {/* Loading & Failure States */}
      <StatusOverlay />
    </div>
  );
}
