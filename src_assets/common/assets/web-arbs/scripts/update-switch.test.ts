// ARBS-H 0.3.2 (H032 §4, decision R1): "업데이트 확인" switch = server setting arbs_webui_update_check (missing = on).
// Off: the status page makes no GitHub request at all, shows "업데이트 확인 꺼짐" and a "지금 확인" button that asks once.
// The server's own daily check (update_check_interval) is separate and the screen says so in one line.
// The real browser count (0 requests when off, 1 after "지금 확인", 1 when on) is checked by scripts/screens.mjs (H032).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { DEFAULTS, patchBody, readSettings, serialize, SETTING_KEYS } from '../logic/config.ts';

const root = fileURLToPath(new URL('..', import.meta.url));
const read = (p: string) => readFileSync(join(root, p), 'utf8');
const ko = JSON.parse(read('locales/ko.json'));
const en = JSON.parse(read('locales/en.json'));

test('setting: missing = on (0.3.1 behaviour), enabled/disabled like the other switches, only sent when changed', () => {
  assert.ok(SETTING_KEYS.includes('arbs_webui_update_check'));
  assert.equal(DEFAULTS.arbs_webui_update_check, true);
  assert.equal(readSettings({}).arbs_webui_update_check, true);
  assert.equal(readSettings({ arbs_webui_update_check: 'disabled' }).arbs_webui_update_check, false);
  assert.equal(readSettings({ arbs_webui_update_check: 'enabled' }).arbs_webui_update_check, true);
  assert.equal(serialize('arbs_webui_update_check', false), 'disabled');
  assert.equal(serialize('arbs_webui_update_check', true), 'enabled');
  const on = readSettings({});
  assert.deepEqual(patchBody(on, { ...on }), {});
  assert.deepEqual(patchBody(on, { ...on, arbs_webui_update_check: false }), { arbs_webui_update_check: 'disabled' });
});

test('status page: automatic check only when on; off = state "off", no fetch, "지금 확인" asks once', () => {
  const view = read('views/StatusView.vue');
  const auto = /async function autoCheck\(\)[\s\S]*?\n\}/.exec(view)?.[0] ?? '';
  assert.match(auto, /if \(settings\.loaded && !settings\.original\.arbs_webui_update_check\) \{\s*updateState\.value = 'off';\s*return;\s*\}/);
  assert.match(auto, /await checkUpdates\(\);/);
  const mounted = /onMounted\(\(\) => \{[\s\S]*?\}\);/.exec(view)?.[0] ?? '';
  assert.match(mounted, /void autoCheck\(\);/);
  assert.doesNotMatch(mounted, /checkUpdates\(\)/, 'no direct check on open');
  // the only GitHub request in the WebUI is fetchUpdateReleases inside checkUpdates
  assert.equal((view.match(/fetchUpdateReleases\(/g) ?? []).length, 1);
  assert.match(view, /data-update-off/);
  assert.match(view, /t\('status\.update_check_now'\)/);
  assert.match(view, /data-action="update-check"[\s\S]*?@click="checkUpdates\(\)"/);
});

test('account page: the switch, its help, and one line about the server check', () => {
  const view = read('views/AccountView.vue');
  assert.match(view, /data-setting="arbs_webui_update_check"/);
  assert.match(view, /t\('account\.update_check_server'\)/);
  assert.match(ko.account.update_check_server, /update_check_interval/);
  assert.match(ko.account.update_check_server, /따로/);
  assert.match(en.account.update_check_server, /separate/);
  assert.equal(ko.status.update_off, '업데이트 확인 꺼짐');
  assert.equal(ko.status.update_check_now, '지금 확인');
  // save bar search finds it
  assert.match(read('components/SaveBar.vue'), /key: 'arbs_webui_update_check', label: 'account\.update_check', to: '\/account'/);
});

test('server: the key is a WebUI-only option (no "Unrecognized configurable option" warning)', () => {
  const cpp = readFileSync(join(root, '../../../../src/config.cpp'), 'utf8');
  const block = /for \(const auto \*ui_only_key : \{([\s\S]*?)\}\)/.exec(cpp)?.[1] ?? '';
  assert.match(block, /"arbs_webui_update_check",/);
  assert.match(block, /"arbs_webui_default",/);
});
