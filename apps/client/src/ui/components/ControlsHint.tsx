import { useHudStore } from '../store';

interface ControlBinding {
  key: string;
  label: string;
}

const PRIMARY_ROW: ControlBinding[] = [
  { key: 'WASD', label: 'Jog' },
  { key: 'X', label: 'Walk' },
  { key: 'Shift', label: 'Sprint' },
  { key: 'Space', label: 'Dodge' },
];

const SECONDARY_ROW: ControlBinding[] = [
  { key: 'E', label: 'Jump' },
  { key: 'H', label: 'HUD' },
  { key: 'Tab', label: 'Cursor' },
];

const ONLINE_SECONDARY_ROW: ControlBinding[] = [
  ...SECONDARY_ROW,
  { key: 'Enter', label: 'Chat' },
];

function KeyHint({ binding }: { binding: ControlBinding }) {
  return (
    <span className="inline-flex items-center gap-1 sm:gap-1.5">
      <kbd className="calyx-keycap inline-flex min-w-[20px] items-center justify-center rounded-[4px] px-1.5 py-[2px] font-sans text-[9px] leading-none font-semibold tracking-[0.04em] text-[#f6f0e4] sm:min-w-[22px] sm:px-1.5 sm:py-1 sm:text-[11px]">
        {binding.key}
      </kbd>
      <span className="calyx-text-shadow text-[10px] leading-none font-medium tracking-[0.03em] text-[#f9efda] sm:text-[12px]">
        {binding.label}
      </span>
    </span>
  );
}

export function ControlsHint() {
  const locked = useHudStore((s) => s.locked);
  const settingsOpen = useHudStore((s) => s.settingsOpen);
  const online = useHudStore((s) => s.session !== null);
  const secondaryRow = online ? ONLINE_SECONDARY_ROW : SECONDARY_ROW;

  return (
    <aside
      aria-label="Controls"
      className={`pointer-events-none flex flex-col items-end gap-1.5 rounded-lg px-2.5 py-1.5 transition-opacity duration-300 sm:px-3 sm:py-2 ${
        settingsOpen ? 'opacity-25' : locked ? 'opacity-70' : 'opacity-100'
      }`}
      style={{
        background:
          'radial-gradient(ellipse at 70% 60%, rgba(10,18,23,0.52) 0%, rgba(10,18,23,0.18) 78%, rgba(10,18,23,0) 100%)',
      }}
    >
      <div className="flex flex-wrap items-center justify-end gap-x-2 gap-y-1 sm:gap-x-3">
        {PRIMARY_ROW.map((binding) => (
          <KeyHint key={binding.key} binding={binding} />
        ))}
      </div>
      <div className="flex flex-wrap items-center justify-end gap-x-2.5 gap-y-1 sm:gap-x-3.5">
        {secondaryRow.map((binding) => (
          <KeyHint key={binding.key} binding={binding} />
        ))}
      </div>
    </aside>
  );
}
