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

// ---------------------------------------------------------------------------------------------
// Apps (H033 verification F1): only the app fields below go into a backup and only they are sent back on import, and
// every one of them is shown in the preview word for word. Command fields = everything ARBS-H runs for an app
// (src/process.cpp: cmd, working-dir, prep-cmd do/undo, state-cmd do/undo, detached). config-overrides (per-app
// sunshine.conf values while the app runs) is limited to the backup's allowed conf keys. Any other field of a file is
// dropped and listed as "not imported".
// ---------------------------------------------------------------------------------------------
export type BackupApp = Record<string, unknown> & { name?: string; uuid?: string };

/** Single-value app fields kept (string / number / boolean only). uuid matches the app on import. */
export const APP_PLAIN_FIELDS = [
  'uuid',
  'name',
  'cmd',
  'working-dir',
  'image-path',
  'elevated',
  'auto-detach',
  'wait-all',
  'exit-timeout',
  'exclude-global-prep-cmd',
  'exclude-global-state-cmd',
  'terminate-on-pause',
  'dualsense-haptics',
] as const;
/** Command lists: [{ do, undo, elevated }] (only these three keys are kept). */
export const APP_STEP_FIELDS = ['prep-cmd', 'state-cmd'] as const;
/** Fields whose value is a command ARBS-H runs on this PC. */
export const APP_COMMAND_KEYS = ['cmd', 'working-dir', 'prep-cmd', 'state-cmd', 'detached'] as const;

function scalar(value: unknown): boolean {
  return typeof value === 'string' || typeof value === 'number' || typeof value === 'boolean';
}

/** One app reduced to the allowed fields; `dropped` = field names of the input that are not kept. */
export function sanitizeApp(app: Record<string, unknown>): { app: BackupApp; dropped: string[] } {
  const out: BackupApp = {};
  const dropped: string[] = [];
  for (const [key, value] of Object.entries(app)) {
    if ((APP_PLAIN_FIELDS as readonly string[]).includes(key) && scalar(value)) {
      out[key] = value;
    } else if ((APP_STEP_FIELDS as readonly string[]).includes(key) && Array.isArray(value)) {
      out[key] = value
        .filter((step) => step && typeof step === 'object' && !Array.isArray(step))
        .map((step) => {
          const s = step as Record<string, unknown>;
          const kept: Record<string, unknown> = {};
          if (typeof s.do === 'string') kept.do = s.do;
          if (typeof s.undo === 'string') kept.undo = s.undo;
          if (typeof s.elevated === 'boolean' || s.elevated === 'true' || s.elevated === 'false') kept.elevated = s.elevated === true || s.elevated === 'true';
          return kept;
        });
    } else if (key === 'detached' && Array.isArray(value)) {
      out[key] = value.filter((d) => typeof d === 'string');
    } else if (key === 'config-overrides' && value && typeof value === 'object' && !Array.isArray(value)) {
      const overrides: Record<string, string> = {};
      for (const [k, v] of Object.entries(value as Record<string, unknown>)) {
        const normalized = allowedKey(k) ? normalizeValue(k, v) : null;
        if (normalized === null) dropped.push(`config-overrides.${k}`);
        else overrides[k] = normalized;
      }
      if (Object.keys(overrides).length) out[key] = overrides;
    } else {
      dropped.push(key);
    }
  }
  return { app: out, dropped };
}

export interface AppField {
  key: string;  // 'cmd', 'prep-cmd[1].do', 'config-overrides.gamepad', ...
  text: string;  // exactly what is sent
  command: boolean;  // ARBS-H runs it
}

/** Every field the import sends for this app (uuid excepted, it only matches the app), in a stable order. */
export function appFields(app: BackupApp): AppField[] {
  const out: AppField[] = [];
  const isCommand = (key: string) => (APP_COMMAND_KEYS as readonly string[]).includes(key);
  for (const key of APP_PLAIN_FIELDS) {
    if (key === 'uuid' || !(key in app)) continue;
    out.push({ key, text: String(app[key]), command: isCommand(key) });
  }
  for (const key of APP_STEP_FIELDS) {
    const steps = Array.isArray(app[key]) ? (app[key] as Record<string, unknown>[]) : [];
    steps.forEach((step, i) => {
      for (const part of ['do', 'undo', 'elevated'] as const) {
        if (part in step) out.push({ key: `${key}[${i + 1}].${part}`, text: String(step[part]), command: part !== 'elevated' });
      }
    });
  }
  const detached = Array.isArray(app.detached) ? (app.detached as string[]) : [];
  detached.forEach((d, i) => out.push({ key: `detached[${i + 1}]`, text: d, command: true }));
  const overrides = (app['config-overrides'] ?? {}) as Record<string, string>;
  for (const [k, v] of Object.entries(overrides)) out.push({ key: `config-overrides.${k}`, text: v, command: false });
  return out;
}

export interface BackupFile {
  format: typeof BACKUP_FORMAT;
  version: number;
  product: 'ARBS-H';
  product_version: string;
  created: string;
  settings: Record<string, string>;
  apps?: BackupApp[];
}

/** Apps for a backup: user apps only (the server makes the input / monitor apps itself), allowed fields only. */
export function backupApps(apps: Record<string, unknown>[]): BackupApp[] {
  return apps.filter((app) => !app['remote-session']).map((app) => sanitizeApp(app).app);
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
  /** Apps exactly as they will be sent (allowed fields only). */
  apps: BackupApp[] | null;
  /** App fields of the file that are not imported ("<app name>: <field>"). */
  ignoredAppFields: string[];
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
  const ignoredAppFields: string[] = [];
  if (Array.isArray(file.apps)) {
    apps = [];
    for (const raw of file.apps) {
      if (!raw || typeof raw !== 'object' || Array.isArray(raw) || (raw as Record<string, unknown>)['remote-session']) continue;
      const { app, dropped } = sanitizeApp(raw as Record<string, unknown>);
      const label = typeof app.name === 'string' && app.name ? app.name : '?';
      for (const field of dropped) ignoredAppFields.push(`${label}: ${field}`);
      apps.push(app);
    }
  }
  return {
    ok: true,
    version: file.version as number,
    productVersion: typeof file.product_version === 'string' ? file.product_version : '',
    settings,
    ignored,
    apps,
    ignoredAppFields,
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

export interface AppChange {
  name: string;
  /** uuid in the file ('' = none): an "update" must still find this app when it is applied (H034 D5). */
  uuid: string;
  action: 'add' | 'update';
  /** Every field the file sets, word for word (commands marked). */
  fields: AppField[];
  /**
   * EA-H033-R-03 (1): same uuid already on this host -> the fields the file does not set keep the host's current value
   * (sent back unchanged, e.g. allow-client-commands). Their names, for the preview.
   */
  kept: string[];
  elevated: boolean;
}

/** Fields the server adds itself (never sent back). Same list as logic/apps.ts savePayload. */
const APP_SERVER_FIELDS = ['id', 'index', 'image-version', 'playnite-icon-version', 'remote-session'];

function findApp(current: Record<string, unknown>[], uuid: unknown): Record<string, unknown> | null {
  if (typeof uuid !== 'string' || !uuid) return null;
  return current.find((a) => a.uuid === uuid) ?? null;
}

/** Names of the host's current values that stay as they are (not set by the file). */
export function keptFields(existing: Record<string, unknown> | null, app: BackupApp): string[] {
  if (!existing) return [];
  const out: string[] = [];
  for (const key of Object.keys(existing)) {
    if (key === 'uuid' || APP_SERVER_FIELDS.includes(key)) continue;
    if (key === 'config-overrides' && existing[key] && typeof existing[key] === 'object' && !Array.isArray(existing[key])) {
      const fromFile = (app['config-overrides'] ?? {}) as Record<string, unknown>;
      for (const k of Object.keys(existing[key] as object)) if (!(k in fromFile)) out.push(`config-overrides.${k}`);
      continue;
    }
    if (!(key in app)) out.push(key);
  }
  return out;
}

/**
 * POST /api/apps body for one app of the file. A new app (no matching uuid) = exactly the shown fields. An app that
 * already exists (same uuid) = the host's current record (server-made fields removed, like the app editor does) with
 * the file's fields on top, so fields outside the allow list keep their current value instead of the server default.
 * config-overrides is merged key by key the same way.
 */
export function importAppPayload(app: BackupApp, current: Record<string, unknown>[]): Record<string, unknown> {
  const existing = findApp(current, app.uuid);
  if (!existing) return { ...app, index: -1 };
  const base: Record<string, unknown> = structuredClone(existing);
  for (const field of APP_SERVER_FIELDS) delete base[field];
  const merged: Record<string, unknown> = { ...base, ...app, index: -1 };
  const oldOverrides = base['config-overrides'];
  if (app['config-overrides'] && oldOverrides && typeof oldOverrides === 'object' && !Array.isArray(oldOverrides)) {
    merged['config-overrides'] = { ...(oldOverrides as object), ...(app['config-overrides'] as object) };
  }
  return merged;
}

/** Apps in the file: added or updated (matched by uuid). Apps not in the file are left as they are. */
export function appChanges(current: Record<string, unknown>[], apps: BackupApp[]): AppChange[] {
  return apps.map((app) => {
    const existing = findApp(current, app.uuid);
    return {
      name: typeof app.name === 'string' ? app.name : '',
      uuid: typeof app.uuid === 'string' ? app.uuid : '',
      action: existing ? 'update' : 'add',
      fields: appFields(app),
      kept: keptFields(existing, app),
      elevated: app.elevated === true || app.elevated === 'true',
    };
  });
}

/**
 * ARBS-H 0.3.4 (H034 D5, H033 verification observation): the host's apps read again right before "적용".
 * The answer must carry an apps list, and every app the preview showed as "update" must still be in it; otherwise
 * null = send nothing (an update would become a fresh record and reset the fields the file does not set).
 */
export function appsForApply(payload: unknown, changes: AppChange[]): Record<string, unknown>[] | null {
  const hasList =
    Array.isArray(payload) ||
    Boolean(payload && typeof payload === 'object' && Array.isArray((payload as { apps?: unknown }).apps));
  if (!hasList) return null;
  const list = Array.isArray(payload) ? payload : (payload as { apps: unknown[] }).apps;
  const current = list.filter(
    (a): a is Record<string, unknown> => Boolean(a && typeof a === 'object' && !Array.isArray(a)),
  );
  for (const change of changes) {
    if (change.action === 'update' && !findApp(current, change.uuid)) return null;
  }
  return current;
}

/** PATCH /api/config body: only the changed, allowed keys. */
export function importPatch(changes: SettingChange[]): Record<string, string> {
  const body: Record<string, string> = {};
  for (const c of changes) if (allowedKey(c.key)) body[c.key] = c.after;
  return body;
}
