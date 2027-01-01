import { StrictMode } from 'react';
import { createRoot, type Root } from 'react-dom/client';
import './hud.css';
import { HudApp } from './HudApp';
import { HudRuntimeContext, createHudStore } from './store';
import type {
  ChatChannel,
  ChatLine,
  HudActions,
  HudData,
  HudHandle,
  Member,
  Phase,
  QualityLevel,
  SessionView,
  Settings,
} from './types';

export type {
  ChatChannel,
  ChatLine,
  HudActions,
  HudData,
  HudHandle,
  Member,
  Phase,
  QualityLevel,
  SessionView,
  Settings,
};

export function mountHud(
  container: HTMLElement,
  actions: HudActions,
  settings: Settings,
): HudHandle {
  const store = createHudStore(settings, actions);

  const host = document.createElement('div');
  host.setAttribute('data-calyx-hud-root', '');
  host.style.pointerEvents = 'none';
  container.appendChild(host);

  let root: Root | null = createRoot(host);
  let disposed = false;

  root.render(
    <StrictMode>
      <HudRuntimeContext.Provider value={{ store, actions }}>
        <HudApp />
      </HudRuntimeContext.Provider>
    </StrictMode>,
  );

  return {
    update(patch: Partial<HudData>): void {
      if (disposed) return;
      store.getState().applyUpdate(patch);
    },

    dispose(): void {
      if (disposed) return;
      disposed = true;
      store.getState().cleanup();
      if (root) {
        root.unmount();
        root = null;
      }
      if (host.parentNode === container) {
        container.removeChild(host);
      }
    },
  };
}
