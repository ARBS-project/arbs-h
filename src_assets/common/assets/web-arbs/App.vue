<script setup lang="ts">
// ARBS-H UI1b: shell = fixed top bar + menu + card page + save bar + footer notice.
// Login / first account and the offline cover sit on top (R1, R2).
// 0.3.2 (H032): short notices are a floating toast (they no longer push the cards down).
// 0.3.3 (H033 #6): no save bar. Each settings card has its own "저장"; setting search and the "restart needed" notice
// are at the top of the page; leaving a page with unsaved settings asks first (menu, address change, closing the tab).
import { computed, onBeforeUnmount, onMounted } from 'vue';
import { useI18n } from 'vue-i18n';
import { useRoute, useRouter } from 'vue-router';

import FooterNotice from '@/components/FooterNotice.vue';
import LoginOverlay from '@/components/LoginOverlay.vue';
import NavMenu from '@/components/NavMenu.vue';
import OfflineOverlay from '@/components/OfflineOverlay.vue';
import RestartNotice from '@/components/RestartNotice.vue';
import SettingSearch from '@/components/SettingSearch.vue';
import TopBar from '@/components/TopBar.vue';
import { mayLeave } from '@/logic/config';
import { useHostStore } from '@/stores/host';
import { useSettingsStore } from '@/stores/settings';
import { useUiStore } from '@/stores/ui';

const { t } = useI18n();
const route = useRoute();
const router = useRouter();
const host = useHostStore();
const settings = useSettingsStore();
const ui = useUiStore();

const removeLeaveGuard = router.beforeEach((to, from) => {
  const samePage = to.path === from.path;
  if (!mayLeave(settings.dirty, samePage, () => window.confirm(t('save.leave_confirm')))) return false;
  if (settings.dirty && !samePage) settings.discard();
  return true;
});

function onBeforeUnload(event: BeforeUnloadEvent): void {
  if (!settings.dirty) return;
  event.preventDefault();
  event.returnValue = '';
}

onMounted(() => window.addEventListener('beforeunload', onBeforeUnload));
onBeforeUnmount(() => {
  window.removeEventListener('beforeunload', onBeforeUnload);
  removeLeaveGuard();
});

const routeNotice = computed(() => {
  const notice = route.query.notice;
  return typeof notice === 'string' && notice ? `guard.${notice}` : '';
});
</script>

<template>
  <div class="shell" :class="{ 'shell--nav-open': ui.navOpen }">
    <TopBar />
    <div class="shell__body">
      <NavMenu />
      <main id="main" class="shell__main" tabindex="-1">
        <div v-if="host.signedIn" class="shell__top" data-page-top>
          <SettingSearch />
          <RestartNotice />
        </div>
        <p v-if="routeNotice" class="banner banner--info" role="status" data-guard-notice>{{ t(routeNotice) }}</p>
        <RouterView v-if="host.signedIn" />
        <section v-else class="card card--muted" aria-live="polite">
          <h2 class="card__title">{{ t('auth.locked_title') }}</h2>
          <p class="muted">{{ t(host.needsSetup ? 'reason.need_account' : 'reason.need_login') }}</p>
        </section>
        <FooterNotice />
      </main>
    </div>
    <!-- H032 §3-2 (C12): short notices float above the page instead of pushing every card down for 6 seconds. -->
    <p v-if="ui.notice" class="banner toast" :class="ui.noticeTone === 'error' ? 'banner--error' : 'banner--info'" role="status" data-notice>
      {{ ui.notice }}
    </p>
    <LoginOverlay v-if="host.authLoaded && !host.signedIn && host.online" />
    <OfflineOverlay v-if="!host.online" />
  </div>
</template>
