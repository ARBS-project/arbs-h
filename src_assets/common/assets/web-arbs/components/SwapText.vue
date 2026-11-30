<script setup lang="ts">
// ARBS-H 0.3.2 (H032 §3-2): a line whose text depends on a value, without moving anything around it.
// Every choice is laid out in the same grid cell and only the current one is visible, so the box always has the height
// of the longest choice: changing a select or a check box never re-wraps the card or moves the next card.
// Hidden choices are visibility:hidden + aria-hidden, so screen readers and aria-describedby read the current one only.
defineProps<{
  current: string;
  choices: { key: string; text: string; reason?: boolean }[];
  id?: string;
  tag?: string;
}>();
</script>

<template>
  <component :is="tag ?? 'p'" :id="id" class="swap">
    <span
      v-for="c in choices"
      :key="c.key"
      class="swap__item"
      :class="{ 'swap__item--off': c.key !== current, 'swap__item--reason': c.reason }"
      :data-swap="c.key"
      :aria-hidden="c.key === current ? undefined : 'true'"
      >{{ c.text }}</span
    >
  </component>
</template>
