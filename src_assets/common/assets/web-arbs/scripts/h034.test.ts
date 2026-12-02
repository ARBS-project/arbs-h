// ARBS-H 0.3.4 (H034): settings backup "적용" sends nothing when the app list read again is unusable (D5, H033
// verification observation), and the last connection attempt shows "virtual display found, mode not as requested" (D3).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { attemptWarnings, readAttempt } from '../logic/attempt.ts';
import { appChanges, appsForApply, importAppPayload, type BackupApp } from '../logic/backup.ts';

const root = fileURLToPath(new URL('..', import.meta.url));
const read = (rel: string) => readFileSync(join(root, rel), 'utf8');
const ko = JSON.parse(read('locales/ko.json'));
const en = JSON.parse(read('locales/en.json'));

const existing = { uuid: 'stellar', name: 'Stellar Blade', cmd: 'SB.exe', 'allow-client-commands': false, 'steam-id': '3489700' };
const fileApps: BackupApp[] = [
  { uuid: 'stellar', name: 'Stellar Blade', cmd: 'SB.exe' },
  { uuid: 'new-one', name: 'New', cmd: 'n.exe' },
];

/** What "적용" sends for the apps, given the answer of GET /api/apps read again (same steps as AccountView). */
function postsFor(reread: unknown): Record<string, unknown>[] | null {
  const preview = appChanges([existing], fileApps);
  const current = appsForApply(reread, preview);
  if (!current) return null;
  return fileApps.map((app) => importAppPayload(app, current));
}

// ---------------------------------------------------------------- D5
test('D5: no apps list in the answer read again -> nothing is sent (no whole-record replace)', () => {
  for (const bad of [null, undefined, {}, { status: true }, { apps: 'x' }, { apps: { stellar: existing } }, 'apps', 42]) {
    assert.equal(postsFor(bad), null, JSON.stringify(bad));
  }
});

test('D5: an app shown as "update" missing from the answer read again -> nothing is sent', () => {
  assert.deepEqual(appChanges([existing], fileApps).map((c) => [c.uuid, c.action]), [
    ['stellar', 'update'],
    ['new-one', 'add'],
  ]);
  assert.equal(postsFor({ apps: [] }), null);
  assert.equal(postsFor({ apps: [{ uuid: 'other', name: 'Other' }] }), null);
  assert.equal(postsFor([{ uuid: 'STELLAR', name: 'case differs' }]), null, 'uuid compared as the server stores it');
});

test('D5: usable answer -> the update keeps the host values, the new app is sent as shown', () => {
  for (const answer of [{ apps: [existing] }, [existing]]) {
    const posts = postsFor(answer)!;
    assert.equal(posts.length, 2);
    assert.equal(posts[0]['allow-client-commands'], false);
    assert.equal(posts[0]['steam-id'], '3489700');
    assert.deepEqual(posts[1], { uuid: 'new-one', name: 'New', cmd: 'n.exe', index: -1 });
  }
  // only new apps: an empty list is fine
  const onlyNew = appChanges([], [fileApps[1]]);
  assert.deepEqual(appsForApply({ apps: [] }, onlyNew), []);
});

test('D5: the page reads the apps before any PATCH or POST and stops with its own message', () => {
  const view = read('views/AccountView.vue');
  const apply = /async function applyBackup\(\)[\s\S]*?\n\}/.exec(view)?.[0] ?? '';
  const reread = apply.indexOf("appsForApply(await apiGet<unknown>('/api/apps'), pendingApps.value)");
  const stop = apply.indexOf("ui.say(t('backup.apps_reread_failed'), 'error');");
  const patch = apply.indexOf("apiPatch<PatchResult>('/api/config', body)");
  const post = apply.indexOf("apiPost<{ status?: boolean }>('/api/apps'");
  assert.ok(reread > 0 && stop > reread && patch > stop && post > patch, 'reread -> stop -> PATCH -> POST');
  assert.match(apply.slice(stop, patch), /return;/);
  assert.match(ko.backup.apps_reread_failed, /아무것도 바꾸지 않았습니다/);
  assert.match(en.backup.apps_reread_failed, /nothing was changed/);
});

// ---------------------------------------------------------------- D3
test('D3: "mode_differs" is read, warned and worded', () => {
  const a = readAttempt({
    last_attempt: {
      started: true,
      age_s: 3,
      source: 'lan',
      ports: [],
      audio_missing_warning: false,
      audio_port: 46000,
      display: { requested: { width: 1920, height: 1080, fps: 60 }, capture: null, virtual_display: 'mode_differs', differs: true },
    },
  })!;
  assert.equal(a.virtualDisplay, 'mode_differs');
  assert.deepEqual(attemptWarnings(a), ['display']);
  assert.equal(readAttempt({ last_attempt: { display: { virtual_display: 'something-else' } } })!.virtualDisplay, 'unknown');
  const view = read('views/StatusView.vue');
  assert.match(view, /v-else-if="attempt\.virtualDisplay === 'mode_differs'"[^>]*>\{\{ t\('attempt\.display_mode_differs'\) \}\}/);
  assert.match(ko.attempt.display_mode_differs, /그대로 두었습니다/);
  assert.match(en.attempt.display_mode_differs, /was kept/);
});
