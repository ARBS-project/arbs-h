/**
 * @file tests/unit/test_virtual_display_identity_policy.cpp
 * @brief ARBS-H 0.3.4 (H034, docs/analysis/H034.md 8): SudoVDA identity, mode check and driver reopen order.
 *
 * D2  identity = device bound to the AddVirtualDisplay output (or the remembered device id), mode not required.
 * D3  after APPLY: diagnostics only (no remove, no retry, no physical fallback).
 * D1  every reopen of the driver handle restarts the watchdog ping (create retry, remove, recovery).
 * G5  a created display without a proven identity is removed again (that GUID only).
 */
#include <src/platform/windows/virtual_display_policy.h>

#include <algorithm>
#include <atomic>
#include <gtest/gtest.h>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace policy = VDISPLAY::policy;

namespace {
  // Odin's SudoVDA monitor: Windows remembered 1280x720 for it (EA-H033-N-01, H034 N-01 4).
  constexpr const char *kOdinPath = R"(\\?\DISPLAY#SMKD1CE#5&ODIN&0&UID262#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7})";
  constexpr const char *kJlPath = R"(\\?\DISPLAY#SMKD1CE#5&JL&0&UID263#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7})";
  constexpr const char *kPhysicalPath = R"(\\?\DISPLAY#GSM5B7F#5&LG&0&UID4352#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7})";

  policy::identity_candidate_t odin_at_720p() {
    return {
      .is_virtual = true,
      .device_id = "{odin-device}",
      .monitor_device_path = kOdinPath,
      .display_name = R"(\\.\DISPLAY10)",
      .has_mode = true,
      .width = 1280,
      .height = 720,
    };
  }

  policy::identity_candidate_t jl_at_1080p() {
    return {
      .is_virtual = true,
      .device_id = "{jl-device}",
      .monitor_device_path = kJlPath,
      .display_name = R"(\\.\DISPLAY11)",
      .has_mode = true,
      .width = 1920,
      .height = 1080,
    };
  }

  policy::identity_candidate_t physical_monitor(const std::string &path) {
    return {
      .is_virtual = false,
      .device_id = "{lg-physical}",
      .monitor_device_path = path,
      .display_name = R"(\\.\DISPLAY1)",
      .has_mode = true,
      .width = 3840,
      .height = 2160,
    };
  }

  const std::vector<std::string> kNoGdiNames;
}  // namespace

// ---------------------------------------------------------------- D2 identity

TEST(H034Identity, SameDeviceRememberedAtAnotherModeIsFoundAndNeedsTheModeApplied) {
  // 1080p request, Windows still shows the Odin monitor at 1280x720: before 0.3.4 this timed out (2 s) and retried.
  const std::vector candidates {odin_at_720p()};
  const auto selection = policy::select_output_bound_identity(candidates, std::string_view {kOdinPath}, kNoGdiNames);
  ASSERT_EQ(selection.outcome, policy::identity_selection_e::found);
  EXPECT_EQ(selection.index, 0u);
  EXPECT_EQ(selection.current_width, 1280u);
  EXPECT_EQ(selection.current_height, 720u);
  EXPECT_TRUE(selection.mode_apply_needed(1920, 1080));
  EXPECT_FALSE(selection.mode_apply_needed(1280, 720));

  // Reuse path (device id remembered for the client GUID), also at the remembered mode.
  const auto reuse = policy::select_exact_device_identity(candidates, "{ODIN-DEVICE}");
  ASSERT_EQ(reuse.outcome, policy::identity_selection_e::found);
  EXPECT_TRUE(reuse.mode_apply_needed(1920, 1080));
}

TEST(H034Identity, OtherClientsDeviceIsIgnored) {
  const std::vector candidates {jl_at_1080p(), odin_at_720p()};
  const auto odin = policy::select_output_bound_identity(candidates, std::string_view {kOdinPath}, kNoGdiNames);
  ASSERT_EQ(odin.outcome, policy::identity_selection_e::found);
  EXPECT_EQ(odin.index, 1u);
  EXPECT_EQ(policy::select_exact_device_identity(candidates, "{odin-device}").index, 1u);

  // A path that no device carries: nothing found, the JL display is never taken.
  const auto none = policy::select_output_bound_identity(
    std::vector {jl_at_1080p()},
    std::string_view {kOdinPath},
    kNoGdiNames
  );
  EXPECT_EQ(none.outcome, policy::identity_selection_e::not_found);
  EXPECT_EQ(policy::select_exact_device_identity(std::vector {jl_at_1080p()}, "{odin-device}").outcome, policy::identity_selection_e::not_found);
}

TEST(H034Identity, TwoDevicesOnTheSameOutputFailClosed) {
  auto second = odin_at_720p();
  second.device_id = "{another-device}";
  const std::vector candidates {odin_at_720p(), second};
  EXPECT_EQ(
    policy::select_output_bound_identity(candidates, std::string_view {kOdinPath}, kNoGdiNames).outcome,
    policy::identity_selection_e::ambiguous
  );
  // The same device listed twice (same id) is still one device.
  const std::vector duplicate {odin_at_720p(), odin_at_720p()};
  EXPECT_EQ(
    policy::select_output_bound_identity(duplicate, std::string_view {kOdinPath}, kNoGdiNames).outcome,
    policy::identity_selection_e::found
  );
  // Reuse: two devices with the remembered id = ambiguous (unchanged rule).
  EXPECT_EQ(policy::select_exact_device_identity(duplicate, "{odin-device}").outcome, policy::identity_selection_e::ambiguous);
}

TEST(H034Identity, PhysicalMonitorIsNeverSelected) {
  // G1: even with the very path / id / GDI name of the output, a non-virtual device is not a candidate.
  const std::vector candidates {physical_monitor(kOdinPath)};
  EXPECT_EQ(
    policy::select_output_bound_identity(candidates, std::string_view {kOdinPath}, kNoGdiNames).outcome,
    policy::identity_selection_e::not_found
  );
  EXPECT_EQ(policy::select_exact_device_identity(candidates, "{lg-physical}").outcome, policy::identity_selection_e::not_found);
  const std::vector<std::string> gdi {R"(\\.\DISPLAY1)"};
  EXPECT_EQ(policy::select_output_bound_identity(candidates, std::nullopt, gdi).outcome, policy::identity_selection_e::not_found);

  // Mixed list: the virtual one is chosen, the physical one beside it is ignored.
  const std::vector mixed {physical_monitor(kPhysicalPath), odin_at_720p()};
  const auto selection = policy::select_output_bound_identity(mixed, std::string_view {kOdinPath}, kNoGdiNames);
  ASSERT_EQ(selection.outcome, policy::identity_selection_e::found);
  EXPECT_EQ(selection.index, 1u);
}

TEST(H034Identity, GdiNameOnlyWithoutMonitorPathAndInactiveKeepsWaiting) {
  const std::vector<std::string> gdi {R"(\\.\DISPLAY10)"};
  const std::vector candidates {jl_at_1080p(), odin_at_720p()};
  const auto by_name = policy::select_output_bound_identity(candidates, std::nullopt, gdi);
  ASSERT_EQ(by_name.outcome, policy::identity_selection_e::found);
  EXPECT_EQ(by_name.index, 1u);
  // With a monitor path, a GDI name alone does not match (the path decides).
  EXPECT_EQ(
    policy::select_output_bound_identity(std::vector {jl_at_1080p()}, std::string_view {kOdinPath}, std::vector<std::string> {R"(\\.\DISPLAY11)"}).outcome,
    policy::identity_selection_e::not_found
  );

  auto inactive = odin_at_720p();
  inactive.has_mode = false;
  EXPECT_EQ(
    policy::select_output_bound_identity(std::vector {inactive}, std::string_view {kOdinPath}, kNoGdiNames).outcome,
    policy::identity_selection_e::inactive
  );
  auto nameless = odin_at_720p();
  nameless.display_name.clear();
  EXPECT_EQ(policy::select_exact_device_identity(std::vector {nameless}, "{odin-device}").outcome, policy::identity_selection_e::inactive);
  EXPECT_FALSE(policy::select_exact_device_identity(std::vector {nameless}, "{odin-device}").mode_apply_needed(1920, 1080));
  EXPECT_EQ(policy::select_exact_device_identity(std::vector {odin_at_720p()}, "").outcome, policy::identity_selection_e::not_found);
}

TEST(H034Identity, NoProvenIdentityRemovesOnlyTheCreatedGuid) {
  // Fake driver: JL's display exists, Odin's was just created but Windows never bound a device to its output.
  std::set<std::string> driver_guids {"jl-guid", "odin-guid"};
  std::vector<std::string> removed;
  const auto remove = [&](const std::string &guid) {
    removed.push_back(guid);
    driver_guids.erase(guid);
  };

  const std::vector candidates {jl_at_1080p()};
  const auto selection = policy::select_output_bound_identity(candidates, std::string_view {kOdinPath}, kNoGdiNames);
  const bool identity_found = selection.outcome == policy::identity_selection_e::found;
  if (policy::rollback_created_display_after_identity_wait(identity_found)) {
    remove("odin-guid");  // rollback_created_display(): the requested GUID of this call only
  }
  EXPECT_EQ(removed, (std::vector<std::string> {"odin-guid"}));
  EXPECT_EQ(driver_guids, (std::set<std::string> {"jl-guid"}));

  // Found (even at another mode) = kept.
  EXPECT_FALSE(policy::rollback_created_display_after_identity_wait(true));
}

// ---------------------------------------------------------------- D3 mode check after APPLY

TEST(H034AppliedMode, DifferentModeIsDiagnosticsOnly) {
  const std::string target = "{odin-device}";
  const policy::applied_mode_input_t differs {
    .virtual_display_request = true,
    .target_device_id = target,
    .target_is_virtual = true,
    .requested = policy::display_mode_size_t {1920, 1080},
    .actual = policy::display_mode_size_t {1280, 720},
  };
  EXPECT_EQ(policy::check_applied_virtual_mode(differs), policy::applied_mode_check_e::differs);
  const auto reaction = policy::applied_mode_reaction(policy::applied_mode_check_e::differs);
  EXPECT_TRUE(reaction.log_warning);
  EXPECT_TRUE(reaction.mark_attempt_mode_differs);

  auto matches = differs;
  matches.actual = policy::display_mode_size_t {1920, 1080};
  EXPECT_EQ(policy::check_applied_virtual_mode(matches), policy::applied_mode_check_e::matches);

  // Every outcome: never remove, retry or fall back to a physical display (S2).
  for (const auto check : {policy::applied_mode_check_e::not_checked, policy::applied_mode_check_e::target_not_virtual, policy::applied_mode_check_e::target_missing, policy::applied_mode_check_e::matches, policy::applied_mode_check_e::differs}) {
    const auto r = policy::applied_mode_reaction(check);
    EXPECT_FALSE(r.remove_display);
    EXPECT_FALSE(r.retry_creation);
    EXPECT_FALSE(r.fall_back_to_physical);
  }
  EXPECT_FALSE(policy::applied_mode_reaction(policy::applied_mode_check_e::matches).log_warning);
}

TEST(H034AppliedMode, PhysicalOrEmptyTargetIsNotUsed) {
  // S1: target that is not a virtual display -> reported, not marked as a virtual mode difference.
  const std::string target = "{lg-physical}";
  const policy::applied_mode_input_t physical {
    .virtual_display_request = true,
    .target_device_id = target,
    .target_is_virtual = false,
    .requested = policy::display_mode_size_t {1920, 1080},
    .actual = policy::display_mode_size_t {3840, 2160},
  };
  EXPECT_EQ(policy::check_applied_virtual_mode(physical), policy::applied_mode_check_e::target_not_virtual);
  EXPECT_FALSE(policy::applied_mode_reaction(policy::applied_mode_check_e::target_not_virtual).mark_attempt_mode_differs);

  auto empty_target = physical;
  empty_target.target_device_id = {};
  EXPECT_EQ(policy::check_applied_virtual_mode(empty_target), policy::applied_mode_check_e::not_checked);
  auto not_virtual_request = physical;
  not_virtual_request.virtual_display_request = false;
  EXPECT_EQ(policy::check_applied_virtual_mode(not_virtual_request), policy::applied_mode_check_e::not_checked);
  auto no_resolution = physical;
  no_resolution.target_is_virtual = true;
  no_resolution.requested.reset();
  EXPECT_EQ(policy::check_applied_virtual_mode(no_resolution), policy::applied_mode_check_e::not_checked);
  auto missing = no_resolution;
  missing.requested = policy::display_mode_size_t {1920, 1080};
  missing.actual.reset();
  EXPECT_EQ(policy::check_applied_virtual_mode(missing), policy::applied_mode_check_e::target_missing);
  // Unknown classification (nullopt) with the mode known is still compared.
  auto unknown = missing;
  unknown.target_is_virtual.reset();
  unknown.actual = policy::display_mode_size_t {1920, 1080};
  EXPECT_EQ(policy::check_applied_virtual_mode(unknown), policy::applied_mode_check_e::matches);
}

// ---------------------------------------------------------------- D1 reopen + watchdog ping

namespace {
  struct fake_driver_t {
    std::vector<std::string> calls;
    bool handle_open = true;
    bool ping_running = true;
    bool feeding = true;
    bool ready_ok = true;
    bool open_ok = true;
    bool ping_ok = true;
    bool callback_saved = true;
    int abort_after_calls = -1;  ///< abort when this many calls were made (-1 = never)

    policy::driver_reopen_ops_t ops() {
      return {
        .feeding_enabled = [this]() {
          return feeding;
        },
        .close = [this]() {
          calls.emplace_back("close");
          handle_open = false;
          ping_running = false;  // closeVDisplayDevice stops the ping thread
          feeding = false;  // and turns feeding off
        },
        .ensure_ready = [this]() {
          calls.emplace_back("ready");
          return ready_ok;
        },
        .open = [this]() {
          calls.emplace_back("open");
          handle_open = open_ok;
          return open_ok;
        },
        .aborted = [this]() {
          return abort_after_calls >= 0 && static_cast<int>(calls.size()) >= abort_after_calls;
        },
        .has_watchdog_callback = [this]() {
          return callback_saved;
        },
        .start_ping = [this]() {
          calls.emplace_back("start_ping");
          ping_running = ping_ok && handle_open;
          return ping_running;
        },
        .enable_feeding = [this]() {
          calls.emplace_back("feed");
          feeding = true;
        },
      };
    }
  };

  using calls_t = std::vector<std::string>;
}  // namespace

TEST(H034DriverReopen, EveryPathRestartsThePingAfterOpen) {
  for (const auto path : {policy::driver_reopen_path_e::create_retry, policy::driver_reopen_path_e::remove_invalid_handle, policy::driver_reopen_path_e::recovery}) {
    fake_driver_t driver;
    const auto result = policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(path), driver.ops());
    EXPECT_EQ(result, policy::driver_reopen_result_e::ping_restarted);
    EXPECT_TRUE(policy::driver_reopened(result));
    EXPECT_TRUE(driver.handle_open);
    EXPECT_TRUE(driver.ping_running) << "S3: no path ends with a closed-and-reopened handle without ping";
    EXPECT_TRUE(driver.feeding);
    const auto open = std::find(driver.calls.begin(), driver.calls.end(), "open");
    const auto ping = std::find(driver.calls.begin(), driver.calls.end(), "start_ping");
    ASSERT_NE(open, driver.calls.end());
    ASSERT_NE(ping, driver.calls.end());
    EXPECT_LT(open, ping);
  }
}

TEST(H034DriverReopen, StepOrderPerPath) {
  fake_driver_t retry;
  (void) policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::create_retry), retry.ops());
  EXPECT_EQ(retry.calls, (calls_t {"close", "ready", "open", "start_ping", "feed"}));

  fake_driver_t remove;
  (void) policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::remove_invalid_handle), remove.ops());
  EXPECT_EQ(remove.calls, (calls_t {"close", "open", "start_ping", "feed"}));

  // Recovery keeps its handle (open reuses a healthy one) and turns feeding on even if it was off.
  fake_driver_t recovery;
  recovery.feeding = false;
  (void) policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::recovery), recovery.ops());
  EXPECT_EQ(recovery.calls, (calls_t {"ready", "open", "start_ping", "feed"}));
}

TEST(H034DriverReopen, FeedingIsRestoredOnlyWhenItWasOn) {
  fake_driver_t idle;
  idle.feeding = false;  // no stream asked for feeding (grace period only)
  (void) policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::remove_invalid_handle), idle.ops());
  EXPECT_FALSE(idle.feeding);
  EXPECT_EQ(idle.calls, (calls_t {"close", "open", "start_ping"}));
}

TEST(H034DriverReopen, NoPingWhenOpenFailsOrNoCallbackWasSaved) {
  fake_driver_t open_fails;
  open_fails.open_ok = false;
  EXPECT_EQ(
    policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::create_retry), open_fails.ops()),
    policy::driver_reopen_result_e::open_failed
  );
  EXPECT_EQ(open_fails.calls, (calls_t {"close", "ready", "open"}));
  EXPECT_FALSE(open_fails.feeding);

  fake_driver_t not_ready;
  not_ready.ready_ok = false;
  EXPECT_EQ(
    policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::create_retry), not_ready.ops()),
    policy::driver_reopen_result_e::driver_not_ready
  );
  EXPECT_EQ(not_ready.calls, (calls_t {"close", "ready"}));

  fake_driver_t never_armed;
  never_armed.callback_saved = false;
  const auto result = policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::create_retry), never_armed.ops());
  EXPECT_EQ(result, policy::driver_reopen_result_e::no_watchdog_callback);
  EXPECT_TRUE(policy::driver_reopened(result));
  EXPECT_EQ(never_armed.calls, (calls_t {"close", "ready", "open", "feed"}));

  fake_driver_t ping_fails;
  ping_fails.ping_ok = false;
  const auto failed = policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::create_retry), ping_fails.ops());
  EXPECT_EQ(failed, policy::driver_reopen_result_e::ping_restart_failed);
  EXPECT_TRUE(policy::driver_reopened(failed)) << "the handle is open; the caller continues (logged), like recovery";
}

TEST(H034DriverReopen, OnlyRecoveryIsAbortableBetweenSteps) {
  // Recovery: an abort right after "open" stops before the ping restart (unchanged upstream behavior).
  fake_driver_t recovery;
  recovery.abort_after_calls = 2;  // after "ready", "open"
  EXPECT_EQ(
    policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(policy::driver_reopen_path_e::recovery), recovery.ops()),
    policy::driver_reopen_result_e::aborted
  );
  EXPECT_EQ(recovery.calls, (calls_t {"ready", "open"}));

  // Create retry / remove: once the handle is reopened, the ping is always restarted (it serves every display).
  for (const auto path : {policy::driver_reopen_path_e::create_retry, policy::driver_reopen_path_e::remove_invalid_handle}) {
    fake_driver_t driver;
    driver.abort_after_calls = 0;
    EXPECT_EQ(policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(path), driver.ops()), policy::driver_reopen_result_e::ping_restarted);
    EXPECT_TRUE(driver.ping_running);
  }
}

TEST(H034DriverReopen, ConcurrentReopensLeaveOnePingRunning) {
  // The production steps run under g_virtual_display_operation_mutex (recursive) and start_ping_thread_impl stops
  // the previous ping thread first. Model: many reopens from several threads under one mutex; afterwards the
  // handle is open, exactly one ping is running and every open was followed by a ping restart.
  std::recursive_mutex operation_mutex;
  std::atomic<int> running_pings {1};
  std::atomic<int> opens {0};
  std::atomic<int> pings {0};
  bool handle_open = true;
  const auto ops = policy::driver_reopen_ops_t {
    .feeding_enabled = []() {
      return true;
    },
    .close = [&]() {
      handle_open = false;
      running_pings.store(0);
    },
    .ensure_ready = []() {
      return true;
    },
    .open = [&]() {
      handle_open = true;
      opens.fetch_add(1);
      return true;
    },
    .aborted = {},
    .has_watchdog_callback = []() {
      return true;
    },
    .start_ping = [&]() {
      running_pings.store(0);  // the previous thread is stopped first
      running_pings.fetch_add(1);
      pings.fetch_add(1);
      return true;
    },
    .enable_feeding = []() {},
  };
  constexpr int kThreads = 8;
  constexpr int kRounds = 200;
  std::vector<std::thread> threads;
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&, t]() {
      for (int round = 0; round < kRounds; ++round) {
        std::lock_guard lock {operation_mutex};
        const auto path = static_cast<policy::driver_reopen_path_e>((t + round) % 3);
        const auto result = policy::reopen_driver_and_rearm_watchdog(policy::driver_reopen_plan(path), ops);
        ASSERT_EQ(result, policy::driver_reopen_result_e::ping_restarted);
        ASSERT_TRUE(handle_open);
        ASSERT_EQ(running_pings.load(), 1);
      }
    });
  }
  for (auto &thread : threads) {
    thread.join();
  }
  EXPECT_EQ(opens.load(), kThreads * kRounds);
  EXPECT_EQ(pings.load(), kThreads * kRounds);
  EXPECT_EQ(running_pings.load(), 1);
}
