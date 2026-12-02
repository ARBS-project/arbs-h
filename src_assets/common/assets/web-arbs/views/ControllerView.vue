<script setup lang="ts">
// ARBS-H UI1b card C "ARBS 컨트롤러": H-SET-065/067/069/071/203/204/205.
// First input fields for arbs_trigger_status and arbs_enet_precise_time (PATCH /api/config).
// D-UI-3 R6 (gamepad input off) and R7 (H021: the pad is not made a DualSense for this type).
// H021: gamepad list = ARBS-confirmed types only (a hidden current value is shown as is, with a note),
// trigger status h2b by default, "off" in the advanced part, "enabled" only when it is the current value.
// Nothing here changes a value by itself; only the user's choice goes into the PATCH.
// 0.3.2 (H032 §3-2): changing a switch or select never moves or re-wraps anything: the help under the gamepad type and
// the trigger status keeps the height of its longest text (SwapText), the reason lines keep their place (ReasonText
// choices + ok text), and the "restart needed" notes are always-visible help instead of boxes that appear.
// 0.3.5 (PAD1): "ARBS 자동(권장)" first in the gamepad list; "Xbox virtual pad driver: installed / not installed" from
// GET /api/health/vigem (ARBS-H itself, read once when the page opens), with the official ViGEmBus release link and the
// end-of-development note when it is missing. The link is a plain link: nothing outside ARBS-H is called by the page.
import { computed, onMounted, ref } from 'vue';
import { useI18n } from 'vue-i18n';

import { apiGet } from '@/api/client';
import CardSave from '@/components/CardSave.vue';
import ReasonText from '@/components/ReasonText.vue';
import SwapText from '@/components/SwapText.vue';
import {
  VIGEMBUS_RELEASES_URL,
  clampGain,
  gamepadOptions,
  isHiddenGamepad,
  triggerOptions,
  xboxDriverState,
  type TriggerStatus,
  type XboxDriverState,
} from '@/logic/config';
import { controllerOffReason, dualSenseReason } from '@/logic/rules';
import { useSettingsStore } from '@/stores/settings';

const { t, te } = useI18n();
const settings = useSettingsStore();
const draft = computed(() => settings.draft);

const offReason = computed(() => controllerOffReason(draft.value));
const dsReason = computed(() => dualSenseReason(draft.value));
const options = computed(() => gamepadOptions(draft.value.gamepad));
const hiddenGamepad = computed(() => isHiddenGamepad(draft.value.gamepad));
const triggers = computed(() => triggerOptions(draft.value.arbs_trigger_status));
const triggerOff = computed(() => draft.value.arbs_trigger_status === 'disabled');
const triggerOld = computed(() => draft.value.arbs_trigger_status === 'enabled');

const xboxDriver = ref<XboxDriverState>('checking');
onMounted(async () => {
  try {
    xboxDriver.value = xboxDriverState(await apiGet<unknown>('/api/health/vigem'));
  } catch {
    xboxDriver.value = 'unknown';
  }
});
const xboxDriverText = computed(() =>
  xboxDriver.value === 'installed'
    ? t('controller.xbox_driver_installed')
    : xboxDriver.value === 'missing'
      ? t('controller.xbox_driver_missing')
      : xboxDriver.value === 'checking'
        ? t('controller.xbox_driver_checking')
        : t('controller.xbox_driver_unknown'),
);

/** Help under the gamepad type: one text per listed type, or the "input off" reason (same place, same height). */
const gamepadHelp = computed(() => [
  ...options.value.map((g) => ({
    key: g.value,
    text: g.hidden ? t('controller.gamepad_help_hidden') : te(`gamepad_help.${g.value}`) ? t(`gamepad_help.${g.value}`) : '',
  })),
  { key: 'off', text: t('reason.controller_off'), reason: true },
]);
const gamepadHelpNow = computed(() => (offReason.value ? 'off' : draft.value.gamepad));
/** Help under trigger status: the normal help, or the note for the old "enabled" value; the restart note always. */
const triggerHelp = computed(() => [
  { key: 'normal', text: `${t('controller.trigger_help')} ${t('controller.trigger_restart')}` },
  { key: 'enabled', text: `${t('controller.trigger_enabled_note')} ${t('controller.trigger_restart')}` },
]);

function gamepadLabel(value: string, hidden: boolean): string {
  const name = te(`gamepad.${value}`) ? t(`gamepad.${value}`) : value;
  return hidden ? `${name} ${t('controller.gamepad_hidden_mark')}` : name;
}

function setTriggerOff(event: Event): void {
  settings.set('arbs_trigger_status', (event.target as HTMLInputElement).checked ? 'disabled' : 'h2b');
}

function setGain(event: Event): void {
  settings.set('dualsense_haptics_gain', clampGain((event.target as HTMLInputElement).value));
}
</script>

<template>
  <div class="page">
    <header class="page__head">
      <h1>{{ t('nav.controller') }}</h1>
      <p class="muted">{{ t('controller.lead') }}</p>
    </header>
    <p v-if="!settings.loaded" class="muted">{{ t('common.loading') }}</p>

    <div class="grid">
      <section class="card" data-card="C">
        <h2 class="card__title">{{ t('controller.basic') }}</h2>

        <label class="switch" data-feature="H-SET-065">
          <input
            type="checkbox"
            role="switch"
            :checked="draft.controller"
            data-setting="controller"
            @change="settings.set('controller', ($event.target as HTMLInputElement).checked)"
          />
          <span>
            <strong>{{ t('controller.input') }}</strong>
            <small class="muted">{{ t('controller.input_help') }}</small>
          </span>
        </label>

        <label class="field" data-feature="H-SET-069">
          <span>{{ t('controller.gamepad') }}</span>
          <select
            class="input"
            :value="draft.gamepad"
            :disabled="!!offReason"
            :aria-describedby="hiddenGamepad && !offReason ? 'warn-gamepad help-gamepad' : 'help-gamepad'"
            data-setting="gamepad"
            @change="settings.set('gamepad', ($event.target as HTMLSelectElement).value)"
          >
            <option
              v-for="g in options"
              :key="g.value"
              :value="g.value"
              :data-hidden-value="g.hidden ? 'true' : undefined"
              :data-feature="g.value === 'usbip_ds5' ? 'H-SET-205' : undefined"
            >
              {{ gamepadLabel(g.value, g.hidden) }}
            </option>
          </select>
          <SwapText id="help-gamepad" tag="small" class="muted" data-gamepad-help :current="gamepadHelpNow" :choices="gamepadHelp" />
        </label>
        <p v-if="hiddenGamepad" id="warn-gamepad" class="banner banner--warn" role="status" data-gamepad-warning>
          {{ t('controller.gamepad_warning') }}
        </p>

        <div class="field" data-xbox-driver :data-state="xboxDriver">
          <span>
            {{ t('controller.xbox_driver') }}: <strong data-xbox-driver-state>{{ xboxDriverText }}</strong>
          </span>
          <small class="muted">{{ t('controller.xbox_driver_help') }}</small>
        </div>
        <p v-if="xboxDriver === 'missing'" class="banner banner--warn" role="status" data-xbox-driver-missing>
          {{ t('controller.xbox_driver_missing_help') }}
          <a :href="VIGEMBUS_RELEASES_URL" target="_blank" rel="noopener noreferrer" data-xbox-driver-link>{{ t('controller.xbox_driver_link') }}</a>
          <br />
          <small>{{ t('controller.xbox_driver_eol') }}</small>
        </p>

        <label class="switch" data-feature="H-SET-067">
          <input
            type="checkbox"
            role="switch"
            :checked="draft.forward_rumble"
            :disabled="!!offReason"
            :aria-describedby="offReason ? 'help-gamepad' : 'help-rumble'"
            data-setting="forward_rumble"
            @change="settings.set('forward_rumble', ($event.target as HTMLInputElement).checked)"
          />
          <span>
            <strong>{{ t('controller.rumble') }}</strong>
            <small id="help-rumble" class="muted">{{ t('controller.rumble_help') }}</small>
          </span>
        </label>
        <CardSave card="controller_basic" />
      </section>

      <section class="card" data-card="C">
        <h2 class="card__title">{{ t('controller.dualsense') }}</h2>
        <ReasonText
          id="reason-ds"
          :reason="dsReason"
          :choices="['reason.controller_off', 'reason.need_dualsense']"
          ok="controller.ds_ok"
        />

        <label class="field" data-feature="H-SET-204">
          <span>{{ t('controller.trigger') }}</span>
          <select
            class="input"
            :value="draft.arbs_trigger_status"
            :disabled="!!dsReason"
            :aria-describedby="dsReason ? 'reason-ds' : 'help-trigger'"
            data-setting="arbs_trigger_status"
            @change="settings.set('arbs_trigger_status', ($event.target as HTMLSelectElement).value as TriggerStatus)"
          >
            <option v-for="v in triggers" :key="v" :value="v">{{ t(`controller.trigger_${v}`) }}</option>
          </select>
          <SwapText
            id="help-trigger"
            tag="small"
            class="muted"
            data-trigger-help
            data-restart-hint
            :current="triggerOld ? 'enabled' : 'normal'"
            :choices="triggerHelp"
          />
        </label>

        <label class="field" data-feature="H-SET-071">
          <span>{{ t('controller.gain') }}: <strong class="num">{{ draft.dualsense_haptics_gain.toFixed(1) }}</strong></span>
          <input
            type="range"
            min="0"
            max="4"
            step="0.1"
            :value="draft.dualsense_haptics_gain"
            :disabled="!!dsReason"
            :aria-describedby="dsReason ? 'reason-ds' : 'help-gain'"
            data-setting="dualsense_haptics_gain"
            @input="setGain"
          />
          <small id="help-gain" class="muted">{{ t('controller.gain_help') }}</small>
        </label>

        <p class="muted" data-feature="H-APP-22">
          {{ t('controller.per_app') }}
          <RouterLink to="/apps">{{ t('controller.per_app_link') }}</RouterLink>
        </p>

        <details class="details" data-advanced>
          <summary>{{ t('controller.advanced') }}</summary>
          <label class="switch">
            <input
              type="checkbox"
              role="switch"
              :checked="triggerOff"
              :disabled="!!dsReason"
              :aria-describedby="dsReason ? 'reason-ds' : 'help-trigger-off'"
              data-setting="arbs_trigger_status_off"
              @change="setTriggerOff"
            />
            <span>
              <strong>{{ t('controller.trigger_off') }}</strong>
              <small id="help-trigger-off" class="muted">{{ t('controller.trigger_off_help') }}</small>
            </span>
          </label>
          <label class="switch" data-feature="H-SET-203">
            <input
              type="checkbox"
              role="switch"
              :checked="draft.arbs_enet_precise_time"
              data-setting="arbs_enet_precise_time"
              @change="settings.set('arbs_enet_precise_time', ($event.target as HTMLInputElement).checked)"
            />
            <span>
              <strong>{{ t('controller.precise') }}</strong>
              <small class="muted" data-precise-help>{{ t('controller.precise_help') }} {{ t('controller.precise_restart') }}</small>
            </span>
          </label>
        </details>
        <CardSave card="controller_dualsense" />
      </section>
    </div>
  </div>
</template>
