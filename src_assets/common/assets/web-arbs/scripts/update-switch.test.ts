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
import { autoUpdateCheck, fetchUpdateReleases, type AutoCheckSettings } from '../utils/updates.ts';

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
  // O2: the decision is utils/updates.ts autoUpdateCheck (tested below with a counted fetch)
  // 0.3.3 (H033, H032 V2-O1): off has its own words when the settings could not be read
  assert.match(auto, /if \(\(await autoUpdateCheck\(settings, checkUpdates\)\) === 'off'\) \{\s*updateUnread\.value = !settings\.loaded;\s*updateState\.value = 'off';\s*\}/);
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
  // setting search (top of the page since 0.3.3) finds it
  assert.match(read('logic/config.ts'), /key: 'arbs_webui_update_check', label: 'account\.update_check', to: '\/account'/);
});

test('server: the key is a WebUI-only option (no "Unrecognized configurable option" warning)', () => {
  const cpp = readFileSync(join(root, '../../../../src/config.cpp'), 'utf8');
  const block = /for \(const auto \*ui_only_key : \{([\s\S]*?)\}\)/.exec(cpp)?.[1] ?? '';
  assert.match(block, /"arbs_webui_update_check",/);
  assert.match(block, /"arbs_webui_default",/);
});

// H032 follow-up O2: GitHub requests counted through the real fetchUpdateReleases (fetch replaced by a counter).
// open = autoUpdateCheck(settings, check); "지금 확인" = check() once (the button calls checkUpdates directly).
async function githubCount(run: (check: () => Promise<void>) => Promise<unknown>): Promise<number> {
  const saved = globalThis.fetch;
  let count = 0;
  globalThis.fetch = (async (input: unknown) => {
    if (String(input).startsWith('https://api.github.com/')) count++;
    return new Response('[]', { status: 200, headers: { 'Content-Type': 'application/json' } });
  }) as typeof fetch;
  try {
    await run(async () => {
      await fetchUpdateReleases(new AbortController().signal);
    });
  } finally {
    globalThis.fetch = saved;
  }
  return count;
}
function store(config: Record<string, unknown> | 'read-fails'): AutoCheckSettings & { loads: number } {
  const s = {
    loaded: false,
    loads: 0,
    original: { ...DEFAULTS },
    async load() {
      s.loads++;
      if (config === 'read-fails') return; // settings store: catch -> loaded stays false, original stays DEFAULTS (on)
      s.original = readSettings(config);
      s.loaded = true;
    },
  };
  return s;
}

test('O2: /api/config read fails -> no GitHub request on open (treated as off), even though DEFAULTS say on', async () => {
  const s = store('read-fails');
  let result: unknown;
  assert.equal(await githubCount(async (check) => (result = await autoUpdateCheck(s, check))), 0);
  assert.equal(result, 'off');
  assert.equal(s.loads, 1);
  assert.equal(s.original.arbs_webui_update_check, true, 'the default alone must not start a request');
});

test('O2: key missing -> 1 request on open; enabled -> 1; disabled -> 0', async () => {
  const cases: [Record<string, unknown>, number, string][] = [
    [{}, 1, 'checked'],
    [{ arbs_webui_update_check: 'enabled' }, 1, 'checked'],
    [{ arbs_webui_update_check: 'disabled' }, 0, 'off'],
  ];
  for (const [config, expected, state] of cases) {
    let result: unknown;
    assert.equal(await githubCount(async (check) => (result = await autoUpdateCheck(store(config), check))), expected, JSON.stringify(config));
    assert.equal(result, state);
  }
});

test('O2: settings already loaded are not read again', async () => {
  const s = store({ arbs_webui_update_check: 'disabled' });
  await s.load();
  assert.equal(await githubCount((check) => autoUpdateCheck(s, check)), 0);
  assert.equal(s.loads, 1);
});

test('O2: "지금 확인" asks GitHub exactly once (switch off, or config read failed)', async () => {
  const configs: (Record<string, unknown> | 'read-fails')[] = [{ arbs_webui_update_check: 'disabled' }, 'read-fails'];
  for (const config of configs) {
    const s = store(config);
    const count = await githubCount(async (check) => {
      assert.equal(await autoUpdateCheck(s, check), 'off');
      await check(); // the button
    });
    assert.equal(count, 1, JSON.stringify(config));
  }
  // the button is wired straight to checkUpdates (no switch / config gate in front of it)
  const view = read('views/StatusView.vue');
  const manual = /async function checkUpdates\(\)[\s\S]*?\n\}/.exec(view)?.[0] ?? '';
  assert.doesNotMatch(manual, /arbs_webui_update_check/);
  assert.equal((manual.match(/fetchUpdateReleases\(/g) ?? []).length, 1);
});
