import { useHudStore } from '../store';
import { clamp } from '../types';
import { SprintGlyphIcon } from '../icons';

export function StaminaGauge() {
  const stamina = useHudStore((s) => s.stamina);
  const pct = clamp(stamina, 0, 100);
  const isLow = pct < 25;

  return (
    <div
      role="progressbar"
      aria-label="Stamina"
      aria-valuemin={0}
      aria-valuemax={100}
      aria-valuenow={Math.round(pct)}
      className="calyx-scrim pointer-events-none inline-flex items-center gap-2 rounded-full border border-[#f5efe4]/15 px-2.5 py-1.5 sm:gap-2.5 sm:px-3.5 sm:py-2"
    >
      <SprintGlyphIcon
        low={isLow}
        className={`h-3.5 w-3.5 shrink-0 sm:h-4 sm:w-4 ${isLow ? 'calyx-animate-low-stamina' : ''}`}
      />

      <div className="relative flex items-center">
        <span
          aria-hidden="true"
          className="h-1.5 w-1.5 shrink-0 rotate-45 border border-[#d9b26f]/70 bg-[#0b141a]"
        />

        <div className="relative mx-1 h-[5px] w-[72px] overflow-hidden rounded-full bg-[#091217]/85 ring-1 ring-[#f5efe4]/15 sm:h-[6px] sm:w-[136px] md:w-[164px]">
          <div
            className="h-full rounded-full transition-[width,background-color] duration-100 ease-out"
            style={{
              width: `${pct.toFixed(1)}%`,
              background: isLow
                ? 'linear-gradient(90deg, #cf7742 0%, #f0b169 100%)'
                : 'linear-gradient(90deg, #27a79c 0%, #4fd1c5 65%, #9bf5ec 100%)',
              boxShadow: isLow
                ? '0 0 8px rgba(240, 177, 105, 0.55)'
                : '0 0 10px rgba(79, 209, 197, 0.55)',
            }}
          />
          {/* Each full section pays for one dodge. */}
          {[25, 50, 75].map(mark => (
            <span key={mark} className="absolute inset-y-0 w-px bg-slate-950/75" style={{ left: mark + '%' }} />
          ))}
        </div>

        <span
          aria-hidden="true"
          className="h-1.5 w-1.5 shrink-0 rotate-45 border border-[#d9b26f]/70 bg-[#0b141a]"
        />
      </div>
    </div>
  );
}
