import { useRef } from 'react';
import { useHudActions, useHudStore } from './store';
import { FittingPrompt, Wardrobe } from './components/Wardrobe';
import { BrandWordmark, ObjectiveTracker } from './components/BrandAndObjective';
import { CompassRibbon } from './components/CompassRibbon';
import { TopRightControls } from './components/TopRightControls';
import { ConnectionBadge } from './components/ConnectionBadge';
import { PlayersRoster } from './components/PlayersRoster';
import { ChatPanel } from './components/ChatPanel';
import { JoinFriendsModal } from './components/JoinFriendsModal';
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
  const fitting = useHudStore((s) => s.fitting);
  const view = useHudStore((s) => s.fittingView);
  const showPrompt = useHudStore((s) => s.nearLoom && s.locked);
  const actions = useHudActions();
  const gearButtonRef = useRef<HTMLButtonElement | null>(null);
  const playersButtonRef = useRef<HTMLButtonElement | null>(null);
  const joinButtonRef = useRef<HTMLButtonElement | null>(null);

  const showPlayHud = ready && !error;

  return (
    <div className="calyx-hud pointer-events-none fixed inset-0 z-20 overflow-hidden select-none">
      {showPlayHud && fitting && (
        <Wardrobe
          {...fitting}
          view={view}
          onFit={actions.fit}
          onTurn={actions.turn}
          onInspect={(next) => actions.inspect?.(next)}
          onClose={actions.closeFitting}
        />
      )}
      {showPlayHud && !fitting && (
        <>
          {showPrompt && <FittingPrompt />}
          {/* Top HUD Region: Desktop 3-column layout; objective lifts into top-left on capture */}
          <header className="pointer-events-none fixed inset-x-0 top-0 z-10 px-4 pt-4 md:px-6 md:pt-5">
            <div className="grid grid-cols-[1fr_auto_1fr] items-start gap-x-3">
              <div className="calyx-hud-top-left col-start-1 row-start-1 justify-self-start">
                <div className="calyx-hud-idle">
                  <BrandWordmark />
                </div>
                <div className="calyx-hud-objective">
                  <ObjectiveTracker />
                </div>
              </div>

              <div className="col-start-2 row-start-1 justify-self-center pt-0.5">
                <CompassRibbon />
              </div>

              <div className="calyx-hud-top-right col-start-3 row-start-1 justify-self-end">
                <div className="calyx-hud-idle">
                  <TopRightControls
                    gearButtonRef={gearButtonRef}
                    playersButtonRef={playersButtonRef}
                    joinButtonRef={joinButtonRef}
                  />
                </div>
                <div className="calyx-hud-connection">
                  <ConnectionBadge />
                </div>
              </div>
            </div>
          </header>

          {/* Center Subtle Ivory Reticle */}
          <Reticle />

          {/* Brief Tasteful Relay Activation & Completion Notices */}
          <RelayNotice />

          {/* Contextual Multiplayer Chat Feed & Composer (online guest sessions only) */}
          <ChatPanel />

          {/* Players Roster Popover (online guest sessions only) */}
          <PlayersRoster triggerRef={playersButtonRef} />

          {/* Bottom-Center Click-to-Play / Resume Cue (unlocked only) */}
          <PlayCue />

          {/* Bottom HUD Region: Stamina Left + Concise Controls Right */}
          <footer className="pointer-events-none fixed inset-x-0 bottom-0 z-10 flex items-end justify-between gap-2 px-5 pb-5 md:px-6 md:pb-6">
            <StaminaGauge />
            <div className="calyx-hud-idle">
              <ControlsHint />
            </div>
          </footer>

          {/* Settings Dialog — opens strictly on explicit gear activation */}
          <SettingsModal gearButtonRef={gearButtonRef} />

          {/* Optional Local Multiplayer Entry (offline solo only) */}
          <JoinFriendsModal triggerRef={joinButtonRef} />
        </>
      )}

      {/* Loading & Failure States */}
      <StatusOverlay />
    </div>
  );
}
