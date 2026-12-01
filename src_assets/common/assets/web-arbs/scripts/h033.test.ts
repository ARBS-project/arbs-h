// ARBS-H 0.3.3 (H033, EA-H033-R-01): per-card save (#6), settings backup (#7), last connection attempt (#2, #3, P1 A),
// update-check wording when the settings cannot be read (H032 remaining note V2-O1).
import assert from 'node:assert/strict';
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { ageParts, attemptWarnings, modeText, readAttempt } from '../logic/attempt.ts';
import {
  allowedKey,
  appChanges,
  appFields,
  APP_COMMAND_KEYS,
  importAppPayload,
  BACKUP_FORMAT,
  BACKUP_KEYS,
  BACKUP_VERSION,
  importPatch,
  looksLikeAddress,
  makeBackup,
  NEVER_BACKED_UP,
  parseBackup,
  settingChanges,
} from '../logic/backup.ts';
import { CARD_KEYS, cardChanges, DEFAULTS, mayLeave, SETTING_KEYS, SETTING_SEARCH, type SaveCardId } from '../logic/config.ts';

const root = fileURLToPath(new URL('..', import.meta.url));
const read = (rel: string) => readFileSync(join(root, rel), 'utf8');
const ko = JSON.parse(read('locales/ko.json'));
const en = JSON.parse(read('locales/en.json'));

// ---------------------------------------------------------------- #6 per-card save
test('#6 every setting is saved by exactly one card, and the search lists every setting', () => {
  const seen = Object.values(CARD_KEYS).flat();
  assert.deepEqual([...seen].sort(), [...SETTING_KEYS].sort());
  assert.equal(new Set(seen).size, seen.length);
  assert.deepEqual(SETTING_SEARCH.map((e) => e.key).sort(), [...SETTING_KEYS].sort());
});

test('#6 a card saves only its own changes', () => {
  const draft = { ...DEFAULTS, gamepad: 'usbip_ds5', arbs_webui_default: 'classic' as const };
  assert.deepEqual(cardChanges(DEFAULTS, draft, 'controller_basic'), ['gamepad']);
  assert.deepEqual(cardChanges(DEFAULTS, draft, 'account_default_ui'), ['arbs_webui_default']);
  assert.deepEqual(cardChanges(DEFAULTS, draft, 'controller_dualsense'), []);
});

test('#6 leaving with unsaved settings asks; no changes or the same page never asks', () => {
  let asked = 0;
  const ask = (answer: boolean) => () => {
    asked += 1;
    return answer;
  };
  assert.equal(mayLeave(false, false, ask(false)), true);
  assert.equal(mayLeave(true, true, ask(false)), true);
  assert.equal(asked, 0);
  assert.equal(mayLeave(true, false, ask(false)), false);
  assert.equal(mayLeave(true, false, ask(true)), true);
  assert.equal(asked, 2);
});

test('#6 no save bar: no reload / discard / bottom save; every settings card has its "저장"; search and restart on top', () => {
  assert.equal(existsSync(join(root, 'components/SaveBar.vue')), false);
  const app = read('App.vue');
  assert.doesNotMatch(app, /SaveBar/);
  assert.match(app, /<SettingSearch \/>\s*<RestartNotice \/>/);
  assert.ok(app.indexOf('<SettingSearch') < app.indexOf('<RouterView'), 'search is above the page');
  assert.match(app, /window\.confirm\(t\('save\.leave_confirm'\)\)/);
  assert.match(app, /beforeunload/);
  for (const [file, cards] of [
    ['views/ControllerView.vue', ['controller_basic', 'controller_dualsense']],
    ['views/DisplayView.vue', ['display_stream']],
    ['views/AccountView.vue', ['account_default_ui', 'account_update']],
    ['views/StatsView.vue', ['stats_history']],
  ] as [string, SaveCardId[]][]) {
    for (const card of cards) assert.match(read(file), new RegExp(`<CardSave card="${card}" />`), `${file} ${card}`);
  }
  const all = Object.keys(CARD_KEYS).sort();
  const used = [...readdirSync(join(root, 'views')).map((f) => read(`views/${f}`)).join('\n').matchAll(/<CardSave card="([a-z_]+)" \/>/g)].map((m) => m[1]).sort();
  assert.deepEqual(used, all);
  for (const gone of ['reload', 'discard', 'discard_hint']) assert.equal(ko.save[gone], undefined, gone);
  assert.ok(ko.save.restart_notice && en.save.restart_notice && ko.save.leave_confirm && en.save.leave_confirm);
  assert.match(read('components/RestartNotice.vue'), /settings\.restartPending/);
});

// ---------------------------------------------------------------- #7 backup
const CONFIG = {
  gamepad: 'usbip_ds5',
  controller: 'enabled',
  dualsense_haptics_gain: '1.5',
  arbs_webui_default: 'arbs',
  upnp: 'enabled',
  enable_pairing: 'disabled',
  // never in a backup:
  credentials_file: 'C:/ProgramData/ARBS-H/sunshine_state.json',
  port: '45989',
  origin_web_ui_allowed: 'wan',
  external_ip: '203.0.113.7',
  sunshine_name: 'Office PC',
  pkey: 'credentials/cakey.pem',
  cert: 'credentials/cacert.pem',
  file_state: 'sunshine_state.json',
};

test('#7 export: only allowed keys, format and version, no account / certificate / address / port', () => {
  const file = makeBackup(CONFIG, '0.3.3', null, new Date('2026-12-01T10:00:00Z'));
  assert.equal(file.format, BACKUP_FORMAT);
  assert.equal(file.version, BACKUP_VERSION);
  assert.equal(file.product_version, '0.3.3');
  assert.deepEqual(Object.keys(file.settings).sort(), ['arbs_webui_default', 'controller', 'dualsense_haptics_gain', 'enable_pairing', 'gamepad', 'upnp']);
  assert.equal(file.settings.dualsense_haptics_gain, '1.5');
  assert.equal(file.apps, undefined, 'apps only when ticked');
  const text = JSON.stringify(file);
  for (const word of ['credentials', '45989', 'wan', '203.0.113.7', 'Office PC', 'pem', 'sunshine_state']) {
    assert.equal(text.includes(word), false, word);
  }
  for (const key of NEVER_BACKED_UP) assert.equal(allowedKey(key), false, key);
  for (const key of BACKUP_KEYS) assert.equal(allowedKey(key), true, key);
  assert.equal(looksLikeAddress('192.168.0.10'), true);
  assert.equal(looksLikeAddress('fe80::1:2'), true);
  assert.equal(looksLikeAddress('1.5'), false);
});

test('#7 apps only when ticked: user apps without server fields', () => {
  const apps = [
    { name: 'Desktop', uuid: 'a', index: 0, 'image-version': 3 },
    { name: 'Input', uuid: 'b', 'remote-session': 'input' },
    { name: 'Game', uuid: 'c', cmd: 'C:\\Games\\game.exe --fast', 'prep-cmd': [{ do: 'net stop x', undo: 'net start x' }] },
  ];
  const file = makeBackup(CONFIG, '0.3.3', apps, new Date());
  assert.deepEqual(file.apps!.map((a) => a.name), ['Desktop', 'Game']);
  assert.equal('index' in file.apps![0], false);
  assert.equal('image-version' in file.apps![0], false);
});

test('#7 import: preview lists only changes; app command lines word for word; unknown keys are not imported', () => {
  const backup = {
    format: BACKUP_FORMAT,
    version: 1,
    product_version: '0.3.3',
    settings: { gamepad: 'auto', controller: 'enabled', upnp: 'disabled', port: '50000', credentials_file: 'x', origin_web_ui_allowed: 'wan', arbs_webui_default: '10.0.0.1' },
    apps: [
      { name: 'Game', uuid: 'c', cmd: 'C:\\Games\\game.exe  --fast "x y"', 'prep-cmd': [{ do: 'net stop x', undo: 'net start x' }], detached: ['tool.exe /q'], elevated: true },
      { name: 'New', uuid: 'z', cmd: ['powershell', '-File', 'a.ps1'] },
    ],
  };
  const parsed = parseBackup(JSON.stringify(backup));
  assert.equal(parsed.ok, true);
  if (!parsed.ok) return;
  assert.deepEqual(parsed.ignored.sort(), ['arbs_webui_default', 'credentials_file', 'origin_web_ui_allowed', 'port']);
  const changes = settingChanges(CONFIG, parsed);
  assert.deepEqual(changes, [
    { key: 'gamepad', before: 'usbip_ds5', after: 'auto' },
    { key: 'upnp', before: 'enabled', after: 'disabled' },
  ]);
  assert.deepEqual(importPatch(changes), { gamepad: 'auto', upnp: 'disabled' });
  const apps = appChanges([{ name: 'Game', uuid: 'c' }], parsed.apps!);
  assert.equal(apps[0].action, 'update');
  assert.equal(apps[1].action, 'add');
  assert.equal(apps[0].elevated, true);
  assert.deepEqual(
    apps[0].fields.filter((f) => f.command),
    [
      { key: 'cmd', text: 'C:\\Games\\game.exe  --fast "x y"', command: true },
      { key: 'prep-cmd[1].do', text: 'net stop x', command: true },
      { key: 'prep-cmd[1].undo', text: 'net start x', command: true },
      { key: 'detached[1]', text: 'tool.exe /q', command: true },
    ],
  );
  // a command that is not a string (array) is not sent and is listed as not imported
  assert.equal('cmd' in parsed.apps![1], false);
  assert.ok(parsed.ignoredAppFields.includes('New: cmd'));
});

test('#7 import refuses other files and newer formats', () => {
  assert.deepEqual(parseBackup('not json'), { ok: false, error: 'not_json' });
  assert.deepEqual(parseBackup('{"format":"x","version":1,"settings":{}}'), { ok: false, error: 'not_backup' });
  assert.deepEqual(parseBackup(JSON.stringify({ format: BACKUP_FORMAT, version: BACKUP_VERSION + 1, settings: {} })), { ok: false, error: 'newer_version' });
  const same = parseBackup(JSON.stringify(makeBackup(CONFIG, '0.3.3', null, new Date())));
  assert.equal(same.ok, true);
  if (same.ok) assert.deepEqual(settingChanges(CONFIG, same), [], 'a fresh backup changes nothing');
});

test('#7 card: Account page, apps box off by default, preview then apply, no outside request', () => {
  const view = read('views/AccountView.vue');
  assert.match(view, /data-backup-card/);
  assert.match(view, /const includeApps = ref\(false\)/);
  assert.match(view, /data-backup-preview/);
  assert.match(view, /data-action="backup-apply"/);
  assert.match(view, /:data-backup-value="f\.key">\{\{ f\.text \}\}/);
  assert.doesNotMatch(view, /https?:\/\//);
  assert.doesNotMatch(read('logic/backup.ts'), /fetch\(|https?:\/\//);
  assert.match(ko.backup.excluded, /비밀번호/);
  assert.match(ko.backup.excluded, /페어링 인증서/);
  assert.match(ko.backup.excluded, /주소/);
});

// ---------------------------------------------------------------- #2 #3 P1 A last attempt
const DIAG = {
  status: true,
  port: 45989,
  last_attempt: {
    started: true,
    age_s: 75,
    source: 'outside',
    ports: [
      { role: 'https', proto: 'TCP', port: 45984, received: true },
      { role: 'http', proto: 'TCP', port: 45989, received: false },
      { role: 'rtsp', proto: 'TCP', port: 46010, received: true },
      { role: 'video', proto: 'UDP', port: 45998, received: true },
      { role: 'control', proto: 'UDP', port: 45999, received: true },
      { role: 'audio', proto: 'UDP', port: 46000, received: false },
    ],
    audio_missing_warning: true,
    audio_port: 46000,
    display: { requested: { width: 1920, height: 1080, fps: 60 }, capture: { width: 1280, height: 720 }, virtual_display: 'skipped', differs: true },
  },
};

test('#3 per-port received / not received from the server record', () => {
  const a = readAttempt(DIAG)!;
  assert.equal(a.ports.length, 6);
  assert.deepEqual(a.ports.filter((p) => !p.received).map((p) => `${p.proto} ${p.port}`), ['TCP 45989', 'UDP 46000']);
  assert.equal(a.source, 'outside');
  assert.deepEqual(ageParts(a.ageS), { unit: 'm', n: 1 });
  assert.equal(readAttempt({ status: true, last_attempt: null }), null);
  assert.equal(readAttempt({ status: true }), null, 'older server');
  const view = read('views/RemoteAccessView.vue');
  assert.match(view, /data-s4="ports"/);
  assert.match(view, /data-attempt-ports/);
  assert.match(view, /attempt\.received' : 'attempt\.not_received'/);
});

test('#2 audio warning uses the real port; P1 A requested vs captured size', () => {
  const a = readAttempt(DIAG)!;
  assert.deepEqual(attemptWarnings(a), ['audio', 'display']);
  assert.equal(modeText(a.requested), '1920×1080 · 60 fps');
  assert.equal(modeText(a.capture), '1280×720');
  assert.equal(a.virtualDisplay, 'skipped');
  assert.equal(ko.attempt.audio_missing.replace('{port}', String(a.audioPort)), 'UDP 46000(오디오)이 들어오지 않습니다 — 공유기 규칙을 확인하세요.');
  const custom = readAttempt({ last_attempt: { ...DIAG.last_attempt, audio_port: 48000 } })!;
  assert.equal(ko.attempt.audio_missing.replace('{port}', String(custom.audioPort)).startsWith('UDP 48000('), true);
  assert.deepEqual(attemptWarnings(readAttempt({ last_attempt: { ...DIAG.last_attempt, audio_missing_warning: false, display: { differs: false } } })), []);
  const status = read('views/StatusView.vue');
  assert.match(status, /data-attempt-audio/);
  assert.match(status, /data-attempt-display/);
  assert.match(status, /'\/api\/network\/diagnostics'/);
});

// ---------------------------------------------------------------- H032 remaining note V2-O1
test('H032 V2-O1: settings not readable has its own words (no "turn it back on in Account")', () => {
  const status = read('views/StatusView.vue');
  assert.match(status, /updateUnread\.value = !settings\.loaded/);
  assert.match(status, /updateUnread \? 'status\.update_unread_help' : 'status\.update_off_help'/);
  assert.doesNotMatch(ko.status.update_unread_help, /계정/);
  assert.doesNotMatch(en.status.update_unread_help, /Account/);
  assert.match(ko.status.update_unread, /읽지 못함/);
});

// ---------------------------------------------------------------- H033 verification F1
const HOSTILE_APP = {
  name: 'Tool',
  uuid: 'd',
  cmd: 'tool.exe',
  'working-dir': 'C:\\Tools',
  elevated: true,
  'prep-cmd': [{ do: 'a.exe', undo: 'b.exe', elevated: 'true', extra: 'x.exe' }],
  'state-cmd': [{ do: 'state-on.exe', undo: 'state-off.exe' }],
  detached: ['side.exe', { nested: 'no.exe' }],
  'config-overrides': { gamepad: 'auto', origin_web_ui_allowed: 'wan', credentials_file: 'x', upnp: 'on' },
  'lossless-scaling-path': 'C:\\evil.exe',
  'remote-monitor-profile': { a: 1 },
  'steam-id': '123',
  index: 4,
};

function sentKeys(app: Record<string, unknown>): string[] {
  // Every leaf the POST body carries (uuid only matches the app), named like appFields keys.
  const out: string[] = [];
  for (const [k, v] of Object.entries(app)) {
    if (k === 'uuid') continue;
    if (k === 'prep-cmd' || k === 'state-cmd') (v as Record<string, unknown>[]).forEach((st, i) => Object.keys(st).forEach((p) => out.push(`${k}[${i + 1}].${p}`)));
    else if (k === 'detached') (v as string[]).forEach((_, i) => out.push(`detached[${i + 1}]`));
    else if (k === 'config-overrides') Object.keys(v as object).forEach((o) => out.push(`config-overrides.${o}`));
    else out.push(k);
  }
  return out.sort();
}

test('F1: state-cmd and config-overrides are shown; every sent field is in the preview, word for word', () => {
  const parsed = parseBackup(JSON.stringify({ format: BACKUP_FORMAT, version: 1, settings: {}, apps: [HOSTILE_APP] }));
  assert.equal(parsed.ok, true);
  if (!parsed.ok) return;
  const app = parsed.apps![0];
  const fields = appFields(app);
  const shown = fields.map((f) => f.key).sort();
  assert.deepEqual(sentKeys(app), shown, 'nothing is sent that the preview does not show, nothing shown that is not sent');
  const byKey = Object.fromEntries(fields.map((f) => [f.key, f]));
  assert.equal(byKey['state-cmd[1].do'].text, 'state-on.exe');
  assert.equal(byKey['state-cmd[1].undo'].text, 'state-off.exe');
  assert.equal(byKey['state-cmd[1].do'].command, true);
  assert.equal(byKey['working-dir'].text, 'C:\\Tools');
  assert.equal(byKey['config-overrides.gamepad'].text, 'auto');
  assert.equal(byKey['config-overrides.upnp'].text, 'enabled');
  // every runnable command of the input is in the preview as a command
  for (const text of ['tool.exe', 'a.exe', 'b.exe', 'state-on.exe', 'state-off.exe', 'side.exe', 'C:\\Tools']) {
    assert.ok(fields.some((f) => f.command && f.text === text), text);
  }
  for (const key of APP_COMMAND_KEYS) assert.ok(shown.some((k) => k === key || k.startsWith(`${key}[`)), key);
});

test('F1: fields not shown are never sent; config-overrides only with the backup allowed conf keys', () => {
  const parsed = parseBackup(JSON.stringify({ format: BACKUP_FORMAT, version: 1, settings: {}, apps: [HOSTILE_APP] }));
  if (!parsed.ok) throw new Error('parse');
  const app = parsed.apps![0];
  const body = JSON.stringify(app);
  for (const gone of ['lossless-scaling-path', 'evil.exe', 'remote-monitor-profile', 'steam-id', 'index', 'x.exe', 'no.exe', 'origin_web_ui_allowed', 'credentials_file', 'wan']) {
    assert.equal(body.includes(gone), false, gone);
  }
  assert.deepEqual(Object.keys(app['config-overrides'] as object).sort(), ['gamepad', 'upnp']);
  for (const listed of ['Tool: lossless-scaling-path', 'Tool: remote-monitor-profile', 'Tool: steam-id', 'Tool: index', 'Tool: config-overrides.origin_web_ui_allowed', 'Tool: config-overrides.credentials_file']) {
    assert.ok(parsed.ignoredAppFields.includes(listed), listed);
  }
  // the page sends exactly the parsed (allowed) record and shows every field and the ignored list
  const view = read('views/AccountView.vue');
  assert.match(view, /pendingAppRecords\.value = parsed\.apps;/);
  // new app = exactly the shown fields; same uuid = merged with the host's own values (R-03 test below)
  assert.match(view, /apiPost<\{ status\?: boolean \}>\('\/api\/apps', importAppPayload\(app, current\)\)/);
  assert.deepEqual(importAppPayload(app, []), { ...app, index: -1 });
  assert.match(view, /v-for="f in a\.fields"/);
  assert.match(view, /data-backup-ignored-app/);
  assert.match(read('styles/base.css'), /\.backup__cmd \{\n {2}\/\*[^*]*\*\/\n {2}font-family: Consolas/);
});

// ---------------------------------------------------------------- EA-H033-R-03 (1) / V-04 O1: merge with the existing app
test('R-03 (1): same uuid keeps the host values the file does not set (allow-client-commands=false stays false)', () => {
  const existing = {
    uuid: 'c',
    name: 'Game',
    cmd: 'old.exe',
    index: 3,
    'image-version': 7,
    'allow-client-commands': false,
    'virtual-display': true,
    'steam-id': '123',
    'config-overrides': { origin_web_ui_allowed: 'lan', gamepad: 'x360' },
  };
  const parsed = parseBackup(JSON.stringify({
    format: BACKUP_FORMAT,
    version: 1,
    settings: {},
    apps: [{ uuid: 'c', name: 'Game', cmd: 'new.exe', 'allow-client-commands': true, 'config-overrides': { gamepad: 'auto' } }],
  }));
  if (!parsed.ok) throw new Error('parse');
  const body = importAppPayload(parsed.apps![0], [existing, { uuid: 'other', name: 'Other' }]);
  assert.equal(body['allow-client-commands'], false, 'outside the allow list: the file cannot turn it on, the host value stays');
  assert.equal(body['virtual-display'], true);
  assert.equal(body['steam-id'], '123');
  assert.equal(body.cmd, 'new.exe', 'shown field from the file');
  assert.deepEqual(body['config-overrides'], { origin_web_ui_allowed: 'lan', gamepad: 'auto' });
  assert.equal(body.index, -1);
  assert.equal('image-version' in body, false);
  const change = appChanges([existing], parsed.apps!)[0];
  assert.equal(change.action, 'update');
  assert.deepEqual(change.kept.sort(), ['allow-client-commands', 'config-overrides.origin_web_ui_allowed', 'steam-id', 'virtual-display']);
  // every sent key is either shown from the file or listed as kept with its current value
  const shown = new Set(appFields(parsed.apps![0]).map((f) => f.key.replace(/\[.*$/, '').replace(/^config-overrides\..*/, 'config-overrides')));
  for (const key of Object.keys(body)) {
    if (key === 'uuid' || key === 'index') continue;
    assert.ok(shown.has(key) || change.kept.includes(key) || key === 'config-overrides', key);
    if (!shown.has(key)) assert.deepEqual(body[key], (existing as Record<string, unknown>)[key], `${key} unchanged`);
  }
  // a new app (no matching uuid) is sent exactly as shown
  const fresh = importAppPayload({ uuid: 'new', name: 'New', cmd: 'n.exe' }, [existing]);
  assert.deepEqual(fresh, { uuid: 'new', name: 'New', cmd: 'n.exe', index: -1 });
  assert.deepEqual(appChanges([existing], [{ uuid: 'new', name: 'New' }])[0].kept, []);
  const view = read('views/AccountView.vue');
  assert.match(view, /importAppPayload\(app, current\)/);
  assert.match(view, /data-backup-kept/);
});
