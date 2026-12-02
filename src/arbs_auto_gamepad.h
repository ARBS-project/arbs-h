// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file src/arbs_auto_gamepad.h
 * @brief ARBS-H 0.3.5 (PAD1, docs/analysis/PAD1.md B-(1) 1b): the `arbs_auto` gamepad setting.
 *
 * Decided again on every controller arrival (one slot at a time):
 *   - a PlayStation pad or a pad that reports PCM HD haptics (caps 0x8000, the APEX through ARBS-A / ARBS-W)
 *     -> the composite DualSense over USB/IP, the same device `usbip_ds5` makes (rumble, trigger effects, HD haptics);
 *   - any other pad -> an Xbox pad: the Vibepollo virtual gamepad driver (Xbox Series) when it is there, otherwise
 *     ViGEmBus (Xbox 360). Motion sensors or a touchpad do not change this (PAD1 F3: under `auto` they made a DualSense);
 *   - no Xbox virtual pad driver at all -> the composite DualSense as before 0.3.5 (never "no controller"), and the
 *     host shows one notice that an Xbox virtual pad driver would make it an Xbox pad.
 * The per-app "DualSense HD haptics" switch does not change the slot type under `arbs_auto`: a PCM capable slot
 * (APEX / PlayStation) is a DualSense anyway, and a pad that cannot play PCM gains nothing from becoming one.
 * Pure rules, no I/O: platform/windows/input.cpp creates the device and writes the log line built here.
 */
#pragma once

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace arbs::auto_gamepad {

  /// The setting value (sunshine.conf `gamepad = arbs_auto`).
  inline constexpr std::string_view setting = "arbs_auto";

  /// Same values as moonlight-common-c LI_CTYPE_* / LI_CCAP_HAPTICS_PCM (kept here so the rules need no client header).
  inline constexpr std::uint8_t ctype_unknown = 0x00;
  inline constexpr std::uint8_t ctype_xbox = 0x01;
  inline constexpr std::uint8_t ctype_playstation = 0x02;
  inline constexpr std::uint8_t ctype_nintendo = 0x03;
  inline constexpr std::uint16_t ccap_haptics_pcm = 0x8000;

  enum class device_e {
    dualsense,  ///< composite DualSense over USB/IP (usbip_ds5 path)
    vhf_xbox,  ///< Vibepollo virtual gamepad driver, Xbox Series profile
    vigem_x360,  ///< ViGEmBus Xbox 360
  };

  enum class reason_e {
    playstation_type,  ///< the client reported a PlayStation pad
    pcm_haptics,  ///< the client reported PCM HD haptics (APEX)
    xbox_vhf,  ///< other pad, Vibepollo driver present
    xbox_vigem,  ///< other pad, ViGEmBus present (no Vibepollo driver, or it could not make the pad)
    no_xbox_driver,  ///< other pad, no Xbox virtual pad driver: DualSense instead
    xbox_create_failed,  ///< other pad, the Xbox driver is there but could not make the pad: DualSense instead
  };

  /// Xbox virtual pad drivers the host can use right now.
  struct drivers_t {
    bool vhf = false;  ///< Vibepollo virtual gamepad driver opened (raw->vhf->available())
    bool vigem = false;  ///< ViGEmBus connected (raw->vigem->available())
  };

  struct choice_t {
    device_e device;
    reason_e reason;
  };

  /// A slot that can play PCM HD haptics: it must stay the composite DualSense.
  constexpr bool is_pcm_slot(std::uint8_t type, std::uint16_t caps) {
    return type == ctype_playstation || (caps & ccap_haptics_pcm) != 0;
  }

  /// First choice for an arriving controller.
  constexpr choice_t choose(std::uint8_t type, std::uint16_t caps, drivers_t drivers) {
    if (type == ctype_playstation) {
      return {device_e::dualsense, reason_e::playstation_type};
    }
    if ((caps & ccap_haptics_pcm) != 0) {
      return {device_e::dualsense, reason_e::pcm_haptics};
    }
    if (drivers.vhf) {
      return {device_e::vhf_xbox, reason_e::xbox_vhf};
    }
    if (drivers.vigem) {
      return {device_e::vigem_x360, reason_e::xbox_vigem};
    }
    return {device_e::dualsense, reason_e::no_xbox_driver};
  }

  /// Next device after `failed` could not be created; none after the DualSense (the caller reports that failure).
  constexpr std::optional<choice_t> after_failure(device_e failed, drivers_t drivers) {
    switch (failed) {
      case device_e::vhf_xbox:
        if (drivers.vigem) {
          return choice_t {device_e::vigem_x360, reason_e::xbox_vigem};
        }
        return choice_t {device_e::dualsense, reason_e::xbox_create_failed};
      case device_e::vigem_x360:
        return choice_t {device_e::dualsense, reason_e::xbox_create_failed};
      case device_e::dualsense:
        break;
    }
    return std::nullopt;
  }

  /// The "no Xbox virtual pad driver" notice (tray once, ARBS WebUI controller page) belongs to this reason only.
  constexpr bool is_missing_driver(reason_e reason) {
    return reason == reason_e::no_xbox_driver;
  }

  /// `arbs_auto` never needs ViGEmBus to give the client a controller (the DualSense is the fallback).
  constexpr bool needs_vigem() {
    return false;
  }

  constexpr std::string_view type_name(std::uint8_t type) {
    switch (type) {
      case ctype_xbox:
        return "Xbox";
      case ctype_playstation:
        return "PlayStation";
      case ctype_nintendo:
        return "Nintendo";
      default:
        return "unknown";
    }
  }

  constexpr std::string_view device_name(device_e device) {
    switch (device) {
      case device_e::dualsense:
        return "DualSense (USB/IP)";
      case device_e::vhf_xbox:
        return "Xbox Series (Vibepollo driver)";
      case device_e::vigem_x360:
        return "Xbox 360 (ViGEmBus)";
    }
    return "?";
  }

  constexpr std::string_view reason_name(reason_e reason) {
    switch (reason) {
      case reason_e::playstation_type:
        return "PlayStation pad";
      case reason_e::pcm_haptics:
        return "PCM HD haptics (APEX)";
      case reason_e::xbox_vhf:
        return "other pad, Vibepollo driver present";
      case reason_e::xbox_vigem:
        return "other pad, ViGEmBus present";
      case reason_e::no_xbox_driver:
        return "other pad, no Xbox virtual pad driver installed";
      case reason_e::xbox_create_failed:
        return "other pad, the Xbox virtual pad could not be created";
    }
    return "?";
  }

  /**
   * One log line per slot: "Gamepad 0 (arbs_auto): arrived PlayStation, capabilities 0x8003 -> DualSense (USB/IP),
   * reason: PlayStation pad". Only the slot number, the client-reported type and capability bits (no address, name or id).
   */
  inline std::string log_line(int index, std::uint8_t type, std::uint16_t caps, const choice_t &choice) {
    char hex[8];
    std::snprintf(hex, sizeof(hex), "0x%04X", static_cast<unsigned>(caps));
    std::string line = "Gamepad " + std::to_string(index) + " (arbs_auto): arrived ";
    line += type_name(type);
    line += ", capabilities ";
    line += hex;
    line += " -> ";
    line += device_name(choice.device);
    line += ", reason: ";
    line += reason_name(choice.reason);
    return line;
  }

}  // namespace arbs::auto_gamepad
