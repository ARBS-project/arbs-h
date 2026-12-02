// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file tests/unit/test_arbs_auto_gamepad.cpp
 * @brief ARBS-H 0.3.5 (PAD1): gamepad = arbs_auto, arriving controller type / capabilities / Xbox driver -> device.
 */
#include "src/arbs_auto_gamepad.h"
#include "src/arbs_gamepad_notice.h"

#include <gtest/gtest.h>
#include <string>

namespace {
  namespace ag = arbs::auto_gamepad;

  constexpr std::uint16_t RUMBLE = 0x02;
  constexpr std::uint16_t ACCEL = 0x10;
  constexpr std::uint16_t GYRO = 0x20;
  constexpr std::uint16_t TOUCHPAD = 0x08;
  // ARBS-A reports the APEX as PlayStation with capabilities 0x8003 (docs/analysis/PAD1.md section A).
  constexpr std::uint16_t APEX_CAPS = 0x8003;

  constexpr ag::drivers_t none {false, false};
  constexpr ag::drivers_t vigem_only {false, true};
  constexpr ag::drivers_t vhf_only {true, false};
  constexpr ag::drivers_t both {true, true};
}  // namespace

TEST(ArbsAutoGamepad, ApexIsAlwaysTheCompositeDualSense) {
  for (const auto drivers : {none, vigem_only, vhf_only, both}) {
    const auto c = ag::choose(ag::ctype_playstation, APEX_CAPS, drivers);
    EXPECT_EQ(c.device, ag::device_e::dualsense);
    EXPECT_EQ(c.reason, ag::reason_e::playstation_type);
  }
}

TEST(ArbsAutoGamepad, PcmCapsAloneMakeTheDualSense) {
  // An APEX behind a client that does not report the PlayStation type (or a future client) still gets PCM haptics.
  for (const std::uint8_t type : {ag::ctype_unknown, ag::ctype_xbox, ag::ctype_nintendo}) {
    const auto c = ag::choose(type, ag::ccap_haptics_pcm | RUMBLE, both);
    EXPECT_EQ(c.device, ag::device_e::dualsense) << int(type);
    EXPECT_EQ(c.reason, ag::reason_e::pcm_haptics) << int(type);
    EXPECT_TRUE(ag::is_pcm_slot(type, ag::ccap_haptics_pcm));
  }
  EXPECT_TRUE(ag::is_pcm_slot(ag::ctype_playstation, 0));
  EXPECT_FALSE(ag::is_pcm_slot(ag::ctype_xbox, RUMBLE | ACCEL | GYRO | TOUCHPAD));
}

TEST(ArbsAutoGamepad, OtherPadsBecomeXboxPreferringTheVibepolloDriver) {
  for (const std::uint8_t type : {ag::ctype_unknown, ag::ctype_xbox, ag::ctype_nintendo}) {
    EXPECT_EQ(ag::choose(type, RUMBLE, both).device, ag::device_e::vhf_xbox);
    EXPECT_EQ(ag::choose(type, RUMBLE, both).reason, ag::reason_e::xbox_vhf);
    EXPECT_EQ(ag::choose(type, RUMBLE, vhf_only).device, ag::device_e::vhf_xbox);
    EXPECT_EQ(ag::choose(type, RUMBLE, vigem_only).device, ag::device_e::vigem_x360);
    EXPECT_EQ(ag::choose(type, RUMBLE, vigem_only).reason, ag::reason_e::xbox_vigem);
  }
}

TEST(ArbsAutoGamepad, MotionOrTouchpadDoesNotMakeANonApexPadADualSense) {
  // PAD1 F3: under `auto`, motion caps (Odin built-in pad with motion sensors on) made a DualSense.
  for (const std::uint16_t caps : {std::uint16_t(ACCEL), std::uint16_t(GYRO), std::uint16_t(ACCEL | GYRO | TOUCHPAD | RUMBLE)}) {
    EXPECT_EQ(ag::choose(ag::ctype_unknown, caps, vigem_only).device, ag::device_e::vigem_x360) << caps;
    EXPECT_EQ(ag::choose(ag::ctype_xbox, caps, both).device, ag::device_e::vhf_xbox) << caps;
  }
}

TEST(ArbsAutoGamepad, NoXboxDriverKeepsTheDualSenseAndAsksForTheNotice) {
  const auto c = ag::choose(ag::ctype_xbox, RUMBLE, none);
  EXPECT_EQ(c.device, ag::device_e::dualsense);
  EXPECT_EQ(c.reason, ag::reason_e::no_xbox_driver);
  EXPECT_TRUE(ag::is_missing_driver(c.reason));
  // The notice is for the missing driver only, never for the APEX or a working Xbox pad.
  EXPECT_FALSE(ag::is_missing_driver(ag::choose(ag::ctype_playstation, APEX_CAPS, none).reason));
  EXPECT_FALSE(ag::is_missing_driver(ag::choose(ag::ctype_xbox, RUMBLE, vigem_only).reason));
  EXPECT_FALSE(ag::is_missing_driver(ag::reason_e::xbox_create_failed));
}

TEST(ArbsAutoGamepad, AFailedXboxPadFallsBackAndNeverLeavesTheSlotEmpty) {
  auto next = ag::after_failure(ag::device_e::vhf_xbox, both);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->device, ag::device_e::vigem_x360);
  next = ag::after_failure(ag::device_e::vhf_xbox, vhf_only);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->device, ag::device_e::dualsense);
  EXPECT_EQ(next->reason, ag::reason_e::xbox_create_failed);
  next = ag::after_failure(ag::device_e::vigem_x360, both);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->device, ag::device_e::dualsense);
  // The DualSense is the last step: its failure is reported by the caller (usbip_dualsense_failed notice).
  EXPECT_FALSE(ag::after_failure(ag::device_e::dualsense, both));
}

TEST(ArbsAutoGamepad, LogLineHasTypeCapsDeviceAndReasonOnly) {
  const auto c = ag::choose(ag::ctype_playstation, APEX_CAPS, none);
  EXPECT_EQ(ag::log_line(0, ag::ctype_playstation, APEX_CAPS, c),
            "Gamepad 0 (arbs_auto): arrived PlayStation, capabilities 0x8003 -> DualSense (USB/IP), reason: PlayStation pad");
  EXPECT_EQ(ag::log_line(1, ag::ctype_xbox, 0x0033, ag::choose(ag::ctype_xbox, 0x0033, vigem_only)),
            "Gamepad 1 (arbs_auto): arrived Xbox, capabilities 0x0033 -> Xbox 360 (ViGEmBus), reason: other pad, ViGEmBus present");
  EXPECT_EQ(ag::log_line(2, 0x7F, 0x0002, ag::choose(0x7F, 0x0002, none)),
            "Gamepad 2 (arbs_auto): arrived unknown, capabilities 0x0002 -> DualSense (USB/IP), reason: other pad, no Xbox virtual pad driver installed");
}

TEST(ArbsAutoGamepad, NeverNeedsViGEmAndHasItsOwnGuidanceNotice) {
  namespace gn = arbs::gamepad_notice;
  EXPECT_FALSE(ag::needs_vigem());
  EXPECT_FALSE(gn::needs_vigem("arbs_auto", false));
  EXPECT_FALSE(gn::needs_vigem("arbs_auto", true));
  const auto text = gn::text_for(gn::notice_e::xbox_driver_missing);
  EXPECT_EQ(text.arbs_path, "/arbs/controller");
  EXPECT_NE(std::string(text.text).find("ViGEmBus"), std::string::npos);
  // Guidance wording, not "unavailable": the pad works (as a DualSense).
  EXPECT_EQ(std::string(text.title).find("Unavailable"), std::string::npos);
}
