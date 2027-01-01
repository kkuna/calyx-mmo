import type { MouseEvent, PointerEvent, RefObject } from 'react';
import { useHudStore } from '../store';
import { AudioIcon, LinkFriendsIcon, OrnateGearIcon, PlayersIcon } from '../icons';

interface TopRightControlsProps {
  gearButtonRef: RefObject<HTMLButtonElement | null>;
  playersButtonRef: RefObject<HTMLButtonElement | null>;
  joinButtonRef: RefObject<HTMLButtonElement | null>;
}

export function TopRightControls({
  gearButtonRef,
  playersButtonRef,
  joinButtonRef,
}: TopRightControlsProps) {
  const audio = useHudStore((s) => s.settings.audio);
  const playing = useHudStore((s) => s.locked);
  const settingsOpen = useHudStore((s) => s.settingsOpen);
  const rosterOpen = useHudStore((s) => s.rosterOpen);
  const joinOpen = useHudStore((s) => s.joinOpen);
  const session = useHudStore((s) => s.session);
  const configureSetting = useHudStore((s) => s.configureSetting);
  const toggleSettings = useHudStore((s) => s.toggleSettings);
  const toggleRoster = useHudStore((s) => s.toggleRoster);
  const setJoinOpen = useHudStore((s) => s.setJoinOpen);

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

  const handleToggleRoster = (e: MouseEvent<HTMLButtonElement>): void => {
    e.stopPropagation();
    toggleRoster();
  };

  const handleOpenJoin = (e: MouseEvent<HTMLButtonElement>): void => {
    e.stopPropagation();
    setJoinOpen(!joinOpen);
  };

  const onlineMembers = session
    ? session.members.filter((member) => member.online).length
    : 0;

  return (
    <div className="pointer-events-auto flex flex-col items-end gap-1.5">
      {/* Keep Mute audio -> Open settings first in DOM order to preserve solo Tab navigation */}
      <div className="flex items-center gap-1.5 sm:gap-2">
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

        {session !== null && (
          <button
            ref={playersButtonRef}
            type="button"
            onPointerDown={stopBubble}
            onMouseDown={stopBubble}
            onClick={handleToggleRoster}
            aria-expanded={rosterOpen}
            aria-controls="calyx-players-roster"
            aria-label="Players"
            title="Players in clearing"
            className={`calyx-scrim group inline-flex h-8 cursor-pointer items-center gap-1.5 rounded-full border px-2.5 text-[11.5px] font-semibold text-[#f5efe4] transition-all duration-200 focus-visible:border-[#4fd1c5] sm:h-9 sm:px-3 ${
              rosterOpen
                ? 'border-[#4fd1c5]/75 bg-[#122b32]/88 text-[#9ef6ed]'
                : 'border-[#d9b26f]/35 hover:border-[#d9b26f]/80 hover:bg-[#102029]/75'
            }`}
          >
            <PlayersIcon className="h-[16px] w-[16px] shrink-0" />
            <span className="tabular-nums">{onlineMembers}</span>
          </button>
        )}
      </div>

      {session === null && (
        <button
          ref={joinButtonRef}
          type="button"
          onPointerDown={stopBubble}
          onMouseDown={stopBubble}
          onClick={handleOpenJoin}
          aria-haspopup="dialog"
          aria-expanded={joinOpen}
          aria-controls="calyx-join-dialog"
          title="Join a local multiplayer session with friends"
          className="calyx-scrim calyx-text-shadow inline-flex cursor-pointer items-center gap-1.5 rounded-full border border-[#d9b26f]/32 px-2.5 py-1 text-[11px] font-medium tracking-[0.04em] text-[#efe4cf] transition-colors hover:border-[#d9b26f]/75 hover:bg-[#10212a]/80 hover:text-white"
        >
          <LinkFriendsIcon className="h-3.5 w-3.5 shrink-0" />
          <span>Join friends</span>
        </button>
      )}
    </div>
  );
}
