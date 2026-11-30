<script setup lang="ts">
// ARBS-H 0.3.2 (H032 §2): small badges next to a remote access step title: 직접 하기 / ARBS-H가 확인 / ARBS-H가 자동 요청.
// The words tell the difference (not only the colour).
import { useI18n } from 'vue-i18n';

import { STEP_BADGES, type Step } from '@/logic/remote';

defineProps<{ step: Step }>();
const { t } = useI18n();
</script>

<template>
  <span v-for="b in STEP_BADGES[step]" :key="b" class="badge badge--step" :data-step-badge="b">{{ t(`remote.badge_${b}`) }}</span>
</template>
