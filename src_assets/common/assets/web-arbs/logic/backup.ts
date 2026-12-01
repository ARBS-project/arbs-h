// ARBS-H 0.3.3 (H033 #7, EA-H033-R-01): "설정 백업" card on 관리 > 계정·화면 모양.
// Export = a JSON file made in the browser (no server write, no request outside ARBS-H) with only the allow-listed
// sunshine.conf keys and, when "앱 목록 포함" is ticked (off by default), the app list. Import = the browser reads the
// file, the page shows every value that would change (app command lines exactly as written in the file), and only
// after "적용" are the allowed keys sent with PATCH /api/config (and the apps with POST /api/apps).
// Never in a backup: account / password / salt / session tokens / pairing certificates / paired devices / addresses
// (keys and values that look like an address), the web UI port and who may open the web UI.
import { SETTING_KEYS, readSettings, serialize, type SettingKey } from './config.ts';

export const BACKUP_FORMAT = 'arbs-h-settings-backup';
export const BACKUP_VERSION = 1;

/** Remote-access keys a backup may carry (the remote wizard's switches; not the port, not origin_web_ui_allowed). */
export const BACKUP_REMOTE_KEYS = ['upnp', 'enable_pairing', 'lan_encryption_mode', 'wan_encryption_mode'] as const;

/** Every sunshine.conf key that can be in a backup. */
export const BACKUP_KEYS: readonly string[] = [...SETTING_KEYS, ...BACKUP_REMOTE_KEYS];

/** Kept out even if a file has them (documents the rule; the allow list already leaves them out). */
export const NEVER_BACKED_UP = [
  'credentials_file',
  'file_state',
  'file_apps',
  'pkey',
  'cert',
  'origin_web_ui_allowed',
  'port',
  'external_ip',
  'sunshine_name',
] as const;

const SECRET_WORDS = /pass|salt|token|secret|cred|cert|pkey|key_?file|cookie|session_id/i;
const IPV4 = /\b\d{1,3}(\.\d{1,3}){3}\b/;
const IPV6 = /\b[0-9a-f]{1,4}(:[0-9a-f]{0,4}){2,7}\b/i;

/** A value that looks like an address is never written into or read from a backup. */
export function looksLikeAddress(value: string): boolean {
  return IPV4.test(value) || IPV6.test(value);
}

export function allowedKey(key: string): boolean {
  return BACKUP_KEYS.includes(key) && !(NEVER_BACKED_UP as readonly string[]).includes(key) && !SECRET_WORDS.test(key);
}

function boolText(value: unknown): string {
  const text = String(value ?? '').trim().toLowerCase();
  return ['true', 'yes', 'enable', 'enabled', 'on', '1'].includes(text) ? 'enabled' : 'disabled';
}

/** One value as it is written to sunshine.conf; null = not a value this key can take. */
export function normalizeValue(key: string, value: unknown): string | null {
  if (value === undefined || value === null || typeof value === 'object') return null;
  const text = String(value).trim();
  if (!text || looksLikeAddress(text)) return null;
  if ((SETTING_KEYS as readonly string[]).includes(key)) {
    const parsed = readSettings({ [key]: text });
    return serialize(key as SettingKey, parsed[key as SettingKey]);
  }
  switch (key) {
    case 'upnp':
    case 'enable_pairing':
      return boolText(text);
    case 'lan_encryption_mode':
    case 'wan_encryption_mode':
      return ['0', '1', '2'].includes(text) ? text : null;
  }
  return null;
}

/** App fields the server adds itself (not part of a backup). */
const APP_TRANSIENT = ['id', 'index', 'image-version', 'playnite-icon-version', 'remote-session'];

export type BackupApp = Record<string, unknown> & { name?: string; uuid?: string };

export interface BackupFile {
  format: typeof BACKUP_FORMAT;
  version: number;
  product: 'ARBS-H';
  product_version: string;
  created: string;
  settings: Record<string, string>;
  apps?: BackupApp[];
}

/** Apps for a backup: user apps only (the server makes the input / monitor apps itself), without server fields. */
export function backupApps(apps: Record<string, unknown>[]): BackupApp[] {
  return apps
    .filter((app) => !app['remote-session'])
    .map((app) => {
      const copy: BackupApp = {};
      for (const [k, v] of Object.entries(app)) if (!APP_TRANSIENT.includes(k)) copy[k] = v;
      return copy;
    });
}

/** Build the backup object from GET /api/config (raw strings) and, when asked, GET /api/apps. */
export function makeBackup(
  config: Record<string, unknown>,
  productVersion: string,
  apps: Record<string, unknown>[] | null,
  now: Date,
): BackupFile {
  const settings: Record<string, string> = {};
  for (const key of BACKUP_KEYS) {
    if (!allowedKey(key) || !(key in config)) continue;  // missing = server default, nothing to keep
    const value = normalizeValue(key, config[key]);
    if (value !== null) settings[key] = value;
  }
  const out: BackupFile = {
    format: BACKUP_FORMAT,
    version: BACKUP_VERSION,
    product: 'ARBS-H',
    product_version: productVersion,
    created: now.toISOString(),
    settings,
  };
  if (apps) out.apps = backupApps(apps);
  return out;
}

export function backupFileName(now: Date): string {
  const pad = (n: number) => String(n).padStart(2, '0');
  return `arbs-h-settings-${now.getFullYear()}${pad(now.getMonth() + 1)}${pad(now.getDate())}-${pad(now.getHours())}${pad(now.getMinutes())}.json`;
}

export type ParseError = 'not_json' | 'not_backup' | 'newer_version';

export interface ParsedBackup {
  ok: true;
  version: number;
  productVersion: string;
  settings: Record<string, string>;
  /** Keys in the file that are not imported (not allowed, or a value this key cannot take). */
  ignored: string[];
  apps: BackupApp[] | null;
}

export function parseBackup(text: string): ParsedBackup | { ok: false; error: ParseError } {
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    return { ok: false, error: 'not_json' };
  }
  const file = (raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : {}) as Record<string, unknown>;
  if (file.format !== BACKUP_FORMAT || !Number.isInteger(file.version) || !file.settings || typeof file.settings !== 'object') {
    return { ok: false, error: 'not_backup' };
  }
  if ((file.version as number) > BACKUP_VERSION) return { ok: false, error: 'newer_version' };
  const settings: Record<string, string> = {};
  const ignored: string[] = [];
  for (const [key, value] of Object.entries(file.settings as Record<string, unknown>)) {
    const normalized = allowedKey(key) ? normalizeValue(key, value) : null;
    if (normalized === null) ignored.push(key);
    else settings[key] = normalized;
  }
  let apps: BackupApp[] | null = null;
  if (Array.isArray(file.apps)) {
    apps = backupApps(file.apps.filter((a): a is Record<string, unknown> => Boolean(a && typeof a === 'object' && !Array.isArray(a))));
  }
  return {
    ok: true,
    version: file.version as number,
    productVersion: typeof file.product_version === 'string' ? file.product_version : '',
    settings,
    ignored,
    apps,
  };
}

export interface SettingChange {
  key: string;
  before: string;  // '' = not set (server default)
  after: string;
}

/** Settings that would change (current GET /api/config values compared as the server writes them). */
export function settingChanges(config: Record<string, unknown>, backup: ParsedBackup): SettingChange[] {
  const out: SettingChange[] = [];
  for (const key of BACKUP_KEYS) {
    if (!(key in backup.settings)) continue;
    const before = key in config ? (normalizeValue(key, config[key]) ?? String(config[key] ?? '')) : '';
    const after = backup.settings[key];
    if (before !== after) out.push({ key, before, after });
  }
  return out;
}

export interface AppCommand {
  label: 'cmd' | 'do' | 'undo' | 'detached';
  text: string;  // exactly as in the file
}

export interface AppChange {
  name: string;
  action: 'add' | 'update';
  commands: AppCommand[];
  elevated: boolean;
}

function rawText(value: unknown): string {
  return typeof value === 'string' ? value : Array.isArray(value) ? value.map((v) => String(v)).join(' ') : value == null ? '' : JSON.stringify(value);
}

/** Every command an app would run, word for word, for the preview. */
export function appCommands(app: BackupApp): AppCommand[] {
  const out: AppCommand[] = [];
  if (app.cmd !== undefined && rawText(app.cmd) !== '') out.push({ label: 'cmd', text: rawText(app.cmd) });
  if (Array.isArray(app['prep-cmd'])) {
    for (const step of app['prep-cmd'] as unknown[]) {
      const s = (step && typeof step === 'object' ? step : {}) as Record<string, unknown>;
      if (rawText(s.do) !== '') out.push({ label: 'do', text: rawText(s.do) });
      if (rawText(s.undo) !== '') out.push({ label: 'undo', text: rawText(s.undo) });
    }
  }
  if (Array.isArray(app.detached)) {
    for (const d of app.detached as unknown[]) if (rawText(d) !== '') out.push({ label: 'detached', text: rawText(d) });
  }
  return out;
}

/** Apps in the file: added or replaced (matched by uuid). Apps not in the file are left as they are. */
export function appChanges(current: Record<string, unknown>[], apps: BackupApp[]): AppChange[] {
  const uuids = new Set(current.map((a) => (typeof a.uuid === 'string' ? a.uuid : '')).filter(Boolean));
  return apps.map((app) => ({
    name: typeof app.name === 'string' ? app.name : '',
    action: typeof app.uuid === 'string' && uuids.has(app.uuid) ? 'update' : 'add',
    commands: appCommands(app),
    elevated: app.elevated === true || app.elevated === 'true',
  }));
}

/** PATCH /api/config body: only the changed, allowed keys. */
export function importPatch(changes: SettingChange[]): Record<string, string> {
  const body: Record<string, string> = {};
  for (const c of changes) if (allowedKey(c.key)) body[c.key] = c.after;
  return body;
}
