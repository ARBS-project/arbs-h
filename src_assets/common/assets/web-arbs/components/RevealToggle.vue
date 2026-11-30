<script setup lang="ts">
// ARBS-H 0.3.2 (H032 §1, docs/analysis/H032.md §1-2): one hidden address row with a "보기 / 가리기" toggle
// (+ optional "복사"). One click shows the value, the next click hides it; aria-pressed tells the state.
// Hidden again when the wizard moves to another step (REVEAL_RESET from the page), when the value changes, and when the
// page goes to the background. Leaving the page unmounts the row, so nothing stays shown.
// "복사" copies the plain value even while it is hidden. The value is never stored, logged or sent.
import { computed, inject, onBeforeUnmount, onMounted, ref, watch, type Ref } from 'vue';
import { useI18n } from 'vue-i18n';

import SwapText from '@/components/SwapText.vue';
import { MASK, type HiddenText } from '@/logic/remote';
import { nextToggle, REVEAL_RESET, type ToggleEvent } from '@/logic/reveal';
import { useUiStore } from '@/stores/ui';

const props = defineProps<{
  value: HiddenText | string | null;
  label: string;
  /** Turns the plain value (or ●●●) into the text to show / copy, e.g. moonlightAddress(v, base). */
  format?: (plain: string) => string;
  copy?: boolean;
}>();

const { t } = useI18n();
const ui = useUiStore();
const shown = ref(false);
const uid = Math.random().toString(36).slice(2, 10);
const codeId = `reveal-value-${uid}`;
const hintId = `reveal-hint-${uid}`;

function plain(): string {
  const v = props.value;
  if (v === null) return '';
  return typeof v === 'string' ? v : v.reveal();
}
const text = computed(() => {
  const base = shown.value && props.value !== null ? plain() : MASK;
  return props.format ? props.format(base) : base;
});

function apply(ev: ToggleEvent): void {
  shown.value = nextToggle(shown.value, ev);
}

// The page moved to another step: hide.
const reset = inject<Ref<number> | null>(REVEAL_RESET, null);
if (reset) watch(reset, () => apply('reset'));
// A new value (typed address, router asked again): hide.
watch(
  () => (props.value === null ? null : plain()),
  () => apply('reset'),
);

function onVisibility(): void {
  if (document.visibilityState === 'hidden') apply('hidden');
}
onMounted(() => document.addEventListener('visibilitychange', onVisibility));
onBeforeUnmount(() => document.removeEventListener('visibilitychange', onVisibility));

async function doCopy(): Promise<void> {
  if (props.value === null) return;
  const out = props.format ? props.format(plain()) : plain();
  try {
    await navigator.clipboard.writeText(out);
    ui.say(t('remote.copied'));
  } catch {
    ui.say(t('remote.copy_failed'), 'error');
  }
}
</script>

<template>
  <div class="remote__address">
    <span class="muted">{{ label }}</span>
    <code :id="codeId" data-address>{{ text }}</code>
    <button
      class="button button--ghost remote__reveal"
      type="button"
      data-reveal
      :aria-pressed="shown"
      :aria-controls="codeId"
      :aria-describedby="hintId"
      :disabled="value === null"
      @click="apply('click')"
    >
      <SwapText
        tag="span"
        :current="shown ? 'hide' : 'show'"
        :choices="[
          { key: 'show', text: t('remote.show') },
          { key: 'hide', text: t('remote.hide') },
        ]"
      />
    </button>
    <span :id="hintId" class="sr-only">{{ t('remote.show_hint') }}</span>
    <button v-if="copy" class="button button--ghost" type="button" data-copy :disabled="value === null" @click="doCopy">
      {{ t('remote.copy') }}
    </button>
  </div>
</template>
