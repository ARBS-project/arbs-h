<script setup lang="ts">
// ARBS-H 0.3.3 (H033 #6): "restart needed" is a notice at the top of the page (was a button in the save bar).
// Shown after a card saved a setting that needs an ARBS-H restart, until the restart.
import { useI18n } from 'vue-i18n';

import { useHostStore } from '@/stores/host';
import { useSettingsStore } from '@/stores/settings';

const { t } = useI18n();
const settings = useSettingsStore();
const host = useHostStore();
</script>

<template>
  <div v-if="settings.restartPending" class="banner banner--warn restart-notice" role="status" data-restart-notice>
    <p>{{ t('save.restart_notice') }}</p>
    <button class="button button--primary" type="button" :disabled="!host.online" data-restart @click="host.restart()">
      {{ t('common.restart') }}
    </button>
  </div>
</template>
