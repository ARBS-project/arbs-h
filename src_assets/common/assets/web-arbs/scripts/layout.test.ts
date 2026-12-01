// ARBS-H 0.3.2 (H032 §3, docs/analysis/H032.md §3): static checks of the one card system and of the "nothing moves when a
// value changes" rules. The browser check that really changes every check box / radio / select and measures the cards
// is scripts/layout.mjs (light, dark, 390 px).
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const read = (p: string) => readFileSync(join(root, p), 'utf8');
const css = read('styles/base.css');
const rule = (selector: string) => {
  const esc = selector.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  return new RegExp(`(^|\\n)${esc} \\{([^}]*)\\}`).exec(css)?.[2] ?? '';
};
const views = readdirSync(join(root, 'views')).map((f) => [f, read(`views/${f}`)] as const);
const components = readdirSync(join(root, 'components')).map((f) => [f, read(`components/${f}`)] as const);
const templates = [...views, ...components, ['App.vue', read('App.vue')] as const];

test('3-1: one grid: 6 equal columns (minmax(0, 1fr)), cards in a row stretched to the same height', () => {
  const grid = rule('.grid');
  assert.match(grid, /grid-template-columns: repeat\(6, minmax\(0, 1fr\)\);/);
  assert.match(grid, /align-items: stretch;/);
  assert.match(grid, /gap: var\(--arbs-card-gap\);/);
  assert.match(rule('.grid > *'), /grid-column: span 3;/, 'half is the default');
  assert.match(rule('.grid > .card--third'), /grid-column: span 2;/);
  assert.match(rule('.grid > .card--wide'), /grid-column: 1 \/ -1;/);
  for (const sel of ['.grid', '.stats']) assert.doesNotMatch(rule(sel), /auto-fit|auto-fill/, `${sel}: no width-dependent column count`);
});

test('3-1: card measures are shared tokens (padding, gap, title size, title gap, stack), button row at the bottom', () => {
  for (const token of ['--arbs-card-pad', '--arbs-card-gap', '--arbs-card-title-size', '--arbs-card-title-gap', '--arbs-subtitle-size', '--arbs-stack']) {
    assert.match(rule(':root'), new RegExp(`${token}: `), token);
  }
  const card = rule('.card');
  assert.match(card, /display: flex;/);
  assert.match(card, /flex-direction: column;/);
  assert.match(card, /padding: var\(--arbs-card-pad\);/);
  assert.match(rule('.card__title'), /font-size: var\(--arbs-card-title-size\);/);
  assert.match(rule('.card > .card__title + *'), /margin-top: var\(--arbs-card-title-gap\);/);
  assert.match(rule('.card > .card__foot'), /margin-top: auto;/);
  assert.match(css, /\.card > \* \+ \*,\n\.card__foot > \* \+ \* \{\n {2}margin-top: var\(--arbs-stack\);/);
  // the stacking rule comes after the control rules (it has to win over .row / .field / .banner margins)
  assert.ok(css.indexOf('.card > * + *') > css.indexOf('.row {') && css.indexOf('.card > * + *') > css.indexOf('.field {'));
  // per-page overrides removed
  for (const gone of ['.card--narrow', '.stats-session__title', '.remote__method {', '.remote__methods {']) assert.ok(!css.includes(gone), gone);
});

test('3-1: only the allowed card classes; no inline style in any screen', () => {
  const allowed = new Set(['card', 'card--wide', 'card--third', 'card--inner', 'card--error', 'card--muted']);
  for (const [name, text] of templates) {
    for (const m of text.matchAll(/class="([^"]*)"/g)) {
      for (const c of m[1]!.split(/\s+/)) if (/^card(--|$)/.test(c)) assert.ok(allowed.has(c), `${name}: ${c}`);
    }
    assert.doesNotMatch(text, /\sstyle="/, `${name}: inline style`);
    assert.doesNotMatch(text, /:style=/, `${name}: bound style`);
  }
});

test('3-1: one width breakpoint (860px); below it every card and the statistic numbers are one column', () => {
  const medias = [...css.matchAll(/@media ([^{]+)\{/g)].map((m) => m[1]!.trim());
  assert.deepEqual(medias, ['(max-width: 860px)']);
  const narrow = css.slice(css.indexOf('@media (max-width: 860px)'));
  assert.match(narrow, /\.grid > \*,\n {2}\.grid > \.card--third,\n {2}\.grid > \.card--wide \{\n {4}grid-column: 1 \/ -1;/);
  assert.match(narrow, /\.stats \{\n {4}grid-template-columns: minmax\(0, 1fr\);/);
  assert.match(rule('.stats'), /grid-template-columns: repeat\(3, minmax\(0, 1fr\)\);/, 'statistics numbers in thirds');
});

test('3-1: card sizes per page (the table in the report)', () => {
  const v = (f: string) => views.find(([n]) => n === f)![1];
  const cards = (f: string) => [...v(f).matchAll(/<section[^>]*class="(card[^"]*)"[^>]*data-card="(\w)"/g)].map((m) => m[1]);
  // 0.3.3 (H033): "마지막 접속 시도" (wide, only with a warning) on the status page, "설정 백업" (wide) on the account page.
  assert.deepEqual(cards('StatusView.vue'), ['card', 'card', 'card card--wide', 'card card--wide card--error', 'card card--wide']);
  assert.deepEqual(cards('ControllerView.vue'), ['card', 'card']);
  assert.deepEqual(cards('DisplayView.vue'), ['card card--muted', 'card', 'card', 'card card--wide']);
  assert.deepEqual(cards('DevicesView.vue'), ['card', 'card']);
  assert.deepEqual(cards('AppsView.vue'), ['card', 'card']);
  assert.deepEqual(cards('PairView.vue'), ['card']);
  assert.deepEqual(cards('AccountView.vue'), ['card', 'card', 'card', 'card card--wide', 'card', 'card']);
  assert.deepEqual(cards('StatsView.vue'), ['card card--wide', 'card card--wide', 'card card--wide']);
  assert.deepEqual(cards('TroubleshootView.vue'), ['card', 'card', 'card card--wide', 'card card--wide']);
  assert.match(v('PairView.vue'), /<div class="grid">\s*<section class="card"/, 'pairing card is a half inside the grid');
  assert.match(v('StatsView.vue'), /<dl class="stats" data-host-usage>/, 'host usage: three thirds');
  assert.equal((v('RemoteAccessView.vue').match(/class="card card--inner remote__method"/g) ?? []).length, 4);
});

test('3-2 S1: pressed / current never changes the font weight (button widths stay)', () => {
  assert.doesNotMatch(rule(".segmented__item[aria-pressed='true']"), /font-weight/);
  assert.match(rule('.segmented__item'), /font-weight: 600;/);
  assert.doesNotMatch(rule(".remote__step[aria-current='step']"), /font-weight/);
});

test('3-2 S4: the scroll bar never changes the page width', () => {
  assert.match(rule('html'), /scrollbar-gutter: stable;/);
});

test('3-2: text that depends on a value keeps its place (SwapText / ReasonText choices), no box that appears', () => {
  assert.match(rule('.swap'), /display: grid;/);
  assert.match(rule('.swap__item'), /grid-area: 1 \/ 1;/);
  assert.match(rule('.swap__item--off'), /visibility: hidden;/);
  const swap = read('components/SwapText.vue');
  assert.match(swap, /:aria-hidden="c\.key === current \? undefined : 'true'"/);
  const reason = read('components/ReasonText.vue');
  assert.match(reason, /v-if="choices"/);
  const v = (f: string) => views.find(([n]) => n === f)![1];
  // C1 / C2 gamepad help and the input-off reason in one place; DualSense reason line kept
  assert.match(v('ControllerView.vue'), /<SwapText id="help-gamepad"/);
  assert.match(v('ControllerView.vue'), /:choices="\['reason\.controller_off', 'reason\.need_dualsense'\]"\s*ok="controller\.ds_ok"/);
  // C4 / C5 no "restart" box that appears after a change
  assert.doesNotMatch(v('ControllerView.vue'), /v-if="(triggerChanged|preciseChanged|triggerOld)"/);
  assert.match(v('ControllerView.vue'), /data-restart-hint/);
  // C6 / C7 / C9 / C18 / pairing: reason lines kept with an ok text
  assert.match(v('DevicesView.vue'), /reason-id="reason-device-save"[\s\S]*?:reason-choices="\['reason\.need_device_name', 'reason\.no_changes'\]"/);
  assert.match(v('AppsView.vue'), /reason-id="reason-app-save"[\s\S]*?:reason-choices="\['reason\.need_app_name'\]"/);
  assert.match(v('AccountView.vue'), /reason-id="reason-password" :reason="reason" :reason-choices="PASSWORD_REASONS" reason-ok="account\.password_ok"/);
  assert.match(v('PairView.vue'), /:reason-choices="PAIR_REASONS" reason-ok="pair\.approve_ok"/);
  // 0.3.3 (H033 #6): the per-card save keeps its reason line in place too
  assert.match(read('components/CardSave.vue'), /:reason-choices="\['reason\.offline', 'reason\.no_changes'\]" reason-ok="save\.card_hint"/);
  // C8 step 2 answer box: all answers in one cell
  assert.match(v('RemoteAccessView.vue'), /class="banner banner--ok swap" :data-recommend="advice\.method"/);
  // C12 notices float (toast), not inserted at the top of the page
  assert.match(read('App.vue'), /class="banner toast"/);
  assert.match(rule('.toast'), /position: fixed;/);
  // C13 / C14 / C16 buttons whose label changes keep the width of the longer label
  assert.match(v('TroubleshootView.vue'), /:current="following \? 'pause' : 'resume'"/);
  assert.match(v('StatsView.vue'), /:current="s\.uuid === detailUuid \? 'close' : 'open'"/);
  assert.match(read('components/RevealToggle.vue'), /:current="shown \? 'hide' : 'show'"/);
  // log viewer has a fixed height (a filter that shows fewer lines does not shrink the card)
  assert.match(rule('.log'), /height: 28rem;/);
  // C17 card--muted is defined
  assert.match(rule('.card--muted'), /background: var\(--arbs-surface-2\);/);
});

test('3-3: help is under the buttons (ActionRow), never next to a button', () => {
  const row = read('components/ActionRow.vue');
  // order: button row, help, then reason
  assert.ok(row.indexOf('action__buttons') < row.indexOf('action__help') && row.indexOf('action__help') < row.indexOf('<ReasonText'));
  assert.match(rule('.action__help'), /margin: var\(--arbs-help-gap\) 0 0;/);
  for (const [name, text] of views) {
    // a button (or button link) directly followed by a small / muted text on the same level = text next to a button
    assert.doesNotMatch(text, /<\/button>\s*<small/, `${name}: small text right after a button`);
    assert.doesNotMatch(text, /<\/button>\s*<span class="muted"/, `${name}: muted text right after a button`);
    assert.doesNotMatch(text, /<span class="muted"[^>]*>[^<]*<\/span>\s*<button/, `${name}: muted text right before a button`);
  }
  const v = (f: string) => views.find(([n]) => n === f)![1];
  assert.match(v('DisplayView.vue'), /<ActionRow :help="t\('display\.reset_help'\)" help-id="help-display-reset">/);
  assert.match(v('DisplayView.vue'), /<ActionRow :help="t\('display\.terminate_help'\)"/);
  assert.match(v('AccountView.vue'), /<ActionRow :help="t\('account\.logout_help'\)"/);
  assert.match(v('TroubleshootView.vue'), /<ActionRow :help="t\('trouble\.force_close_help'\)"/);
  assert.match(v('TroubleshootView.vue'), /<ActionRow :help="t\('trouble\.restart_help'\)"/);
  // status: version card = state line, button row with help, links (footer gaps), version info
  const status = v('StatusView.vue');
  assert.ok(status.indexOf('data-action="update-check"') < status.indexOf('<nav class="links"') && status.indexOf('<nav class="links"') < status.indexOf('data-feature="H-V2MNT-02"'));
  assert.match(rule('.links'), /gap: 0\.3rem 1rem;/);
  assert.equal((status.match(/<div class="card__foot">/g) ?? []).length, 2, 'both top cards have their buttons at the bottom');
});
