// ARBS-H 0.3.3 (H033 #2, #3, P1 plan A): `last_attempt` of GET /api/network/diagnostics (src/arbs_network_diagnostics.h).
// What the server itself saw during the last connection attempt: for each forwarded port whether anything arrived,
// the audio-port warning (video ping came, nothing on UDP base+11 after 5 s), and the requested vs captured size.
// Read from the local ARBS-H only (no request outside). The source is a kind, never an address.

export type AttemptRole = 'https' | 'http' | 'rtsp' | 'video' | 'control' | 'audio';
export type AttemptSource = 'lan' | 'cgnat' | 'outside' | 'unknown';
// 0.3.4 (H034 D3): 'mode_differs' = the virtual display was found and set, but its mode after that is not the request.
export type VirtualDisplayState = 'ready' | 'skipped' | 'mode_differs' | 'unknown';
const VIRTUAL_DISPLAY_STATES: readonly VirtualDisplayState[] = ['ready', 'skipped', 'mode_differs'];

export interface AttemptPort {
  role: AttemptRole;
  proto: 'TCP' | 'UDP';
  port: number;
  received: boolean;
}

export interface AttemptMode {
  width: number;
  height: number;
  fps?: number;
}

export interface LastAttempt {
  started: boolean;
  ageS: number;
  source: AttemptSource;
  ports: AttemptPort[];
  audioWarning: boolean;
  audioPort: number;
  requested: AttemptMode | null;
  capture: AttemptMode | null;
  virtualDisplay: VirtualDisplayState;
  displayDiffers: boolean;
}

const ROLES: readonly AttemptRole[] = ['https', 'http', 'rtsp', 'video', 'control', 'audio'];
const SOURCES: readonly AttemptSource[] = ['lan', 'cgnat', 'outside', 'unknown'];

function int(value: unknown): number {
  return Number.isInteger(value) ? (value as number) : 0;
}

function mode(value: unknown, withFps: boolean): AttemptMode | null {
  const m = (value && typeof value === 'object' ? value : null) as Record<string, unknown> | null;
  if (!m || int(m.width) <= 0 || int(m.height) <= 0) return null;
  return withFps ? { width: int(m.width), height: int(m.height), fps: int(m.fps) } : { width: int(m.width), height: int(m.height) };
}

/** null = the server has no record (or an older ARBS-H without `last_attempt`). */
export function readAttempt(diagnostics: unknown): LastAttempt | null {
  const d = (diagnostics && typeof diagnostics === 'object' ? diagnostics : {}) as Record<string, unknown>;
  const a = d.last_attempt;
  if (!a || typeof a !== 'object') return null;
  const r = a as Record<string, any>;
  const ports: AttemptPort[] = Array.isArray(r.ports)
    ? r.ports
        .filter((p: any) => p && ROLES.includes(p.role) && Number.isInteger(p.port))
        .map((p: any) => ({ role: p.role, proto: p.proto === 'UDP' ? 'UDP' : 'TCP', port: p.port, received: p.received === true }))
    : [];
  const display = (r.display && typeof r.display === 'object' ? r.display : {}) as Record<string, unknown>;
  return {
    started: r.started === true,
    ageS: Math.max(0, int(r.age_s)),
    source: SOURCES.includes(r.source) ? r.source : 'unknown',
    ports,
    audioWarning: r.audio_missing_warning === true,
    audioPort: int(r.audio_port),
    requested: mode(display.requested, true),
    capture: mode(display.capture, false),
    virtualDisplay: VIRTUAL_DISPLAY_STATES.includes(display.virtual_display as VirtualDisplayState)
      ? (display.virtual_display as VirtualDisplayState)
      : 'unknown',
    displayDiffers: display.differs === true,
  };
}

export function modeText(m: AttemptMode | null): string {
  if (!m) return '';
  return m.fps ? `${m.width}×${m.height} · ${m.fps} fps` : `${m.width}×${m.height}`;
}

/** Rough age for the screen: seconds below a minute, then minutes, then hours. */
export function ageParts(seconds: number): { unit: 's' | 'm' | 'h'; n: number } {
  if (seconds < 60) return { unit: 's', n: seconds };
  if (seconds < 3600) return { unit: 'm', n: Math.floor(seconds / 60) };
  return { unit: 'h', n: Math.floor(seconds / 3600) };
}

/** Status page: warnings worth showing for the last attempt (audio port missing, size not as requested). */
export function attemptWarnings(attempt: LastAttempt | null): ('audio' | 'display')[] {
  if (!attempt || !attempt.started) return [];
  const out: ('audio' | 'display')[] = [];
  if (attempt.audioWarning) out.push('audio');
  if (attempt.displayDiffers) out.push('display');
  return out;
}
