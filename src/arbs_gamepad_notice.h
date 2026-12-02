// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file src/arbs_gamepad_notice.h
 * @brief ARBS-H 0.3.3 (H033 P2): when the host shows a "gamepad unavailable" notice, and with which words.
 *
 * Before 0.3.3 the first stream of every session showed "ViGEm is not installed" whenever ViGEmBus and the
 * Vibepollo driver were both missing (stream.cpp), even with gamepad = usbip_ds5, which never uses ViGEmBus
 * (docs/analysis/H033.md section 3). Now:
 *   - nothing is shown when a stream starts;
 *   - a notice is shown only when creating a controller really failed, worded for the backend that failed
 *     (USB/IP DualSense, Vibepollo driver, ViGEmBus missing, ViGEmBus present but failed);
 *   - at most one notice per `min_gap` so a client retrying its controller does not flood the tray.
 * Pure rules, no I/O, no log: platform/windows/input.cpp decides the backend and calls system_tray.
 */
#pragma once

#include <chrono>
#include <string_view>

namespace arbs::gamepad_notice {

  /// The backend that was asked to create the controller and could not.
  enum class failed_backend_e {
    usbip_dualsense,  ///< composite DualSense over USB/IP (gamepad = usbip_ds5, or a DualSense under auto/vhf)
    vhf,  ///< Vibepollo virtual gamepad driver
    vigem,  ///< ViGEmBus (x360 / ds4, or the fallback)
  };

  enum class notice_e {
    none,
    usbip_dualsense_failed,
    vhf_failed,
    vigem_missing,
    vigem_failed,
    /// ARBS-H 0.3.5 (PAD1): gamepad = arbs_auto, a pad that would be an Xbox pad connected as a DualSense because no
    /// Xbox virtual pad driver (ViGEmBus / Vibepollo driver) is installed. Guidance, not a failure; once per run.
    xbox_driver_missing,
  };

  /**
   * @brief Does this gamepad setting ever need ViGEmBus?
   * usbip_ds5 never does (the USB/IP DualSense has no ViGEm fallback). x360 / ds4 always do. auto, vhf and vhf_* do
   * only when the Vibepollo driver is not available (same rule the classic UI health check used before, plus usbip_ds5).
   * Unknown values behave like auto (config.cpp keeps the default for a value it does not know).
   * ARBS-H 0.3.5 (PAD1): arbs_auto never does either (a pad that would be an Xbox pad becomes the DualSense instead).
   */
  constexpr bool needs_vigem(std::string_view gamepad, bool vhf_driver_available) {
    if (gamepad == "usbip_ds5" || gamepad == "arbs_auto") {
      return false;
    }
    if (gamepad == "x360" || gamepad == "ds4") {
      return true;
    }
    return !vhf_driver_available;
  }

  /// Notice for a failed controller creation.
  constexpr notice_e notice_for_failure(failed_backend_e backend, bool vigem_installed) {
    switch (backend) {
      case failed_backend_e::usbip_dualsense:
        return notice_e::usbip_dualsense_failed;
      case failed_backend_e::vhf:
        return notice_e::vhf_failed;
      case failed_backend_e::vigem:
        return vigem_installed ? notice_e::vigem_failed : notice_e::vigem_missing;
    }
    return notice_e::none;
  }

  struct text_t {
    std::string_view title;
    std::string_view text;
    std::string_view legacy_path;  ///< page in the classic / v2 interface
    std::string_view arbs_path;  ///< page in the ARBS WebUI (used when arbs_webui_default selects it)
  };

  constexpr text_t text_for(notice_e notice) {
    switch (notice) {
      case notice_e::usbip_dualsense_failed:
        return {"DualSense Controller Unavailable", "The virtual DualSense (USB/IP) could not be created. Click for the controller settings", "/", "/arbs/controller"};
      case notice_e::vhf_failed:
        return {"Gamepad Input Unavailable", "The Vibepollo virtual gamepad driver could not create the controller. Click for the controller settings", "/", "/arbs/controller"};
      case notice_e::vigem_missing:
        return {"Gamepad Input Unavailable", "ViGEm is not installed. Click for setup info", "/", "/arbs/controller"};
      case notice_e::vigem_failed:
        return {"Gamepad Input Unavailable", "ViGEm could not create the controller. Click for the controller settings", "/", "/arbs/controller"};
      case notice_e::xbox_driver_missing:
        return {"Controller Connected as DualSense", "No Xbox virtual pad driver (ViGEmBus) is installed, so this pad works as a DualSense. Click for setup info", "/", "/arbs/controller"};
      case notice_e::none:
        break;
    }
    return {};
  }

  /// Shortest time between two notices.
  inline constexpr std::chrono::seconds min_gap {60};

  /// `last` = time of the previous notice, a default-constructed time point = never shown.
  inline bool should_show(std::chrono::steady_clock::time_point last, std::chrono::steady_clock::time_point now) {
    return last == std::chrono::steady_clock::time_point {} || now - last >= min_gap;
  }

}  // namespace arbs::gamepad_notice
