import { useHudStore } from '../store';

export function Reticle() {
  const ready = useHudStore((s) => s.ready);
  const error = useHudStore((s) => s.error);
  const locked = useHudStore((s) => s.locked);
  const settingsOpen = useHudStore((s) => s.settingsOpen);
  const joinOpen = useHudStore((s) => s.joinOpen);

  if (!ready || error || settingsOpen || joinOpen) return null;

  return (
    <div
      aria-hidden="true"
      className={`pointer-events-none fixed top-1/2 left-1/2 z-10 -translate-x-1/2 -translate-y-1/2 transition-opacity duration-250 ${
        locked ? 'opacity-90' : 'opacity-45'
      }`}
    >
      <svg viewBox="0 0 24 24" className="h-5 w-5" fill="none" xmlns="http://www.w3.org/2000/svg">
        {/* Whisper-thin cardinal ticks */}
        <path
          d="M12 4.8V7.2M12 16.8V19.2M4.8 12H7.2M16.8 12H19.2"
          stroke="rgba(8,14,18,0.55)"
          strokeWidth="2.1"
          strokeLinecap="round"
        />
        <path
          d="M12 5V7.1M12 16.9V19M5 12H7.1M16.9 12H19"
          stroke="#F5EFE4"
          strokeOpacity="0.72"
          strokeWidth="1"
          strokeLinecap="round"
        />
        {/* Crisp central ivory point with soft dark contrast halo */}
        <circle cx="12" cy="12" r="2.2" fill="rgba(8,14,18,0.5)" />
        <circle cx="12" cy="12" r="1.25" fill="#F8F3EA" />
      </svg>
    </div>
  );
}
