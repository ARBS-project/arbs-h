// ARBS-H 0.3.5 (PAD1): "ARBS 자동(권장)" gamepad type (arbs_auto) and the "Xbox virtual pad driver" state on the
// controller page (GET /api/health/vigem on ARBS-H only; the ViGEmBus release page is a plain link).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import {
  ARBS_GAMEPAD_LIST,
  GAMEPAD_TYPES,
  VIGEMBUS_RELEASES_URL,
  effectiveGamepad,
  gamepadOptions,
  isHiddenGamepad,
  patchBody,
  readSettings,
  serialize,
  xboxDriverState,
} from '../logic/config.ts';
import { ARBS_GAMEPAD, dualSenseReason, makesDualSense } from '../logic/rules.ts';

const root = fileURLToPath(new URL('..', import.meta.url));
const read = (rel: string) => readFileSync(join(root, rel), 'utf8');
const ko = JSON.parse(read('locales/ko.json'));
const en = JSON.parse(read('locales/en.json'));

test('arbs_auto is a server value, first in the list, and the recommended type', () => {
  assert.ok((GAMEPAD_TYPES as readonly string[]).includes('arbs_auto'));
  assert.equal(ARBS_GAMEPAD_LIST[0], 'arbs_auto');
  assert.equal(ARBS_GAMEPAD, 'arbs_auto');
  assert.equal(isHiddenGamepad('arbs_auto'), false);
  assert.equal(effectiveGamepad('arbs_auto'), 'arbs_auto');
  assert.equal(serialize('gamepad', 'arbs_auto'), 'arbs_auto');
  assert.deepEqual(gamepadOptions('arbs_auto').map((o) => o.value), ['arbs_auto', 'usbip_ds5', 'auto']);
});

test('an existing usbip_ds5 setting stays as it is (nothing goes into PATCH by itself)', () => {
  const original = readSettings({ gamepad: 'usbip_ds5' });
  assert.equal(original.gamepad, 'usbip_ds5');
  assert.deepEqual(patchBody(original, { ...original }), {});
  assert.deepEqual(patchBody(original, { ...original, gamepad: 'arbs_auto' }), { gamepad: 'arbs_auto' });
});

test('H021 rule A: trigger status and HD haptics gain stay usable with arbs_auto', () => {
  assert.equal(makesDualSense('arbs_auto'), true);
  assert.equal(dualSenseReason({ controller: true, gamepad: 'arbs_auto' }), null);
  assert.equal(dualSenseReason({ controller: false, gamepad: 'arbs_auto' }), 'reason.controller_off');
});

test('Xbox virtual pad driver state from /api/health/vigem', () => {
  assert.equal(xboxDriverState({ installed: true, required: false, vhf_available: false, xbox_driver: true }), 'installed');
  assert.equal(xboxDriverState({ installed: false, vhf_available: true, xbox_driver: true }), 'installed');
  assert.equal(xboxDriverState({ installed: false, vhf_available: false, xbox_driver: false }), 'missing');
  // An older server (0.3.4) only answers `installed` (ViGEmBus).
  assert.equal(xboxDriverState({ installed: false, required: false }), 'missing');
  assert.equal(xboxDriverState({ installed: true }), 'installed');
  for (const bad of [null, undefined, 'x', 1, {}, { installed: 'yes' }]) assert.equal(xboxDriverState(bad), 'unknown');
});

test('labels and help: "ARBS 자동(권장)", "DualSense만", driver state, release link and end-of-development line', () => {
  assert.match(ko.gamepad.arbs_auto, /ARBS 자동.*권장/);
  assert.match(ko.gamepad.usbip_ds5, /^DualSense만/);
  assert.match(en.gamepad.arbs_auto, /ARBS automatic.*recommended/);
  assert.match(en.gamepad.usbip_ds5, /^DualSense only/);
  for (const loc of [ko, en]) {
    assert.ok(loc.gamepad_help.arbs_auto.length > 0);
    for (const key of ['xbox_driver', 'xbox_driver_installed', 'xbox_driver_missing', 'xbox_driver_checking', 'xbox_driver_unknown', 'xbox_driver_help', 'xbox_driver_missing_help', 'xbox_driver_link', 'xbox_driver_eol']) {
      assert.ok(typeof loc.controller[key] === 'string' && loc.controller[key].length > 0, key);
    }
  }
  assert.equal(ko.controller.xbox_driver, 'Xbox 가상 패드 드라이버');
  assert.equal(ko.controller.xbox_driver_installed, '설치됨');
  assert.equal(ko.controller.xbox_driver_missing, '없음');
  assert.match(ko.controller.xbox_driver_eol, /개발이 끝난/);
  assert.match(en.controller.xbox_driver_eol, /development ended/);
  // Per-app HD haptics under arbs_auto: only the APEX / PlayStation pads (decision reported with PAD1 C-01).
  assert.match(ko.apps.haptics_help, /APEX·PlayStation 패드에만/);
  assert.match(ko.controller.per_app, /APEX·PlayStation 패드만/);
});

test('the controller page asks ARBS-H only; the official release page is a plain link', () => {
  assert.equal(VIGEMBUS_RELEASES_URL, 'https://github.com/nefarius/ViGEmBus/releases');
  const view = read('views/ControllerView.vue');
  assert.match(view, /apiGet<unknown>\('\/api\/health\/vigem'\)/);
  assert.match(view, /:href="VIGEMBUS_RELEASES_URL" target="_blank" rel="noopener noreferrer"/);
  assert.doesNotMatch(view, /fetch\(\s*['"`]https?:/);
  assert.doesNotMatch(view, /apiGet[^\n]*github/);
});
