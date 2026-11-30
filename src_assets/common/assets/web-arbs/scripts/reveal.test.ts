// ARBS-H 0.3.2 (H032 §1): "보기 / 가리기" toggle (logic/reveal.ts) and static checks that every address "보기" on the
// remote access page is the one RevealToggle component: click toggles, aria-pressed, hidden again on every step move,
// on a new value and when the page goes to the background, copy works while hidden, no press-and-hold code left.
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { nextToggle, REVEAL_RESET, type ToggleEvent } from '../logic/reveal.ts';

const root = fileURLToPath(new URL('..', import.meta.url));
const run = (events: ToggleEvent[], start = false) => events.reduce((s, e) => nextToggle(s, e), start);
const vue = readFileSync(join(root, 'components/RevealToggle.vue'), 'utf8');
const view = readFileSync(join(root, 'views/RemoteAccessView.vue'), 'utf8');

test('click shows, click again hides, and so on', () => {
  assert.equal(run(['click']), true);
  assert.equal(run(['click', 'click']), false);
  assert.equal(run(['click', 'click', 'click']), true);
});

test('step move / new value (reset) and page in the background (hidden) always hide', () => {
  for (const ev of ['reset', 'hidden'] as const) {
    assert.equal(run(['click', ev]), false, ev);
    assert.equal(run([ev]), false, `${ev} while hidden stays hidden`);
    assert.equal(run(['click', ev, 'click']), true, `${ev} then click shows again`);
  }
});

test('the component is a plain toggle: click handler, aria-pressed, 보기 / 가리기 label, no press-and-hold code', () => {
  assert.ok(!existsSync(join(root, 'components/HoldReveal.vue')), 'HoldReveal.vue replaced by RevealToggle.vue');
  assert.match(vue, /@click="apply\('click'\)"/);
  assert.match(vue, /:aria-pressed="shown"/);
  assert.match(vue, /:aria-controls="codeId"/);
  assert.match(vue, /t\('remote\.show'\)/);
  assert.match(vue, /t\('remote\.hide'\)/);
  // label in a SwapText: the button keeps the width of the longer word, so the copy button never moves
  assert.match(vue, /<SwapText[\s\S]*:current="shown \? 'hide' : 'show'"/);
  assert.doesNotMatch(vue, /pointerdown|pointerup|pointercancel|lostpointercapture|setPointerCapture|@keydown|@keyup|contextmenu|dragstart|touch-action/);
  const css = readFileSync(join(root, 'styles/base.css'), 'utf8');
  assert.doesNotMatch(css, /\.remote__reveal \{[^}]*touch-action/);
  const code = /\.remote__address code \{([^}]*)\}/.exec(css)?.[1] ?? '';
  assert.ok(code.includes('min-width: 22ch') && code.includes('display: inline-block'), 'fixed address width');
});

test('hidden again: step move (provide/inject counter), value change, page hidden; copy is the plain value', () => {
  assert.equal(REVEAL_RESET, 'arbs.reveal.reset');
  assert.match(vue, /inject<Ref<number> \| null>\(REVEAL_RESET, null\)/);
  assert.match(vue, /watch\(reset, \(\) => apply\('reset'\)\)/);
  assert.match(vue, /watch\(\s*\(\) => \(props\.value === null \? null : plain\(\)\),\s*\(\) => apply\('reset'\),?\s*\)/);
  assert.match(vue, /visibilitychange/);
  assert.match(vue, /apply\('hidden'\)/);
  // no window blur hiding (decision R5: the value may be read in another window)
  assert.doesNotMatch(vue, /addEventListener\('blur'/);
  // copy uses plain(), not the shown text: works while hidden
  assert.match(vue, /const out = props\.format \? props\.format\(plain\(\)\) : plain\(\);/);
  assert.match(view, /provide\(REVEAL_RESET, revealReset\)/);
  const go = /function go\([\s\S]*?\n\}/.exec(view)?.[0] ?? '';
  assert.match(go, /revealReset\.value \+= 1;/);
});

test('every "보기" on the remote page is RevealToggle (6 places), no hand-made handlers', () => {
  assert.doesNotMatch(view, /HoldReveal|data-reveal|@pointerdown|@pointerleave|hold\(/);
  const uses = view.match(/<RevealToggle\b/g) ?? [];
  // 3a tailnet, 3b inside address, 4 tailnet, 4 router outside address, 4 value from it, 4 value from typed address
  assert.equal(uses.length, 6);
});

test('texts: 보기 / 가리기 and the hint say what happens', () => {
  const ko = JSON.parse(readFileSync(join(root, 'locales/ko.json'), 'utf8'));
  const en = JSON.parse(readFileSync(join(root, 'locales/en.json'), 'utf8'));
  assert.equal(ko.remote.show, '보기');
  assert.equal(ko.remote.hide, '가리기');
  assert.equal(en.remote.show, 'Show');
  assert.equal(en.remote.hide, 'Hide');
  assert.match(ko.remote.show_hint, /다시 누르면 가려집니다/);
  assert.match(ko.remote.show_hint, /다른 단계나 화면으로 가면 다시 가려집니다/);
  assert.doesNotMatch(ko.remote.show_hint, /누르고 있는 동안|스페이스/);
});
