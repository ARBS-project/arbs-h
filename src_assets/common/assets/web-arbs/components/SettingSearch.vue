<script setup lang="ts">
// ARBS-H 0.3.3 (H033 #6): setting search at the top of every page (was in the save bar at the bottom, H-SET-209).
// Also loads the settings once after sign-in, as the save bar did.
import { computed, onMounted, ref } from 'vue';
import { useI18n } from 'vue-i18n';

import { SETTING_SEARCH } from '@/logic/config';
import { useSettingsStore } from '@/stores/settings';

const { t } = useI18n();
const settings = useSettingsStore();
const query = ref('');

const results = computed(() => {
  const q = query.value.trim().toLowerCase();
  if (!q) return [];
  return SETTING_SEARCH.filter((e) => t(e.label).toLowerCase().includes(q) || e.key.includes(q));
});

onMounted(() => {
  if (!settings.loaded) void settings.load();
});
</script>

<template>
  <div class="setting-search" role="search" data-feature="H-SET-209" data-setting-search>
    <label class="sr-only" for="arbs-setting-search">{{ t('save.search') }}</label>
    <input
      id="arbs-setting-search"
      v-model="query"
      type="search"
      class="input"
      :placeholder="t('save.search')"
      autocomplete="off"
    />
    <ul v-if="results.length" class="setting-search__results">
      <li v-for="item in results" :key="item.key">
        <RouterLink :to="item.to" @click="query = ''">{{ t(item.label) }}</RouterLink>
      </li>
    </ul>
    <p v-else-if="query.trim()" class="setting-search__results muted">{{ t('save.no_result') }}</p>
  </div>
</template>
