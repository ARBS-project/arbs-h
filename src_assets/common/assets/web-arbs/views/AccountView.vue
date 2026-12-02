<script setup lang="ts">
// ARBS-H UI1b card U "계정·화면 모양": H-NAV-08, H-V2NAV-07 (logout), H-NAV-11, H-V2NAV-05 (theme),
// H-V2MNT-07 (password), plus the new default UI choice (arbs_webui_default).
// Sign-in / first account (H-NAV-12, H-AUTH-01/02, H-V2AUTH-01/02) are in LoginOverlay.
// 0.3.2 (H032): "업데이트 확인" switch (server setting arbs_webui_update_check, H032 §4), help under the buttons, and the
// password reason line keeps its place while typing (ReasonText choices + ok text).
// 0.3.3 (H033): each settings card saves itself (#6), and the "설정 백업" card (#7, EA-H033-R-01): export the allowed
// sunshine.conf keys (+ apps only when "앱 목록 포함" is ticked) to a JSON file made in the browser; import shows every
// change first (app command lines word for word) and applies only after "적용". No request outside ARBS-H.
import { computed, ref } from 'vue';
import { useI18n } from 'vue-i18n';

import { ApiError, apiGet, apiPatch, apiPost } from '@/api/client';
import ActionRow from '@/components/ActionRow.vue';
import CardSave from '@/components/CardSave.vue';
import { appsFrom } from '@/logic/apps';
import {
  appChanges,
  appsForApply,
  BACKUP_VERSION,
  importAppPayload,
  backupFileName,
  importPatch,
  makeBackup,
  parseBackup,
  settingChanges,
  type AppChange,
  type BackupApp,
  type ParsedBackup,
  type SettingChange,
} from '@/logic/backup';
import { WEBUI_DEFAULTS, type PatchResult, type WebUiDefault } from '@/logic/config';
import { firstReason, offlineReason, passwordReason } from '@/logic/rules';
import type { ThemePreference } from '@/logic/theme';
import { useHostStore } from '@/stores/host';
import { useSettingsStore } from '@/stores/settings';
import { useUiStore } from '@/stores/ui';

const { t } = useI18n();
const host = useHostStore();
const settings = useSettingsStore();
const ui = useUiStore();
const themes: ThemePreference[] = ['light', 'dark', 'system'];
/** Every reason the password button can show (the line keeps the height of the longest one). */
const PASSWORD_REASONS = ['reason.offline', 'reason.need_username', 'reason.need_password', 'reason.password_mismatch'];

const form = ref({ currentUsername: '', currentPassword: '', newUsername: '', newPassword: '', confirmPassword: '' });
const busy = ref(false);
const reason = computed(() => firstReason(offlineReason(host.online), passwordReason(form.value)));

// ---- H033 #7 settings backup ----
const includeApps = ref(false);
const backupBusy = ref<'' | 'export' | 'read' | 'apply'>('');
const pending = ref<ParsedBackup | null>(null);
const pendingSettings = ref<SettingChange[]>([]);
const pendingApps = ref<AppChange[]>([]);
const pendingAppRecords = ref<BackupApp[]>([]);
const importError = ref('');
const fileInput = ref<HTMLInputElement | null>(null);
const productVersion = computed(() => (typeof host.metadata?.version === 'string' ? host.metadata.version : ''));
const nothingToApply = computed(() => !pendingSettings.value.length && !pendingApps.value.length);

function valueText(value: string): string {
  return value === '' ? t('backup.default_value') : value;
}

async function exportBackup(): Promise<void> {
  backupBusy.value = 'export';
  try {
    if (!productVersion.value) await host.refreshHost();
    const config = (await apiGet<Record<string, unknown>>('/api/config')) ?? {};
    const apps = includeApps.value ? appsFrom(await apiGet<unknown>('/api/apps')) : null;
    const now = new Date();
    const file = makeBackup(config, productVersion.value, apps, now);
    const blob = new Blob([`${JSON.stringify(file, null, 2)}\n`], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.href = url;
    link.download = backupFileName(now);
    document.body.appendChild(link);
    link.click();
    link.remove();
    window.setTimeout(() => URL.revokeObjectURL(url), 1000);
    ui.say(t('backup.exported', { count: Object.keys(file.settings).length }));
  } catch {
    ui.say(t('backup.export_failed'), 'error');
  } finally {
    backupBusy.value = '';
  }
}

function cancelImport(): void {
  pending.value = null;
  pendingSettings.value = [];
  pendingApps.value = [];
  pendingAppRecords.value = [];
  importError.value = '';
  if (fileInput.value) fileInput.value.value = '';
}

async function readBackupFile(event: Event): Promise<void> {
  const file = (event.target as HTMLInputElement).files?.[0];
  pending.value = null;
  pendingSettings.value = [];
  pendingApps.value = [];
  pendingAppRecords.value = [];
  importError.value = '';
  if (!file) return;
  backupBusy.value = 'read';
  try {
    const parsed = parseBackup(await file.text());
    if (!parsed.ok) {
      importError.value = `backup.error_${parsed.error}`;
      return;
    }
    const config = (await apiGet<Record<string, unknown>>('/api/config')) ?? {};
    pendingSettings.value = settingChanges(config, parsed);
    if (parsed.apps) {
      pendingApps.value = appChanges(appsFrom(await apiGet<unknown>('/api/apps')), parsed.apps);
      pendingAppRecords.value = parsed.apps;
    }
    pending.value = parsed;
  } catch {
    importError.value = 'backup.error_read';
  } finally {
    backupBusy.value = '';
  }
}

async function applyBackup(): Promise<void> {
  if (!pending.value || nothingToApply.value) return;
  backupBusy.value = 'apply';
  try {
    // EA-H033-R-03 (1): read the host's apps again right before sending, so an existing app keeps its current values
    // for every field the file does not set (merged, not reset to the server default).
    // 0.3.4 (H034 D5): read them first; no apps list, or an app shown as "update" missing -> nothing is sent at all.
    let current: Record<string, unknown>[] = [];
    if (pendingAppRecords.value.length) {
      const reread = appsForApply(await apiGet<unknown>('/api/apps'), pendingApps.value);
      if (!reread) {
        ui.say(t('backup.apps_reread_failed'), 'error');
        return;
      }
      current = reread;
    }
    const body = importPatch(pendingSettings.value);
    if (Object.keys(body).length) {
      const result = await apiPatch<PatchResult>('/api/config', body);
      if (result?.status === false) throw new Error('rejected');
    }
    for (const app of pendingAppRecords.value) {
      const saved = await apiPost<{ status?: boolean }>('/api/apps', importAppPayload(app, current));
      if (saved?.status === false) throw new Error('rejected');
    }
    ui.say(t('backup.applied'));
    cancelImport();
    await settings.load();
  } catch {
    ui.say(t('backup.apply_failed'), 'error');
  } finally {
    backupBusy.value = '';
  }
}

async function changePassword(): Promise<void> {
  if (reason.value) return;
  busy.value = true;
  try {
    const result = await apiPost<{ status?: boolean; error?: string }>('/api/password', {
      currentUsername: form.value.currentUsername,
      currentPassword: form.value.currentPassword,
      newUsername: form.value.newUsername.trim(),
      newPassword: form.value.newPassword,
      confirmNewPassword: form.value.confirmPassword,
    });
    if (result?.status === false) throw new Error('rejected');
    ui.say(t('account.password_saved'));
    form.value = { currentUsername: '', currentPassword: '', newUsername: '', newPassword: '', confirmPassword: '' };
    await host.fetchAuth();
  } catch (cause) {
    ui.say(cause instanceof ApiError && cause.status === 401 ? t('auth.wrong') : t('account.password_failed'), 'error');
  } finally {
    busy.value = false;
  }
}
</script>

<template>
  <div class="page">
    <header class="page__head">
      <h1>{{ t('nav.account') }}</h1>
      <p class="muted">{{ t('account.lead') }}</p>
    </header>

    <div class="grid">
      <section class="card" data-card="U">
        <h2 class="card__title">{{ t('account.default_ui') }}</h2>
        <p class="muted">{{ t('account.default_ui_help') }}</p>
        <fieldset class="fieldset" data-setting="arbs_webui_default">
          <legend class="sr-only">{{ t('account.default_ui') }}</legend>
          <label v-for="v in WEBUI_DEFAULTS" :key="v" class="check">
            <input
              type="radio"
              name="arbs-webui-default"
              :value="v"
              :checked="settings.draft.arbs_webui_default === v"
              @change="settings.set('arbs_webui_default', v as WebUiDefault)"
            />
            <span>{{ t(`account.default_${v}`) }}</span>
          </label>
        </fieldset>
        <small class="muted">{{ t('account.default_ui_note') }}</small>
        <CardSave card="account_default_ui" />
      </section>

      <section class="card" data-card="U" data-feature="H-NAV-11" data-feature-2="H-V2NAV-05">
        <h2 class="card__title">{{ t('theme.label') }}</h2>
        <div class="segmented" role="group" :aria-label="t('theme.label')">
          <button
            v-for="value in themes"
            :key="value"
            type="button"
            class="segmented__item"
            :aria-pressed="ui.theme === value"
            @click="ui.setTheme(value)"
          >
            {{ t(`theme.${value}`) }}
          </button>
        </div>
        <small class="muted">{{ t('theme.help') }}</small>
      </section>

      <section class="card" data-card="U" data-update-card>
        <h2 class="card__title">{{ t('account.update_check') }}</h2>
        <label class="switch">
          <input
            type="checkbox"
            role="switch"
            :checked="settings.draft.arbs_webui_update_check"
            aria-describedby="help-update-check"
            data-setting="arbs_webui_update_check"
            @change="settings.set('arbs_webui_update_check', ($event.target as HTMLInputElement).checked)"
          />
          <span>
            <strong>{{ t('account.update_check_switch') }}</strong>
            <small id="help-update-check" class="muted">{{ t('account.update_check_help') }}</small>
          </span>
        </label>
        <small class="muted" data-update-server-note>{{ t('account.update_check_server') }}</small>
        <CardSave card="account_update" />
      </section>

      <section class="card card--wide" data-card="U" data-backup-card>
        <h2 class="card__title">{{ t('backup.title') }}</h2>
        <p class="muted">{{ t('backup.lead') }}</p>
        <p class="muted" data-backup-version>{{ t('backup.version', { version: BACKUP_VERSION }) }}</p>
        <p class="muted" data-backup-excluded>{{ t('backup.excluded') }}</p>
        <label class="check">
          <input v-model="includeApps" type="checkbox" data-backup-apps />
          <span>{{ t('backup.include_apps') }}</span>
        </label>
        <small class="muted">{{ t('backup.include_apps_help') }}</small>
        <ActionRow :help="t('backup.local_only')" help-id="help-backup">
          <button
            class="button button--ghost"
            type="button"
            :disabled="!!backupBusy || !host.online"
            aria-describedby="help-backup"
            data-action="backup-export"
            @click="exportBackup()"
          >
            {{ t('backup.export') }}
          </button>
          <label class="button button--ghost" data-action="backup-import">
            {{ t('backup.import') }}
            <input
              ref="fileInput"
              class="sr-only"
              type="file"
              accept=".json,application/json"
              :disabled="!!backupBusy || !host.online"
              data-backup-file
              @change="readBackupFile"
            />
          </label>
        </ActionRow>
        <p v-if="importError" class="banner banner--error" role="alert" data-backup-error>{{ t(importError) }}</p>

        <div v-if="pending" class="stack" data-backup-preview>
          <h3 class="card__subtitle">{{ t('backup.preview_title') }}</h3>
          <p class="muted">
            {{ t('backup.preview_file', { version: pending.version, product: pending.productVersion || t('common.unknown') }) }}
          </p>
          <p v-if="nothingToApply" class="muted" data-backup-nothing>{{ t('backup.nothing') }}</p>
          <div v-if="pendingSettings.length" class="table-wrap">
            <table class="table" data-backup-settings>
              <thead>
                <tr>
                  <th scope="col">{{ t('backup.col_key') }}</th>
                  <th scope="col">{{ t('backup.col_before') }}</th>
                  <th scope="col">{{ t('backup.col_after') }}</th>
                </tr>
              </thead>
              <tbody>
                <tr v-for="c in pendingSettings" :key="c.key" :data-backup-key="c.key">
                  <th scope="row"><code>{{ c.key }}</code></th>
                  <td>{{ valueText(c.before) }}</td>
                  <td>{{ valueText(c.after) }}</td>
                </tr>
              </tbody>
            </table>
          </div>
          <template v-if="pendingApps.length">
            <p class="banner banner--warn" data-backup-apps-warning>{{ t('backup.apps_warning') }}</p>
            <ul class="list" data-backup-app-list>
              <li v-for="(a, i) in pendingApps" :key="i" class="stack" :data-backup-app="a.action">
                <strong>
                  {{ a.name || t('common.unknown') }} · {{ t(`backup.app_${a.action}`) }}<template v-if="a.elevated"> · {{ t('backup.app_elevated') }}</template>
                </strong>
                <p v-if="!a.fields.some((f) => f.command)" class="muted">{{ t('backup.app_no_command') }}</p>
                <!-- H033 F1: every field that will be sent, word for word; commands marked. -->
                <dl class="backup__fields" data-backup-fields>
                  <template v-for="f in a.fields" :key="f.key">
                    <dt :data-backup-field="f.key">
                      <code class="backup__cmd">{{ f.key }}</code><template v-if="f.command"> · {{ t('backup.field_command') }}</template>
                    </dt>
                    <dd><code class="backup__cmd" :data-backup-cmd="f.command ? '' : undefined" :data-backup-value="f.key">{{ f.text }}</code></dd>
                  </template>
                </dl>
                <p v-if="a.kept.length" class="muted" data-backup-kept>{{ t('backup.app_kept_fields', { fields: a.kept.join(', ') }) }}</p>
              </li>
            </ul>
            <small class="muted">{{ t('backup.apps_kept') }}</small>
          </template>
          <p v-if="pending.ignored.length" class="muted" data-backup-ignored>{{ t('backup.ignored', { keys: pending.ignored.join(', ') }) }}</p>
          <p v-if="pending.ignoredAppFields.length" class="muted" data-backup-ignored-app>
            {{ t('backup.ignored_app', { fields: pending.ignoredAppFields.join(', ') }) }}
          </p>
          <div class="row">
            <button
              class="button button--primary"
              type="button"
              :disabled="!!backupBusy || nothingToApply || !host.online"
              data-action="backup-apply"
              @click="applyBackup()"
            >
              {{ t('backup.apply') }}
            </button>
            <button class="button button--ghost" type="button" :disabled="backupBusy === 'apply'" data-action="backup-cancel" @click="cancelImport()">
              {{ t('backup.cancel') }}
            </button>
          </div>
        </div>
      </section>

      <section class="card" data-card="U" data-feature="H-NAV-08" data-feature-2="H-V2NAV-07">
        <h2 class="card__title">{{ t('account.session') }}</h2>
        <div class="card__foot">
          <ActionRow :help="t('account.logout_help')" help-id="help-logout">
            <button class="button button--ghost" type="button" aria-describedby="help-logout" data-action="logout" @click="host.logout()">
              {{ t('account.logout') }}
            </button>
          </ActionRow>
        </div>
      </section>

      <section class="card" data-card="U" data-feature="H-V2MNT-07">
        <h2 class="card__title">{{ t('account.password') }}</h2>
        <label class="field">
          <span>{{ t('account.current_username') }}</span>
          <input v-model="form.currentUsername" class="input" autocomplete="username" />
        </label>
        <label class="field">
          <span>{{ t('account.current_password') }}</span>
          <input v-model="form.currentPassword" class="input" type="password" autocomplete="current-password" />
        </label>
        <label class="field">
          <span>{{ t('account.new_username') }}</span>
          <input v-model="form.newUsername" class="input" autocomplete="username" />
        </label>
        <label class="field">
          <span>{{ t('account.new_password') }}</span>
          <input v-model="form.newPassword" class="input" type="password" autocomplete="new-password" />
        </label>
        <label class="field">
          <span>{{ t('account.confirm_password') }}</span>
          <input v-model="form.confirmPassword" class="input" type="password" autocomplete="new-password" />
        </label>
        <div class="card__foot">
          <ActionRow reason-id="reason-password" :reason="reason" :reason-choices="PASSWORD_REASONS" reason-ok="account.password_ok">
            <button
              class="button button--primary"
              type="button"
              :disabled="busy || !!reason"
              :aria-disabled="!!reason"
              aria-describedby="reason-password"
              data-action="password"
              @click="changePassword()"
            >
              {{ t('account.change_password') }}
            </button>
          </ActionRow>
        </div>
      </section>
    </div>
  </div>
</template>
