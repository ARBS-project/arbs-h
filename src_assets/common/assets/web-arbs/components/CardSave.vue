<script setup lang="ts">
// ARBS-H 0.3.3 (H033 #6, EA-H033-R-01): the one way to save settings = this "저장" at the bottom of each card
// (H-SET-208, H-V2SET-01). It saves only this card's keys (PATCH /api/config, changed keys only); the result is a short
// notice (H-NAV-10: saved / applies after streaming / restart needed / failed) and "restart needed" stays as the notice
// at the top of the page (components/RestartNotice.vue). The reason line keeps its place (no layout move).
import { computed } from 'vue';
import { useI18n } from 'vue-i18n';

import ActionRow from '@/components/ActionRow.vue';
import { cardChanges, type SaveCardId } from '@/logic/config';
import { firstReason, offlineReason, unchangedReason } from '@/logic/rules';
import { useHostStore } from '@/stores/host';
import { useSettingsStore } from '@/stores/settings';
import { useUiStore } from '@/stores/ui';

const props = defineProps<{ card: SaveCardId }>();
const { t } = useI18n();
const settings = useSettingsStore();
const host = useHostStore();
const ui = useUiStore();

const changes = computed(() => cardChanges(settings.original, settings.draft, props.card));
const reason = computed(() => firstReason(offlineReason(host.online), unchangedReason(changes.value.length)));
const reasonId = computed(() => `reason-save-${props.card}`);

async function save(): Promise<void> {
  if (reason.value || settings.state === 'saving') return;
  const next = await settings.saveCard(props.card);
  const text: Record<string, string> = {
    saved: 'save.state_saved',
    deferred: 'save.state_deferred',
    restart: 'save.state_restart',
    error: 'save.failed',
  };
  if (text[next]) ui.say(t(text[next]), next === 'error' ? 'error' : 'info');
}
</script>

<template>
  <div class="card__foot" data-feature="H-SET-208" data-feature-2="H-V2SET-01" data-feature-3="H-NAV-10" :data-card-save="card">
    <ActionRow :reason-id="reasonId" :reason="reason" :reason-choices="['reason.offline', 'reason.no_changes']" reason-ok="save.card_hint">
      <button
        class="button button--primary"
        type="button"
        :disabled="!!reason || settings.state === 'saving'"
        :aria-disabled="!!reason"
        :aria-describedby="reasonId"
        :data-save="card"
        @click="save()"
      >
        {{ t('save.save') }}
      </button>
    </ActionRow>
  </div>
</template>
