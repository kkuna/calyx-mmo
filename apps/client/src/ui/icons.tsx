import type { SVGProps } from 'react';

type IconProps = SVGProps<SVGSVGElement>;

/**
 * Custom geometric Calyx flower / diamond crest in antique gold, fine ivory & turquoise.
 * Echoes the cradling calyx sepal cup beneath a blooming diamond core.
 */
export function CalyxCrestIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 44 44"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      {/* Delicate outer hairline diamond halo */}
      <path
        d="M22 2.2L41.8 22L22 41.8L2.2 22L22 2.2Z"
        stroke="#D9B26F"
        strokeOpacity="0.42"
        strokeWidth="0.95"
      />
      <circle cx="22" cy="2.2" r="1.15" fill="#F5EFE4" />
      <circle cx="41.8" cy="22" r="1.05" fill="#D9B26F" />
      <circle cx="22" cy="41.8" r="1.15" fill="#D9B26F" />
      <circle cx="2.2" cy="22" r="1.05" fill="#D9B26F" />

      {/* Cradling botanical calyx husk / sepal cup */}
      <path
        d="M22 36.8C13.6 33.8 8.8 27.6 8.2 17.6L22 30.2L35.8 17.6C35.2 27.6 30.4 33.8 22 36.8Z"
        stroke="#E9C682"
        strokeWidth="1.4"
        strokeLinejoin="round"
        fill="#D9B26F"
        fillOpacity="0.12"
      />

      {/* Upright blooming diamond petal */}
      <path
        d="M22 5.6L30.2 17.2L22 28.4L13.8 17.2L22 5.6Z"
        stroke="#F6F1E6"
        strokeWidth="1.35"
        strokeLinejoin="round"
        fill="#F6F1E6"
        fillOpacity="0.08"
      />

      {/* Inner turquoise Calyx crystal core */}
      <path
        d="M22 11.4L26.2 17.2L22 23L17.8 17.2L22 11.4Z"
        fill="#4FD1C5"
        fillOpacity="0.34"
        stroke="#80ECE1"
        strokeWidth="1.15"
        strokeLinejoin="round"
      />
      <path d="M22 14.3L24.1 17.2L22 20.1L19.9 17.2L22 14.3Z" fill="#9AF7EE" />
    </svg>
  );
}

/**
 * Geometric relay beacon spire with subtle acoustic / energy arcs.
 */
export function RelayBeaconIcon({
  active = false,
  className,
  ...props
}: IconProps & { active?: boolean }) {
  const accent = active ? '#4FD1C5' : '#D9B26F';
  return (
    <svg
      viewBox="0 0 20 20"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      {/* Signal arcs */}
      <path
        d="M5.6 5.4A6.2 6.2 0 0 1 14.4 5.4"
        stroke={accent}
        strokeWidth="1.15"
        strokeLinecap="round"
        strokeOpacity="0.88"
      />
      <path
        d="M7.5 7.4A3.6 3.6 0 0 1 12.5 7.4"
        stroke={active ? '#7BF2E7' : '#F5EFE4'}
        strokeWidth="1.1"
        strokeLinecap="round"
        strokeOpacity="0.8"
      />
      {/* Spire diamond crown */}
      <path
        d="M10 7.6L12.1 9.8L10 12L7.9 9.8L10 7.6Z"
        fill={active ? '#4FD1C5' : '#F0B95B'}
        fillOpacity="0.32"
        stroke={active ? '#7BF2E7' : '#F0B95B'}
        strokeWidth="1.1"
      />
      {/* Base pylon */}
      <path
        d="M10 12V16.8M6.5 16.8H13.5"
        stroke="#F5EFE4"
        strokeWidth="1.2"
        strokeLinecap="round"
      />
    </svg>
  );
}

/**
 * Amber wayfinder diamond for the compass ribbon.
 */
export function WayfinderDiamondIcon({
  aligned = false,
  className,
  ...props
}: IconProps & { aligned?: boolean }) {
  return (
    <svg
      viewBox="0 0 20 20"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M10 2L17.5 10L10 18L2.5 10L10 2Z"
        fill={aligned ? '#F5C469' : '#E9AD4B'}
        fillOpacity={aligned ? '0.35' : '0.24'}
        stroke={aligned ? '#FFE099' : '#F0B95B'}
        strokeWidth="1.35"
      />
      <path d="M10 5.9L13.8 10L10 14.1L6.2 10L10 5.9Z" fill={aligned ? '#FFF3D1' : '#F6C76E'} />
    </svg>
  );
}

/**
 * Ornate geometric astrolabe / calyx settings gear.
 */
export function OrnateGearIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      {/* 8 fine radial teeth */}
      <path
        d="M12 2.2V4.7M12 19.3V21.8M2.2 12H4.7M19.3 12H21.8M5.07 5.07L6.84 6.84M17.16 17.16L18.93 18.93M18.93 5.07L17.16 6.84M6.84 17.16L5.07 18.93"
        stroke="#D9B26F"
        strokeWidth="1.45"
        strokeLinecap="round"
      />
      {/* Outer sculpted octagonal/circular ring */}
      <circle cx="12" cy="12" r="7.1" stroke="#F5EFE4" strokeWidth="1.25" strokeOpacity="0.92" />
      {/* Inner rotated antique-gold diamond */}
      <path
        d="M12 7.5L16.5 12L12 16.5L7.5 12L12 7.5Z"
        stroke="#D9B26F"
        strokeWidth="1.05"
        strokeOpacity="0.9"
      />
      {/* Center jewel dot */}
      <circle cx="12" cy="12" r="1.65" fill="#F5EFE4" />
    </svg>
  );
}

/**
 * Refined audio toggle icon.
 */
export function AudioIcon({
  enabled,
  className,
  ...props
}: IconProps & { enabled: boolean }) {
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M5.5 9.7H8.8L13.3 5.9V18.1L8.8 14.3H5.5C4.95 14.3 4.5 13.85 4.5 13.3V10.7C4.5 10.15 4.95 9.7 5.5 9.7Z"
        stroke="#F5EFE4"
        strokeWidth="1.3"
        strokeLinejoin="round"
        fill="#F5EFE4"
        fillOpacity={enabled ? '0.12' : '0.04'}
      />
      {enabled ? (
        <>
          <path
            d="M16.1 9.2A3.9 3.9 0 0 1 16.1 14.8"
            stroke="#4FD1C5"
            strokeWidth="1.35"
            strokeLinecap="round"
          />
          <path
            d="M18.4 6.9A7.1 7.1 0 0 1 18.4 17.1"
            stroke="#D9B26F"
            strokeWidth="1.2"
            strokeLinecap="round"
            strokeOpacity="0.82"
          />
        </>
      ) : (
        <path
          d="M16.3 9.5L20.3 14.5M20.3 9.5L16.3 14.5"
          stroke="#D9B26F"
          strokeWidth="1.4"
          strokeLinecap="round"
          strokeOpacity="0.88"
        />
      )}
    </svg>
  );
}

/**
 * Minimalist sprint / kinetic wind glyph beside the stamina gauge.
 */
export function SprintGlyphIcon({
  low = false,
  className,
  ...props
}: IconProps & { low?: boolean }) {
  const stroke = low ? '#E9A260' : '#65E2D6';
  return (
    <svg
      viewBox="0 0 20 20"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      {/* Wind speed lines */}
      <path
        d="M2.8 7H7.2M1.8 10.2H6M3.4 13.4H7.2"
        stroke={stroke}
        strokeOpacity="0.72"
        strokeWidth="1.15"
        strokeLinecap="round"
      />
      {/* Forward kinetic chevrons */}
      <path
        d="M9.4 5.4L13.8 10L9.4 14.6"
        stroke="#F5EFE4"
        strokeWidth="1.4"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      <path
        d="M13.2 6.6L16.5 10L13.2 13.4"
        stroke={stroke}
        strokeWidth="1.35"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    </svg>
  );
}

/**
 * Sculpted custom mouse glyph for the click-to-play / resume cue.
 */
export function MousePlayIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 22 26"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      {/* Mouse body */}
      <rect
        x="4.2"
        y="2.5"
        width="13.6"
        height="21"
        rx="6.8"
        stroke="#F5EFE4"
        strokeWidth="1.25"
        strokeOpacity="0.92"
      />
      {/* Left button subtle amber/gold click fill */}
      <path
        d="M4.8 9.4V9.2C4.8 5.8 7.5 3.1 10.9 3.1H11V10.6H4.8V9.4Z"
        fill="#D9B26F"
        fillOpacity="0.45"
        className="calyx-animate-pulse-soft"
      />
      {/* Divider lines */}
      <path d="M11 2.8V10.8M4.5 10.8H17.5" stroke="#F5EFE4" strokeOpacity="0.55" strokeWidth="1" />
      {/* Center scroll diamond */}
      <path d="M11 6L12.1 7.3L11 8.6L9.9 7.3L11 6Z" fill="#4FD1C5" />
    </svg>
  );
}

/**
 * Minimalist reset trail icon.
 */
export function ResetTrailIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 20 20"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M5.2 6.8A6.2 6.2 0 1 1 4.2 12.1"
        stroke="#D9B26F"
        strokeWidth="1.35"
        strokeLinecap="round"
      />
      <path
        d="M4.6 3.7V7.2H8.1"
        stroke="#F5EFE4"
        strokeWidth="1.35"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      <path d="M10 8.5L11.5 10L10 11.5L8.5 10L10 8.5Z" fill="#4FD1C5" />
    </svg>
  );
}

/**
 * Fractured diamond emblem for error / failure state.
 */
export function SignalLostIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 36 36"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M18 3.5L32.5 18L18 32.5L3.5 18L18 3.5Z"
        stroke="#D9B26F"
        strokeOpacity="0.82"
        strokeWidth="1.25"
      />
      <path
        d="M18 11.5V19.5"
        stroke="#F28C72"
        strokeWidth="1.8"
        strokeLinecap="round"
      />
      <path d="M18 22.8L19.6 24.4L18 26L16.4 24.4L18 22.8Z" fill="#F28C72" />
    </svg>
  );
}

/**
 * Hairline close cross.
 */
export function CloseIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 18 18"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M4.5 4.5L13.5 13.5M13.5 4.5L4.5 13.5"
        stroke="currentColor"
        strokeWidth="1.35"
        strokeLinecap="round"
      />
    </svg>
  );
}

/**
 * Tiny diamond pip used for relay progress and ornamental dividers.
 */
export function DiamondPip({
  lit = false,
  className,
  ...props
}: IconProps & { lit?: boolean }) {
  return (
    <svg
      viewBox="0 0 10 10"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M5 1.1L8.9 5L5 8.9L1.1 5L5 1.1Z"
        fill={lit ? '#4FD1C5' : 'transparent'}
        stroke={lit ? '#8DF4EA' : '#D9B26F'}
        strokeOpacity={lit ? '1' : '0.62'}
        strokeWidth="1.1"
      />
    </svg>
  );
}

/**
 * Compact seekers / party roster icon for the online players control.
 */
export function PlayersIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <circle cx="9.2" cy="8.5" r="2.7" stroke="#F5EFE4" strokeWidth="1.35" />
      <path
        d="M4.2 18.2C4.6 15.1 6.6 13.5 9.2 13.5C11.8 13.5 13.8 15.1 14.2 18.2"
        stroke="#F5EFE4"
        strokeWidth="1.35"
        strokeLinecap="round"
      />
      <circle cx="16.2" cy="9.4" r="2.1" stroke="#D9B26F" strokeWidth="1.25" />
      <path
        d="M14.7 13.9C16.9 14.1 18.8 15.5 19.3 18.2"
        stroke="#D9B26F"
        strokeWidth="1.25"
        strokeLinecap="round"
      />
    </svg>
  );
}

/**
 * Compact peer chat mute / unmute icon for the players roster.
 */
export function MuteIcon({
  muted,
  className,
  ...props
}: IconProps & { muted: boolean }) {
  return (
    <svg
      viewBox="0 0 18 18"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M3.2 4.4H14.8C15.35 4.4 15.8 4.85 15.8 5.4V11.6C15.8 12.15 15.35 12.6 14.8 12.6H7.4L4.2 15V12.6H3.2C2.65 12.6 2.2 12.15 2.2 11.6V5.4C2.2 4.85 2.65 4.4 3.2 4.4Z"
        stroke="currentColor"
        strokeWidth="1.25"
        strokeLinejoin="round"
      />
      {muted ? (
        <path
          d="M3.2 3L14.8 14.6"
          stroke="#F0816B"
          strokeWidth="1.45"
          strokeLinecap="round"
        />
      ) : (
        <path
          d="M6.1 8.5H11.9"
          stroke="#4FD1C5"
          strokeWidth="1.25"
          strokeLinecap="round"
        />
      )}
    </svg>
  );
}

/**
 * Compact retry / reconnect circular arrow icon.
 */
export function ReconnectIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 16 16"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M3.6 5.6A5 5 0 1 1 3.3 9.7"
        stroke="currentColor"
        strokeWidth="1.4"
        strokeLinecap="round"
      />
      <path
        d="M3.1 2.9V5.9H6.1"
        stroke="#84EFE5"
        strokeWidth="1.4"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    </svg>
  );
}

/**
 * Geometric lantern-link crest for the optional offline Join Friends trigger.
 */
export function LinkFriendsIcon({ className, ...props }: IconProps) {
  return (
    <svg
      viewBox="0 0 22 22"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      aria-hidden="true"
      className={className}
      {...props}
    >
      <path
        d="M7.2 5.4L11.6 11L7.2 16.6L2.8 11L7.2 5.4Z"
        stroke="#D9B26F"
        strokeWidth="1.25"
        strokeLinejoin="round"
      />
      <path
        d="M14.8 5.4L19.2 11L14.8 16.6L10.4 11L14.8 5.4Z"
        stroke="#4FD1C5"
        strokeWidth="1.25"
        strokeLinejoin="round"
      />
      <circle cx="11" cy="11" r="1.4" fill="#F5EFE4" />
    </svg>
  );
}
