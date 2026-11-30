<script setup lang="ts">
// ARBS-H UI1b: one-line reason under a disabled control (D-UI-3). Uses the normal muted
// text colour (AA), not the disabled grey. Link the control with aria-describedby="id".
// 0.3.2 (H032 §3-2): with `choices` (every reason this control can get) the line always keeps its place: all choices
// share one grid cell and only the current one is visible (plus `ok`, the text shown when there is no reason), so a
// check box or select that adds or removes a reason never changes the card height or moves the next card.
import { computed } from 'vue';
import { useI18n } from 'vue-i18n';

const props = defineProps<{ id: string; reason: string | null; choices?: string[]; ok?: string }>();
const { t } = useI18n();
const OK = '__ok';
const current = computed(() => props.reason ?? (props.ok ? OK : ''));
const items = computed(() => {
  const keys = [...(props.choices ?? [])];
  if (props.reason && !keys.includes(props.reason)) keys.push(props.reason);
  const list = keys.map((k) => ({ key: k, text: t(k), reason: true }));
  if (props.ok) list.push({ key: OK, text: t(props.ok), reason: false });
  return list;
});
</script>

<template>
  <p v-if="choices" :id="id" class="reason reason--kept swap" data-reason-kept :data-reason="reason ? '' : undefined">
    <span
      v-for="c in items"
      :key="c.key"
      class="swap__item"
      :class="{ 'swap__item--off': c.key !== current, 'swap__item--reason': c.reason }"
      :data-swap="c.key"
      :aria-hidden="c.key === current ? undefined : 'true'"
      >{{ c.text }}</span
    >
  </p>
  <p v-else-if="reason" :id="id" class="reason" data-reason>{{ t(reason) }}</p>
</template>
