// ARBS-H 0.3.2 (H032 §3-2, docs/analysis/H032.md §3-2): changing a check box, radio button or select never moves or
// resizes anything. On every ARBS WebUI page (all remote access steps, login and first account included), in light,
// dark and narrow (390 px) views, every visible enabled check box / radio / select is changed one at a time. Before the
// change, after it and after putting it back, the script measures every card (and grid item, page head, save bar,
// top bar, dialog panel): x, y, width and height must stay the same to the pixel, every description line keeps its
// number of lines, nothing appears or disappears, and the page width stays the same.
// The only allowed height change is content the user opens on purpose (details): those are opened before measuring.
// Against scripts/mock-server.mjs with an installed Chrome/Edge (PLAYWRIGHT_CHROMIUM_EXECUTABLE_PATH), like screens.mjs.
// GitHub answers come from a fake (no request leaves the PC), every other https request is blocked.
// Usage: node scripts/layout.mjs --base http://127.0.0.1:5180 --out <dir>   (writes layout-results.json, exit 1 on FAIL)
import { mkdirSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

import { chromium } from 'playwright';

const args = Object.fromEntries(
  process.argv.slice(2).reduce((pairs, value, i, all) => (value.startsWith('--') ? [...pairs, [value.slice(2), all[i + 1]]] : pairs), []),
);
const base = args.base ?? 'http://127.0.0.1:5180';
const out = resolve(args.out ?? 'layout');
mkdirSync(out, { recursive: true });
const DEV = '11111111-2222-3333-4444-555555555555';
const APP = 'aaaa1111-0000-4000-8000-000000000002';
const SETTLE_MS = 250;

/** Allowed exceptions: none. An entry would be { page, control, why } and only excuse a height change. */
const EXCEPTIONS = [];

const release = {
  tag_name: 'v0.3.2',
  name: 'ARBS-H 0.3.2',
  draft: false,
  prerelease: false,
  html_url: 'https://github.com/arbs-project/arbs-h/releases/tag/v0.3.2',
  body: 'mock',
  published_at: '2026-11-30T00:00:00Z',
  assets: [{ name: 'arbs-h-0.3.2-setup.exe', state: 'uploaded', size: 1000 }],
};

/** [name, path, mock state, prepare] */
const PAGES = [
  ['status', '/arbs/'],
  ['devices', `/arbs/devices/${DEV}`],
  ['pair', '/arbs/devices/pair'],
  ['apps', `/arbs/apps/${APP}`],
  ['apps-new', '/arbs/apps/new'],
  ...['0', '1', '2', '3a', '3b', '3c', '3d', '5'].map((s) => [`remote-${s}`, `/arbs/remote?step=${s}`]),
  ['remote-4-forward-ok', '/arbs/remote?step=4&via=forward'],
  ['remote-4-forward-private', '/arbs/remote?step=4&via=forward', { net: { routerWan: { state: 'ok', kind: 'private', address: null } } }],
  ['remote-4-forward-none', '/arbs/remote?step=4&via=forward', { net: { routerWan: { state: 'none', kind: 'unknown', address: null } } }],
  ['remote-4-tailscale', '/arbs/remote?step=4&via=tailscale'],
  ['controller', '/arbs/controller'],
  ['display', '/arbs/display'],
  [
    'stats',
    '/arbs/stats',
    null,
    async (p) => {
      await p.click('[data-detail="cccc0000-0000-4000-8000-000000000003"]');
      await p.waitForSelector('[data-stats-detail] .stats');
    },
  ],
  ['troubleshoot', '/arbs/troubleshoot'],
  ['account', '/arbs/account'],
  ['login', '/arbs/', { auth: { authenticated: false, credentials_configured: true, login_required: true } }],
  ['first-account', '/arbs/', { auth: { authenticated: false, credentials_configured: false, login_required: true } }],
];

const VIEWS = [
  ['light', { width: 1366, height: 900 }],
  ['dark', { width: 1366, height: 900 }],
  ['light-390', { width: 390, height: 844 }],
  ['dark-390', { width: 390, height: 844 }],
];

const results = { runs: [], fails: [], counts: { pages: 0, controls: 0, changes: 0, measured: 0 }, external: [] };

async function mock(state) {
  await fetch(`${base}/__mock/state`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(state) });
}

async function context(browser, theme, viewport) {
  const ctx = await browser.newContext({ viewport, colorScheme: theme.startsWith('dark') ? 'dark' : 'light', locale: 'ko-KR' });
  await ctx.addInitScript((value) => {
    try {
      localStorage.setItem('arbs.theme', value);
    } catch {}
  }, theme.startsWith('dark') ? 'dark' : 'light');
  // Playwright tries the last added route first: the GitHub fake goes after the catch-all block.
  await ctx.route(/^https?:\/\/(?!127\.0\.0\.1)/, (route) => {
    results.external.push(route.request().url().replace(/\?.*$/, ''));
    return route.abort();
  });
  await ctx.route('https://api.github.com/**', (route) =>
    route.fulfill({ status: 200, contentType: 'application/json', body: JSON.stringify([release]) }),
  );
  return ctx;
}

/**
 * Tags boxes and description lines with stable keys (first call) and returns their geometry. The page is scrolled to the
 * top first (Playwright scrolls a control into view to click it; the sticky top bar and the fixed save bar would look
 * moved otherwise). Toasts (short notices that float over the page, App.vue) are not part of the layout.
 */
function measureInPage() {
  window.scrollTo(0, 0);
  const BOX = '.card, .grid > *, .page__head, .shell__top, .topbar, .overlay__panel, .remote__steps, .banner, .remote__never';
  const TEXT =
    'small.muted, p.muted, p.reason, .card__title, .card__subtitle, .action__help, .field > span, .switch strong, .check > span, .page__head p, .banner, legend, .swap';
  const visible = (el) => {
    const s = getComputedStyle(el);
    if (s.visibility === 'hidden' || s.display === 'none') return false;
    return el.getClientRects().length > 0;
  };
  const key = (el, prefix) => {
    if (!el.dataset.layoutKey) el.dataset.layoutKey = `${prefix}${(window.__layoutN = (window.__layoutN ?? 0) + 1)}`;
    return el.dataset.layoutKey;
  };
  const name = (el) => {
    const t = (el.getAttribute('data-card') ? `card ${el.getAttribute('data-card')} ` : '') + (el.querySelector?.('.card__title')?.textContent ?? el.textContent ?? '');
    return `${el.tagName.toLowerCase()}.${[...el.classList].join('.')} "${t.trim().replace(/\s+/g, ' ').slice(0, 40)}"`;
  };
  const boxes = {};
  for (const el of document.querySelectorAll(BOX)) {
    if (!visible(el) || el.closest('.swap__item--off') || el.closest('.toast')) continue;
    const r = el.getBoundingClientRect();
    boxes[key(el, 'b')] = { name: name(el), x: Math.round(r.x + window.scrollX), y: Math.round(r.y + window.scrollY), w: Math.round(r.width), h: Math.round(r.height) };
  }
  const lines = {};
  for (const el of document.querySelectorAll(TEXT)) {
    if (!visible(el) || el.closest('.swap__item--off') || el.closest('.toast')) continue;
    const range = document.createRange();
    range.selectNodeContents(el);
    const tops = new Set([...range.getClientRects()].filter((r) => r.width > 0 && r.height > 0).map((r) => Math.round(r.top)));
    lines[key(el, 't')] = { name: name(el), lines: tops.size };
  }
  return { width: document.documentElement.clientWidth, boxes, lines };
}

function compare(a, b) {
  const diffs = [];
  if (a.width !== b.width) diffs.push(`page width ${a.width} -> ${b.width}`);
  for (const [k, v] of Object.entries(a.boxes)) {
    const w = b.boxes[k];
    if (!w) {
      diffs.push(`gone: ${v.name}`);
      continue;
    }
    for (const p of ['x', 'y', 'w', 'h']) if (v[p] !== w[p]) diffs.push(`${p} ${v[p]} -> ${w[p]}: ${v.name}`);
  }
  for (const [k, v] of Object.entries(b.boxes)) if (!a.boxes[k]) diffs.push(`new: ${v.name}`);
  for (const [k, v] of Object.entries(a.lines)) {
    const w = b.lines[k];
    if (!w) diffs.push(`text gone: ${v.name}`);
    else if (v.lines !== w.lines) diffs.push(`lines ${v.lines} -> ${w.lines}: ${v.name}`);
  }
  for (const [k, v] of Object.entries(b.lines)) if (!a.lines[k]) diffs.push(`text new: ${v.name}`);
  return diffs;
}

async function settle(page) {
  await page.waitForTimeout(SETTLE_MS);
}

/** Every visible enabled control, tagged with data-layout-ctl, and how to change it. */
async function controls(page) {
  return page.evaluate(() => {
    const list = [];
    let n = 0;
    const visible = (el) => el.getClientRects().length > 0 && getComputedStyle(el).visibility !== 'hidden';
    const label = (el) =>
      el.getAttribute('data-setting') ||
      el.getAttribute('aria-label') ||
      (el.closest('label')?.textContent ?? el.closest('fieldset')?.querySelector('legend')?.textContent ?? el.name ?? '').trim().replace(/\s+/g, ' ').slice(0, 40);
    for (const el of document.querySelectorAll('input[type="checkbox"], select')) {
      if (!visible(el) || el.disabled) continue;
      el.dataset.layoutCtl = String(++n);
      if (el.tagName === 'SELECT') {
        const others = [...el.options].filter((o) => !o.disabled && o.value !== el.value).map((o) => o.value);
        if (others.length) list.push({ id: n, kind: 'select', label: label(el), original: el.value, values: others });
      } else list.push({ id: n, kind: 'checkbox', label: label(el), original: el.checked });
    }
    const groups = new Map();
    for (const el of document.querySelectorAll('input[type="radio"]')) {
      if (!visible(el) || el.disabled) continue;
      el.dataset.layoutCtl = String(++n);
      const g = groups.get(el.name) ?? [];
      g.push({ id: n, checked: el.checked, value: el.value });
      groups.set(el.name, g);
    }
    for (const [name, g] of groups) {
      const original = g.find((r) => r.checked);
      for (const r of g) if (!r.checked) list.push({ id: r.id, kind: 'radio', label: `${name}=${r.value}`, original: original?.id ?? null });
    }
    return list;
  });
}

async function apply(page, c, value) {
  const sel = `[data-layout-ctl="${c.id}"]`;
  if (c.kind === 'select') await page.selectOption(sel, value);
  else if (c.kind === 'checkbox') await page.click(sel);
  else await page.check(sel);
}

async function restore(page, c) {
  const sel = `[data-layout-ctl="${c.id}"]`;
  if (c.kind === 'select') await page.selectOption(sel, c.original);
  else if (c.kind === 'checkbox') await page.click(sel);
  else if (c.original !== null) await page.check(`[data-layout-ctl="${c.original}"]`);
}

const browser = await chromium.launch({ executablePath: process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE_PATH, headless: true });
try {
  for (const [view, viewport] of VIEWS) {
    const ctx = await context(browser, view, viewport);
    const page = await ctx.newPage();
    for (const [name, path, state, prepare] of PAGES) {
      await mock({ reset: true });
      if (state) await mock(state);
      await page.goto(`${base}${path}`);
      await page.waitForSelector('.page, .overlay__panel', { timeout: 15000 });
      await page.waitForTimeout(600);
      if (prepare) await prepare(page);
      // content the user opens on purpose is opened first (the allowed height change happens before measuring)
      await page.evaluate(() => document.querySelectorAll('details').forEach((d) => (d.open = true)));
      await settle(page);
      results.counts.pages++;
      const list = await controls(page);
      results.counts.controls += list.length;
      const run = { view, page: name, controls: list.length, changes: 0, fails: 0 };
      for (const c of list) {
        const values = c.kind === 'select' ? c.values : [null];
        for (const value of values) {
          const before = await page.evaluate(measureInPage);
          await apply(page, c, value);
          await settle(page);
          const after = await page.evaluate(measureInPage);
          await restore(page, c);
          await settle(page);
          const back = await page.evaluate(measureInPage);
          results.counts.changes++;
          results.counts.measured += Object.keys(before.boxes).length + Object.keys(before.lines).length;
          run.changes++;
          const what = `${c.kind} ${c.label}${value !== null ? ` -> ${value}` : ''}`;
          const excused = EXCEPTIONS.some((e) => e.page === name && e.control === c.label);
          for (const [when, diffs] of [
            ['changed', compare(before, after)],
            ['put back', compare(before, back)],
          ]) {
            const real = excused ? diffs.filter((d) => !/^h /.test(d)) : diffs;
            if (real.length) {
              run.fails++;
              results.fails.push({ view, page: name, control: what, when, diffs: real.slice(0, 12) });
              console.log(`FAIL ${view} ${name}: ${what} (${when}): ${real.slice(0, 4).join(' | ')}`);
            }
          }
        }
      }
      results.runs.push(run);
      if (!run.fails) console.log(`ok   ${view} ${name}: ${run.controls} controls, ${run.changes} changes, 0 moved`);
    }
    await ctx.close();
  }
} finally {
  await browser.close();
  results.counts.external = results.external.length;
  writeFileSync(join(out, 'layout-results.json'), JSON.stringify(results, null, 2));
  console.log(
    `pages ${results.counts.pages}, controls ${results.counts.controls}, changes ${results.counts.changes}, fails ${results.fails.length}, blocked outside requests ${results.external.length}`,
  );
  process.exitCode = results.fails.length || results.external.length ? 1 : 0;
}
