<script setup lang="ts">
// ARBS-H 0.3.2 (H032 §3-3): one look for "buttons + what they do" on every page: the button row first, the help line
// under it (small grey text, starting at the left edge of the first button), then the reason line when a button is
// disabled. Never text next to a button, so a long help text cannot wrap around it.
import ReasonText from '@/components/ReasonText.vue';

defineProps<{
  help?: string;
  helpId?: string;
  reasonId?: string;
  reason?: string | null;
  reasonChoices?: string[];
  reasonOk?: string;
}>();
</script>

<template>
  <div class="action">
    <div class="row action__buttons"><slot /></div>
    <p v-if="help" :id="helpId" class="action__help muted" data-action-help>{{ help }}</p>
    <slot name="after" />
    <ReasonText v-if="reasonId" :id="reasonId" :reason="reason ?? null" :choices="reasonChoices" :ok="reasonOk" />
  </div>
</template>
