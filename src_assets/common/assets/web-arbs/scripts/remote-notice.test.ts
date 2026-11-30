// ARBS-H 0.3.2 (H032 §2, decisions R2 / R3 / R4): the "this guide is not automatic" box on the first remote access
// screen, its wording matched to what ARBS-H really does, and the badge on every step title (직접 하기 / ARBS-H가 확인 /
// ARBS-H가 자동 요청). The UPnP exception is said only where UPnP can be turned on.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { STEP_BADGES, STEPS } from '../logic/remote.ts';

const root = fileURLToPath(new URL('..', import.meta.url));
const view = readFileSync(join(root, 'views/RemoteAccessView.vue'), 'utf8');
const ko = JSON.parse(readFileSync(join(root, 'locales/ko.json'), 'utf8'));
const en = JSON.parse(readFileSync(join(root, 'locales/en.json'), 'utf8'));

test('notice box: only on the first step, above the step row, warning colours, one per page', () => {
  const box = /<section v-if="step === '0'" class="banner banner--warn remote__notice" data-remote-notice role="note"[^>]*>/.exec(view);
  assert.ok(box, 'notice box on step 0');
  assert.equal((view.match(/data-remote-notice/g) ?? []).length, 1);
  assert.ok(view.indexOf('data-remote-notice') < view.indexOf('class="remote__steps"'), 'before the step row');
  assert.ok(view.indexOf('class="page__head"') < view.indexOf('data-remote-notice'), 'under the page title');
  assert.match(view, /<i18n-t keypath="remote\.notice_text" tag="p" scope="global">\s*<template #self>\s*<strong>\{\{ t\('remote\.notice_self'\) \}\}<\/strong>/);
});

test('notice wording (R2): title kept, nothing on the router or firewall is changed for the user, the exceptions said', () => {
  assert.equal(ko.remote.notice_title, '이 안내는 자동 설정이 아닙니다');
  assert.match(ko.remote.notice_text, /공유기나 Windows 방화벽을 대신 바꾸지 않습니다/);
  assert.match(ko.remote.notice_text, /\{self\} 하셔야 합니다/);
  assert.equal(ko.remote.notice_self, '직접');
  assert.match(ko.remote.notice_text, /확인과 값 만들기\(복사\)/);
  assert.match(ko.remote.notice_text, /ARBS-H 자신의 설정은 단계 안의 버튼을 누를 때만 바꿉니다/);
  assert.match(ko.remote.notice_firewall, /설치할 때 이미 넣었습니다/);
  assert.match(en.remote.notice_title, /does not set anything up for you/);
  assert.match(en.remote.notice_text, /does not change your router or Windows Firewall for you/);
  assert.match(en.remote.notice_text, /\{self\}/);
  assert.match(en.remote.notice_firewall, /already added when ARBS-H was installed/);
});

test('step badges (R3 / R4): the table of who does what', () => {
  assert.deepEqual(Object.keys(STEP_BADGES).sort(), [...STEPS].sort());
  assert.deepEqual(STEP_BADGES, {
    '0': [],
    '1': ['check'],
    '2': ['self'],
    '3a': ['self', 'check'],
    '3b': ['self'],
    '3c': ['auto'],
    '3d': ['self'],
    '4': ['self', 'check'],
    '5': ['check'],
  });
  for (const s of ['1', '2', '3a', '3b', '3c', '3d', '4', '5']) {
    assert.match(view, new RegExp(`<h2 class="card__title">[^<]*<StepBadges step="${s}" /></h2>`), `badge on step ${s}`);
  }
  assert.doesNotMatch(view, /<StepBadges step="0"/);
  // not in the step row (its width would change)
  const row = /<nav class="remote__steps"[\s\S]*?<\/nav>/.exec(view)?.[0] ?? '';
  assert.doesNotMatch(row, /StepBadges|badge/);
  assert.equal(ko.remote.badge_self, '직접 하기');
  assert.equal(ko.remote.badge_check, 'ARBS-H가 확인');
  assert.equal(ko.remote.badge_auto, 'ARBS-H가 자동 요청');
  const comp = readFileSync(join(root, 'components/StepBadges.vue'), 'utf8');
  assert.match(comp, /class="badge badge--step" :data-step-badge="b">\{\{ t\(`remote\.badge_\$\{b\}`\) \}\}/);
});

test('UPnP exception only where UPnP can be turned on (step 2 card and step 3c), web screen port excluded', () => {
  assert.equal(ko.remote.m_upnp_auto, '켜면 ARBS-H가 공유기에 규칙을 자동으로 요청합니다(웹 화면 포트 제외).');
  assert.match(en.remote.m_upnp_auto, /not the web screen port/);
  assert.match(ko.remote.s3c_policy, /자동으로 요청합니다/);
  assert.match(ko.remote.s3c_policy, /관리 화면\(웹 UI\) 포트와 USB\/IP 포트는 절대 열지 않습니다/);
  assert.match(ko.remote.s3c_policy, /스트리밍 포트 6개/);
  assert.equal((view.match(/remote\.m_upnp_auto/g) ?? []).length, 1);
  const upnpCard = /data-method="upnp"[\s\S]*?<\/div>\s*<\/div>/.exec(view)?.[0] ?? '';
  assert.match(upnpCard, /remote\.m_upnp_auto/);
  // the automatic wording is not used anywhere else in the remote texts
  for (const [k, v] of Object.entries(ko.remote as Record<string, string>)) {
    // sum_rules_upnp: the finish summary after choosing UPnP (0.3.1)
    if (['m_upnp_auto', 's3c_policy', 'badge_auto', 'sum_rules_upnp'].includes(k)) continue;
    assert.doesNotMatch(v, /자동으로 요청|자동 요청/, k);
  }
});
