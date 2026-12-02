#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace VDISPLAY::policy {
  inline constexpr std::string_view ensure_display_stable_id = "sunshine-ensure";
  inline constexpr auto hdr_activation_timeout = std::chrono::seconds {3};
  inline constexpr auto enumeration_timeout = std::chrono::seconds {2};
  inline constexpr auto activation_grace = std::chrono::milliseconds {500};
  inline constexpr auto readiness_poll_interval = std::chrono::milliseconds {50};

  constexpr bool should_ensure_probe_display(const bool session_uses_virtual_display) noexcept {
    return !session_uses_virtual_display;
  }

  // Encoder discovery never owns a monitor. It uses an existing physical
  // output or waits until a requesting client creates its own display.
  constexpr bool should_create_host_probe_display() noexcept {
    return false;
  }

  constexpr bool should_prepare_display_for_new_session(const bool no_active_sessions) noexcept {
    return no_active_sessions;
  }

  constexpr bool should_rearm_retained_game_output_recovery(
    const bool no_active_sessions,
    const bool retained_output_ready,
    const bool secondary_game_client,
    const bool active_app,
    const std::uint64_t normal_identity_token,
    const std::string_view normal_identity_owner
  ) noexcept {
    return no_active_sessions &&
           retained_output_ready &&
           !secondary_game_client &&
           active_app &&
           normal_identity_token != 0 &&
           !normal_identity_owner.empty();
  }

  // A paused stream cancels crash recovery while no capture owns the display.
  // Retained-display Resume stages a fresh worker with its session snapshot,
  // then publishes it only after RTSP accepts the pending capture owner. This
  // keeps failed Resume requests idle and closes the cancel/rearm handoff race.
  enum class retained_resume_reuse_path_e : std::uint8_t {
    prepared_existing_display,
    capture_ready_output,
  };

  class retained_resume_recovery_rearm_t {
  public:
    retained_resume_recovery_rearm_t() = default;
    retained_resume_recovery_rearm_t(const retained_resume_recovery_rearm_t &) = delete;
    retained_resume_recovery_rearm_t &operator=(const retained_resume_recovery_rearm_t &) = delete;
    retained_resume_recovery_rearm_t(retained_resume_recovery_rearm_t &&) = default;
    retained_resume_recovery_rearm_t &operator=(retained_resume_recovery_rearm_t &&) = default;

    void stage(const retained_resume_reuse_path_e path, std::function<void()> action) {
      path_ = path;
      action_ = std::move(action);
    }

    [[nodiscard]] bool pending() const noexcept {
      return static_cast<bool>(action_);
    }

    [[nodiscard]] std::optional<retained_resume_reuse_path_e> path() const noexcept {
      return path_;
    }

    template <typename Admission>
    bool admit_and_commit(Admission &&admission) {
      if (!std::invoke(std::forward<Admission>(admission))) {
        action_ = {};
        path_.reset();
        return false;
      }
      auto action = std::move(action_);
      action_ = {};
      path_.reset();
      if (action) {
        action();
      }
      return true;
    }

  private:
    std::optional<retained_resume_reuse_path_e> path_;
    std::function<void()> action_;
  };

  // Composed multi-client topologies own each stable VDD independently. A
  // peer-preserving create may neither remove other identities up front nor
  // restart the shared adapter after failure, because both actions tear down
  // displays that are still owned by other clients.
  constexpr bool should_teardown_conflicting_virtual_displays(const bool preserve_peer_displays) noexcept {
    return !preserve_peer_displays;
  }

  constexpr bool may_restart_adapter_after_create_failure(const bool preserve_peer_displays) noexcept {
    return !preserve_peer_displays;
  }

  // The temporary output created by ensure_display() is probe-scoped. Once a
  // caller reaches any terminal probe path, it must release that output rather
  // than cache it for an unrelated stream or later retry.
  constexpr bool should_cleanup_temporary_probe(const bool tracks_temporary_for_probe) noexcept {
    return tracks_temporary_for_probe;
  }

  enum class probe_display_release_action : std::uint8_t {
    ignored,
    retained_for_other_probe,
    remove,
  };

  // Tracks in-process users of the deterministic encoder-probe display. The
  // display may be shared by overlapping startup/discovery probes, but only
  // the final user is allowed to remove it. Generations fence a late cleanup
  // from a later display that happens to reuse the same stable GUID.
  class probe_display_lifetime_t {
  public:
    [[nodiscard]] std::optional<std::uint64_t> begin_lifetime() noexcept {
      if (retained_) {
        return std::nullopt;
      }
      ++generation_;
      if (generation_ == 0) {
        ++generation_;
      }
      retained_ = true;
      removal_in_progress_ = false;
      active_probes_ = 1;
      return generation_;
    }

    [[nodiscard]] std::optional<std::uint64_t> acquire() noexcept {
      if (!retained_ || removal_in_progress_) {
        return std::nullopt;
      }
      ++active_probes_;
      return generation_;
    }

    [[nodiscard]] probe_display_release_action release(const std::uint64_t generation) noexcept {
      if (!retained_ || removal_in_progress_ || generation == 0 ||
          generation != generation_ || active_probes_ == 0) {
        return probe_display_release_action::ignored;
      }
      --active_probes_;
      if (active_probes_ != 0) {
        return probe_display_release_action::retained_for_other_probe;
      }
      removal_in_progress_ = true;
      return probe_display_release_action::remove;
    }

    [[nodiscard]] std::optional<std::uint64_t> begin_idle_removal() noexcept {
      if (!retained_ || removal_in_progress_ || active_probes_ != 0) {
        return std::nullopt;
      }
      removal_in_progress_ = true;
      return generation_;
    }

    void complete_removal(const std::uint64_t generation, const bool succeeded) noexcept {
      if (!retained_ || !removal_in_progress_ || generation == 0 || generation != generation_) {
        return;
      }
      removal_in_progress_ = false;
      if (succeeded) {
        retained_ = false;
        active_probes_ = 0;
      }
    }

    [[nodiscard]] bool retained() const noexcept {
      return retained_;
    }

    [[nodiscard]] bool removal_in_progress() const noexcept {
      return removal_in_progress_;
    }

    [[nodiscard]] std::size_t active_probes() const noexcept {
      return active_probes_;
    }

  private:
    std::uint64_t generation_ = 0;
    std::size_t active_probes_ = 0;
    bool retained_ = false;
    bool removal_in_progress_ = false;
  };

  constexpr bool allow_generic_resume_fallback() noexcept {
    return false;
  }

  constexpr char ascii_lower(const char value) noexcept {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
  }

  constexpr bool equals_ascii_ci(const std::string_view lhs, const std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
      return false;
    }
    for (std::size_t index = 0; index < lhs.size(); ++index) {
      if (ascii_lower(lhs[index]) != ascii_lower(rhs[index])) {
        return false;
      }
    }
    return true;
  }

  constexpr bool is_virtual_display_selection(
    const std::string_view value,
    const bool accept_sudovda_alias
  ) noexcept {
    return equals_ascii_ci(value, "sunshine:virtual_display") ||
           (accept_sudovda_alias && equals_ascii_ci(value, "sunshine:sudovda_virtual_display"));
  }

  constexpr bool adapter_preference_allows_creation(const bool preference_applied) noexcept {
    return preference_applied;
  }

  constexpr bool passive_install_status(const bool device_present) noexcept {
    return device_present;
  }

  struct display_config_target_key {
    std::uint32_t adapter_low_part {};
    std::int32_t adapter_high_part {};
    std::uint32_t target_id {};

    friend constexpr bool operator==(
      const display_config_target_key &lhs,
      const display_config_target_key &rhs
    ) noexcept = default;
  };

  struct display_config_source_key {
    std::uint32_t adapter_low_part {};
    std::int32_t adapter_high_part {};
    std::uint32_t source_id {};

    friend constexpr bool operator==(
      const display_config_source_key &lhs,
      const display_config_source_key &rhs
    ) noexcept = default;
  };

  struct display_config_path_state {
    display_config_target_key target {};
    bool active = false;
    bool available = false;
    display_config_source_key source {};
  };

  // QDC_ALL_PATHS enumerates the full source x target cross-product of every
  // adapter, including inactive and persisted CCD entries, so several hundred
  // paths is ordinary rather than suspicious: an IddCx virtual adapter alone
  // contributes one path per (source, target) pair. These bounds exist only to
  // refuse an absurd allocation; they are not a validity check on the topology.
  inline constexpr std::uint32_t max_display_config_paths = 8192;
  inline constexpr std::uint32_t max_display_config_modes = 32768;

  constexpr bool display_config_buffer_sizes_are_sane(
    const std::uint32_t path_count,
    const std::uint32_t mode_count
  ) noexcept {
    return path_count <= max_display_config_paths && mode_count <= max_display_config_modes;
  }

  enum class exact_target_activation_action : std::uint8_t {
    retry,
    already_active,
    activate,
  };

  struct exact_target_activation_plan {
    exact_target_activation_action action {exact_target_activation_action::retry};
    std::size_t path_index = 0;
  };

  constexpr exact_target_activation_plan plan_exact_target_activation(
    const std::span<const display_config_path_state> paths,
    const display_config_target_key requested_target
  ) noexcept {
    for (std::size_t index = 0; index < paths.size(); ++index) {
      if (paths[index].target == requested_target && paths[index].active) {
        return {exact_target_activation_action::already_active, index};
      }
    }
    // QDC_ALL_PATHS pairs the requested target with every source on its adapter,
    // so there are usually many candidates. Prefer one whose (adapter, source)
    // pair no retained active path already occupies: a supplied configuration
    // that places a single source in two clone groups is rejected outright.
    std::optional<std::size_t> first_available;
    for (std::size_t index = 0; index < paths.size(); ++index) {
      if (paths[index].target != requested_target || !paths[index].available) {
        continue;
      }
      if (!first_available) {
        first_available = index;
      }
      bool source_in_use = false;
      for (std::size_t other = 0; other < paths.size(); ++other) {
        if (paths[other].active &&
            !(paths[other].target == requested_target) &&
            paths[other].source == paths[index].source) {
          source_in_use = true;
          break;
        }
      }
      if (!source_in_use) {
        return {exact_target_activation_action::activate, index};
      }
    }
    if (first_available) {
      // Every candidate source is spoken for. Ask anyway rather than giving up;
      // the caller treats activation as best-effort.
      return {exact_target_activation_action::activate, *first_available};
    }
    return {};
  }

  constexpr bool path_active_after_exact_target_activation(
    const display_config_path_state path,
    const display_config_target_key requested_target
  ) noexcept {
    return path.active || path.target == requested_target;
  }

  // DISPLAYCONFIG_PATH_CLONE_GROUP_INVALID: QueryDisplayConfig stamps it on
  // every path it returns, so the retained paths in a supplied configuration
  // always carry it. SetDisplayConfig with SDC_VIRTUAL_MODE_AWARE rejects a
  // configuration that mixes valid clone group ids with the sentinel as
  // ERROR_INVALID_PARAMETER, and the activation path extends the desktop
  // rather than joining a clone group, so the sentinel is the only id it can
  // ever legally carry.
  inline constexpr std::uint32_t display_config_clone_group_invalid = 0xffffu;

  constexpr std::uint32_t exact_target_activation_clone_group_id() noexcept {
    return display_config_clone_group_invalid;
  }

  constexpr bool should_release_retained_probe_display(const bool ensure_display_client) noexcept {
    return !ensure_display_client;
  }

  // A retained target remains owned after the driver accepts it, even when
  // Windows has not published a monitor/tracker entry yet. Sunshine supplies
  // a lease here; SudoVDA supplies accepted render-adapter provenance.
  constexpr bool retained_target_is_owned(
    const bool tracked_by_windows,
    const bool driver_owned
  ) noexcept {
    return tracked_by_windows || driver_owned;
  }

  enum class reclaimed_display_action : std::uint8_t {
    reuse,
    recreate,
  };

  struct reclaimed_display_plan {
    reclaimed_display_action action {reclaimed_display_action::recreate};
    bool preserve_device_identity = false;
    bool activation_apply_required = true;
  };

  constexpr bool refresh_matches(
    const std::uint32_t advertised_millihz,
    const std::uint32_t requested_millihz
  ) noexcept {
    return advertised_millihz >= requested_millihz ?
             advertised_millihz - requested_millihz <= 1u :
             requested_millihz - advertised_millihz <= 1u;
  }

  constexpr bool refresh_is_advertised(
    const std::span<const std::uint32_t> advertised_refreshes_millihz,
    const std::uint32_t requested_millihz
  ) noexcept {
    if (requested_millihz == 0) {
      return false;
    }
    for (const auto advertised : advertised_refreshes_millihz) {
      if (refresh_matches(advertised, requested_millihz)) {
        return true;
      }
    }
    return false;
  }

  // Replacing an active display still requires a fresh descriptor. A retained
  // inactive display can instead be reactivated in place when its descriptor
  // already advertises the requested mode, avoiding a same-connector PnP
  // depart/arrive cycle after REVERT. Adapter provenance always wins.
  constexpr reclaimed_display_plan reclaimed_display_plan_for_session(
    const bool replace_existing,
    const bool inactive,
    const bool requested_mode_available,
    const bool render_adapter_provenance_matches
  ) noexcept {
    const bool can_resurrect =
      replace_existing && inactive && requested_mode_available;
    const auto action =
      ((replace_existing && !can_resurrect) ||
       !render_adapter_provenance_matches) ?
        reclaimed_display_action::recreate :
        reclaimed_display_action::reuse;
    return {
      .action = action,
      .preserve_device_identity = action == reclaimed_display_action::reuse,
      // A retained inactive target is intentionally not activated by the
      // driver operation. The session helper must apply its topology/mode.
      .activation_apply_required = inactive && action == reclaimed_display_action::reuse,
    };
  }

  constexpr bool accept_enumerated_target(
    const std::chrono::steady_clock::duration elapsed_since_enumeration
  ) noexcept {
    return elapsed_since_enumeration >= activation_grace;
  }

  // The stable EDID product/serial is the authoritative per-client identity
  // (the reuse path already trusts it for resurrection), so the readiness wait
  // must treat a matching candidate as an exact target even when the OS never
  // produced a name or path hint. A wedged identity enumerates nameless and
  // inactive; adopting it here is what lets the display helper attempt an
  // explicit activation instead of the host timing out into teardown.
  constexpr bool readiness_candidate_is_exact_target(
    const bool strong_identity_match,
    const bool stable_edid_match
  ) noexcept {
    return strong_identity_match || stable_edid_match;
  }

  // Without any identity, selection defers until the complete enumeration
  // proves there is exactly one virtual resolution match.
  constexpr bool defer_unidentified_readiness_candidate(
    const bool exact_target,
    const bool has_dynamic_hints
  ) noexcept {
    return !exact_target && !has_dynamic_hints;
  }

  struct advanced_color_state_t {
    bool supported = false;
    bool hdr_supported = false;
    bool hdr_enabled = false;
    bool limited_by_policy = false;
    std::uint32_t bits_per_color_channel = 0;
  };

  constexpr bool hdr_target_ready(const advanced_color_state_t &state) noexcept {
    return state.supported &&
           state.hdr_supported &&
           state.hdr_enabled &&
           !state.limited_by_policy &&
           state.bits_per_color_channel >= 10;
  }

  constexpr bool should_reset_hdr_state_for_stream(
    const std::optional<bool> hdr_requested,
    const bool hdr_enabled
  ) noexcept {
    return hdr_requested == false && hdr_enabled;
  }

  enum class hdr_activation_failure_action : std::uint8_t {
    none,
    continue_sdr,
    defer_to_display_helper,
  };

  constexpr hdr_activation_failure_action hdr_failure_action(
    const bool hdr_requested,
    const bool hdr_enabled,
    const bool confirmed_active
  ) noexcept {
    if (!hdr_requested || hdr_enabled) {
      return hdr_activation_failure_action::none;
    }
    return confirmed_active ?
             hdr_activation_failure_action::continue_sdr :
             hdr_activation_failure_action::defer_to_display_helper;
  }

  enum class identity_match_kind : std::uint8_t {
    stable_edid,
    exact_output,
    exact_client_name,
    generic_active,
    generic_inactive,
  };

  inline constexpr std::array identity_resolution_order {
    identity_match_kind::stable_edid,
    identity_match_kind::exact_output,
    identity_match_kind::exact_client_name,
    identity_match_kind::generic_active,
    identity_match_kind::generic_inactive,
  };

  enum class driver_status_class : std::uint8_t {
    ok,
    failed,
    version_incompatible,
  };

  constexpr driver_status_class classify_protocol_query(
    const bool query_succeeded,
    const bool protocol_incompatible
  ) noexcept {
    if (query_succeeded) {
      return driver_status_class::ok;
    }
    return protocol_incompatible ?
             driver_status_class::version_incompatible :
             driver_status_class::failed;
  }

  constexpr std::uint64_t normalize_opaque_lease_id(
    const std::uint64_t generated,
    const std::uint64_t minimum
  ) noexcept {
    return generated < minimum ? generated | minimum : generated;
  }

  constexpr bool should_reopen_control_transport(
    const bool transport_valid,
    const bool transport_responsive
  ) noexcept {
    return !transport_valid || !transport_responsive;
  }
  // ---------------------------------------------------------------------------------------------------------------
  // ARBS-H 0.3.4 (H034 D1, docs/analysis/H034.md 3-4): reopening the SudoVDA driver handle re-arms the watchdog.
  // Closing the handle (closeVDisplayDevice) stops the single process-wide ping thread. The create retry and the
  // remove "handle became invalid" paths used to reopen without starting it again, so every display made after the
  // first retry lost its ping and the driver removed it 2-3 s later. Every reopen now goes through the same steps as
  // the recovery path: open -> restart ping with the saved watchdog callback -> feeding on again.
  enum class driver_reopen_path_e : std::uint8_t {
    create_retry,  ///< create_virtual_display_with_stop: a creation attempt failed or the display vanished
    remove_invalid_handle,  ///< remove_virtual_display_impl: the driver reported ERROR_INVALID_HANDLE
    recovery,  ///< attempt_virtual_display_recovery: reopen a stale handle (an open healthy handle is kept)
  };

  struct driver_reopen_plan_t {
    bool close_first = false;  ///< close the current handle (stops the ping thread)
    bool ensure_ready_first = false;  ///< ensure_driver_is_ready before opening
    bool abortable = false;  ///< the caller's abort predicate is checked between the steps
    bool always_feed_after = false;  ///< feeding on after the reopen (otherwise: as it was before the close)
  };

  constexpr driver_reopen_plan_t driver_reopen_plan(const driver_reopen_path_e path) noexcept {
    switch (path) {
      case driver_reopen_path_e::create_retry:
        return {.close_first = true, .ensure_ready_first = true, .abortable = false, .always_feed_after = false};
      case driver_reopen_path_e::remove_invalid_handle:
        return {.close_first = true, .ensure_ready_first = false, .abortable = false, .always_feed_after = false};
      case driver_reopen_path_e::recovery:
        break;
    }
    return {.close_first = false, .ensure_ready_first = true, .abortable = true, .always_feed_after = true};
  }

  /// The driver operations of one reopen (the production ones in virtual_display_sudovda.cpp, fakes in the tests).
  struct driver_reopen_ops_t {
    std::function<bool()> feeding_enabled;  ///< watchdog feeding requested right now
    std::function<void()> close;
    std::function<bool()> ensure_ready;
    std::function<bool()> open;  ///< true = DRIVER_STATUS::OK
    std::function<bool()> aborted;  ///< empty = never (used only by abortable plans)
    std::function<bool()> has_watchdog_callback;  ///< a callback was saved by the first startPingThread
    std::function<bool()> start_ping;  ///< stops the old ping thread, duplicates the new handle, starts a new one
    std::function<void()> enable_feeding;
  };

  enum class driver_reopen_result_e : std::uint8_t {
    aborted,
    driver_not_ready,
    open_failed,
    ping_restarted,
    ping_restart_failed,  ///< handle open, ping could not start (logged; the caller continues like recovery does)
    no_watchdog_callback,  ///< handle open, the driver was never armed (no startPingThread yet): nothing to restart
  };

  constexpr bool driver_reopened(const driver_reopen_result_e result) noexcept {
    return result == driver_reopen_result_e::ping_restarted ||
           result == driver_reopen_result_e::ping_restart_failed ||
           result == driver_reopen_result_e::no_watchdog_callback;
  }

  inline driver_reopen_result_e reopen_driver_and_rearm_watchdog(
    const driver_reopen_plan_t &plan,
    const driver_reopen_ops_t &ops
  ) {
    const auto aborted = [&]() {
      return plan.abortable && ops.aborted && ops.aborted();
    };
    const bool was_feeding = ops.feeding_enabled && ops.feeding_enabled();
    if (plan.close_first && ops.close) {
      ops.close();
    }
    if (plan.ensure_ready_first && ops.ensure_ready && !ops.ensure_ready()) {
      return driver_reopen_result_e::driver_not_ready;
    }
    if (aborted()) {
      return driver_reopen_result_e::aborted;
    }
    if (!ops.open || !ops.open()) {
      return driver_reopen_result_e::open_failed;
    }
    if (aborted()) {
      return driver_reopen_result_e::aborted;
    }
    auto result = driver_reopen_result_e::no_watchdog_callback;
    if (ops.has_watchdog_callback && ops.has_watchdog_callback()) {
      result = ops.start_ping && ops.start_ping() ? driver_reopen_result_e::ping_restarted : driver_reopen_result_e::ping_restart_failed;
    }
    if (aborted()) {
      return driver_reopen_result_e::aborted;
    }
    if ((plan.always_feed_after || was_feeding) && ops.enable_feeding) {
      ops.enable_feeding();
    }
    return result;
  }

  // ---------------------------------------------------------------------------------------------------------------
  // ARBS-H 0.3.4 (H034 D2): the identity of a SudoVDA display is the device bound to the AddVirtualDisplay output
  // (adapter LUID + target id -> monitor device path, or the GDI name when Windows has no path yet), or the exact
  // device id remembered for the client GUID on reuse. The current mode is NOT part of the identity: Windows keeps
  // the last mode per monitor (EDID), so a client that first came at 1280x720 shows up at 1280x720 when it later asks
  // for 1920x1080. The mode is returned so the display helper APPLY (which carries the requested resolution and
  // refresh) can change it. Protection kept: virtual devices only (G1), one bound device or failure (G2).
  struct identity_candidate_t {
    bool is_virtual = false;  ///< G1: the SudoVDA EDID / path check of the backend
    std::string device_id;
    std::string monitor_device_path;
    std::string display_name;  ///< normalized GDI name; empty while the target is not active
    bool has_mode = false;  ///< Windows reported the current mode (the target is active)
    std::uint32_t width = 0;
    std::uint32_t height = 0;
  };

  enum class identity_selection_e : std::uint8_t {
    not_found,  ///< no bound device yet (keep waiting)
    inactive,  ///< the bound device exists but is not active / has no GDI name yet (keep waiting)
    found,
    ambiguous,  ///< two different devices are bound to the same output: fail closed
  };

  struct identity_selection_t {
    identity_selection_e outcome = identity_selection_e::not_found;
    std::size_t index = 0;  ///< into the candidates, valid for found / inactive
    std::uint32_t current_width = 0;
    std::uint32_t current_height = 0;

    /// True when the found device is not in the requested mode yet (the APPLY changes it).
    constexpr bool mode_apply_needed(const std::uint32_t requested_width, const std::uint32_t requested_height) const noexcept {
      return outcome == identity_selection_e::found &&
             (current_width != requested_width || current_height != requested_height);
    }
  };

  namespace detail {
    inline identity_selection_t finish_identity_selection(
      const std::span<const identity_candidate_t> candidates,
      const std::optional<std::size_t> match
    ) {
      identity_selection_t selection;
      if (!match) {
        return selection;
      }
      const auto &device = candidates[*match];
      selection.index = *match;
      if (!device.has_mode || device.display_name.empty()) {
        selection.outcome = identity_selection_e::inactive;
        return selection;
      }
      selection.outcome = identity_selection_e::found;
      selection.current_width = device.width;
      selection.current_height = device.height;
      return selection;
    }
  }  // namespace detail

  /// New display: the device bound to the AddVirtualDisplay output. `gdi_names` are normalized and used only when
  /// Windows has no monitor path for the output yet.
  inline identity_selection_t select_output_bound_identity(
    const std::span<const identity_candidate_t> candidates,
    const std::optional<std::string_view> monitor_path,
    const std::span<const std::string> gdi_names
  ) {
    std::optional<std::size_t> match;
    for (std::size_t index = 0; index < candidates.size(); ++index) {
      const auto &device = candidates[index];
      if (!device.is_virtual || device.device_id.empty()) {
        continue;
      }
      const bool monitor_path_matches =
        monitor_path && !monitor_path->empty() && !device.monitor_device_path.empty() &&
        equals_ascii_ci(device.monitor_device_path, *monitor_path);
      bool gdi_name_matches = false;
      if (!monitor_path && !device.display_name.empty()) {
        for (const auto &name : gdi_names) {
          if (name == device.display_name) {
            gdi_name_matches = true;
            break;
          }
        }
      }
      if (!monitor_path_matches && !gdi_name_matches) {
        continue;
      }
      if (match && !equals_ascii_ci(candidates[*match].device_id, device.device_id)) {
        return {.outcome = identity_selection_e::ambiguous};
      }
      match = index;
    }
    return detail::finish_identity_selection(candidates, match);
  }

  /// Reuse: the exact device id remembered for this client GUID. Two devices with that id = ambiguous.
  inline identity_selection_t select_exact_device_identity(
    const std::span<const identity_candidate_t> candidates,
    const std::string_view expected_device_id
  ) {
    if (expected_device_id.empty()) {
      return {};
    }
    std::optional<std::size_t> match;
    for (std::size_t index = 0; index < candidates.size(); ++index) {
      const auto &device = candidates[index];
      if (!device.is_virtual || device.device_id.empty() || !equals_ascii_ci(device.device_id, expected_device_id)) {
        continue;
      }
      if (match) {
        return {.outcome = identity_selection_e::ambiguous};
      }
      match = index;
    }
    return detail::finish_identity_selection(candidates, match);
  }

  /// G5: a display this call created whose identity could not be proven is removed again (only that GUID).
  constexpr bool rollback_created_display_after_identity_wait(const bool identity_found) noexcept {
    return !identity_found;
  }

  // ---------------------------------------------------------------------------------------------------------------
  // ARBS-H 0.3.4 (H034 D3): after the session APPLY, compare the mode of the virtual target with the request.
  // Diagnostics only: a difference is logged and shown in the last connection attempt. Nothing is removed, retried
  // or redirected to a physical display (S2), and a target that is not a virtual display is reported, never used (S1).
  using display_mode_size_t = std::pair<std::uint32_t, std::uint32_t>;

  struct applied_mode_input_t {
    bool virtual_display_request = false;  ///< the APPLY targeted the session's virtual display
    std::string_view target_device_id;
    std::optional<bool> target_is_virtual;  ///< nullopt = could not tell
    std::optional<display_mode_size_t> requested;  ///< nullopt = resolution change disabled
    std::optional<display_mode_size_t> actual;  ///< nullopt = target not found / no mode
  };

  enum class applied_mode_check_e : std::uint8_t {
    not_checked,  ///< not a virtual display APPLY, no target, or no requested resolution
    target_not_virtual,  ///< S1: the target is not a virtual display (report only)
    target_missing,  ///< the target is gone or has no mode right now
    matches,
    differs,
  };

  constexpr applied_mode_check_e check_applied_virtual_mode(const applied_mode_input_t &input) noexcept {
    if (!input.virtual_display_request || input.target_device_id.empty() || !input.requested) {
      return applied_mode_check_e::not_checked;
    }
    if (input.target_is_virtual && !*input.target_is_virtual) {
      return applied_mode_check_e::target_not_virtual;
    }
    if (!input.actual) {
      return applied_mode_check_e::target_missing;
    }
    return *input.actual == *input.requested ? applied_mode_check_e::matches : applied_mode_check_e::differs;
  }

  /// What the host does with the result: log and diagnostics only (no remove, no retry, no physical fallback).
  struct applied_mode_reaction_t {
    bool log_warning = false;
    bool mark_attempt_mode_differs = false;
    bool remove_display = false;
    bool retry_creation = false;
    bool fall_back_to_physical = false;
  };

  constexpr applied_mode_reaction_t applied_mode_reaction(const applied_mode_check_e check) noexcept {
    switch (check) {
      case applied_mode_check_e::differs:
        return {.log_warning = true, .mark_attempt_mode_differs = true};
      case applied_mode_check_e::target_not_virtual:
      case applied_mode_check_e::target_missing:
        return {.log_warning = true};
      case applied_mode_check_e::not_checked:
      case applied_mode_check_e::matches:
        break;
    }
    return {};
  }
}  // namespace VDISPLAY::policy
