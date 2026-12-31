import type { MouseEvent, PointerEvent, RefObject } from 'react';
import { useHudStore } from '../store';
import { AudioIcon, OrnateGearIcon } from '../icons';

interface TopRightControlsProps {
  gearButtonRef: RefObject<HTMLButtonElement | null>;
}

export function TopRightControls({ gearButtonRef }: TopRightControlsProps) {
  const audio = useHudStore((s) => s.settings.audio);
  const playing = useHudStore((s) => s.locked);
  const settingsOpen = useHudStore((s) => s.settingsOpen);
  const configureSetting = useHudStore((s) => s.configureSetting);
  const toggleSettings = useHudStore((s) => s.toggleSettings);

  const stopBubble = (e: PointerEvent | MouseEvent): void => {
    e.stopPropagation();
  };

  const handleToggleAudio = (e: MouseEvent<HTMLButtonElement>): void => {
    e.stopPropagation();
    configureSetting({ audio: !audio });
  };

  const handleToggleSettings = (e: MouseEvent<HTMLButtonElement>): void => {
    e.stopPropagation();
    toggleSettings();
  };

  return (
    <div className="pointer-events-auto flex items-center gap-1.5 sm:gap-2">
      <button
        type="button"
        onPointerDown={stopBubble}
        onMouseDown={(event) => {
          if (playing) event.preventDefault();
          stopBubble(event);
        }}
        onClick={handleToggleAudio}
        aria-pressed={audio}
        aria-label={audio ? 'Mute audio' : 'Enable audio'}
        title={audio ? 'Audio on' : 'Audio muted'}
        className="calyx-scrim group relative flex h-8 w-8 cursor-pointer items-center justify-center rounded-full border border-[#f5efe4]/20 text-[#f5efe4] transition-all duration-200 hover:border-[#d9b26f]/70 hover:bg-[#102029]/75 focus-visible:border-[#4fd1c5] sm:h-9 sm:w-9"
      >
        <AudioIcon
          enabled={audio}
          className="h-[17px] w-[17px] transition-transform duration-200 group-hover:scale-105 sm:h-[19px] sm:w-[19px]"
        />
      </button>

      <button
        ref={gearButtonRef}
        type="button"
        onPointerDown={stopBubble}
        onMouseDown={stopBubble}
        onClick={handleToggleSettings}
        aria-haspopup="dialog"
        aria-expanded={settingsOpen}
        aria-controls="calyx-settings-dialog"
        aria-label="Open settings"
        title="Settings"
        className={`calyx-scrim group relative flex h-8 w-8 cursor-pointer items-center justify-center rounded-full border transition-all duration-200 focus-visible:border-[#4fd1c5] sm:h-9 sm:w-9 ${
          settingsOpen
            ? 'border-[#d9b26f]/85 bg-[#12242d]/85'
            : 'border-[#d9b26f]/35 hover:border-[#d9b26f]/80 hover:bg-[#102029]/75'
        }`}
      >
        <OrnateGearIcon
          className={`h-[18px] w-[18px] transition-transform duration-300 sm:h-[20px] sm:w-[20px] ${
            settingsOpen ? 'rotate-45' : 'group-hover:rotate-45'
          }`}
        />
      </button>
    </div>
  );
}
