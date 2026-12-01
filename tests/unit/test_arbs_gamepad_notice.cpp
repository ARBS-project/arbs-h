// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file tests/unit/test_arbs_gamepad_notice.cpp
 * @brief ARBS-H 0.3.3 (H033 P2): no ViGEm notice for usbip_ds5, a notice only when creating a controller failed,
 *        worded for the backend that failed, and at most one per minute.
 */
#include "src/arbs_gamepad_notice.h"

#include <gtest/gtest.h>
#include <string_view>

namespace {
  namespace gn = arbs::gamepad_notice;
  using namespace std::chrono_literals;
}  // namespace

TEST(ArbsGamepadNotice, UsbipDualSenseNeverNeedsViGEm) {
  // The user's case (EA-H033-P-01 screen): usbip_ds5, ViGEmBus and the Vibepollo driver both missing.
  EXPECT_FALSE(gn::needs_vigem("usbip_ds5", false));
  EXPECT_FALSE(gn::needs_vigem("usbip_ds5", true));
}

TEST(ArbsGamepadNotice, OtherSettingsKeepTheOldRule) {
  EXPECT_TRUE(gn::needs_vigem("x360", true));
  EXPECT_TRUE(gn::needs_vigem("ds4", true));
  for (const std::string_view value : {"auto", "vhf", "vhf_ds5", "vhf_steam", "unknown"}) {
    EXPECT_FALSE(gn::needs_vigem(value, true)) << value;
    EXPECT_TRUE(gn::needs_vigem(value, false)) << value;
  }
}

TEST(ArbsGamepadNotice, NoticeIsWordedForTheBackendThatFailed) {
  EXPECT_EQ(gn::notice_for_failure(gn::failed_backend_e::usbip_dualsense, false), gn::notice_e::usbip_dualsense_failed);
  EXPECT_EQ(gn::notice_for_failure(gn::failed_backend_e::usbip_dualsense, true), gn::notice_e::usbip_dualsense_failed);
  EXPECT_EQ(gn::notice_for_failure(gn::failed_backend_e::vhf, false), gn::notice_e::vhf_failed);
  EXPECT_EQ(gn::notice_for_failure(gn::failed_backend_e::vigem, false), gn::notice_e::vigem_missing);
  EXPECT_EQ(gn::notice_for_failure(gn::failed_backend_e::vigem, true), gn::notice_e::vigem_failed);

  // Only a missing ViGEmBus talks about ViGEm not being installed.
  for (const auto notice : {gn::notice_e::usbip_dualsense_failed, gn::notice_e::vhf_failed, gn::notice_e::vigem_failed}) {
    const auto text = gn::text_for(notice);
    EXPECT_EQ(std::string_view {text.text}.find("not installed"), std::string_view::npos);
    EXPECT_FALSE(text.title.empty());
    EXPECT_EQ(text.arbs_path, "/arbs/controller");
  }
  EXPECT_NE(gn::text_for(gn::notice_e::vigem_missing).text.find("ViGEm is not installed"), std::string_view::npos);
  EXPECT_NE(gn::text_for(gn::notice_e::usbip_dualsense_failed).text.find("DualSense (USB/IP)"), std::string_view::npos);
  EXPECT_TRUE(gn::text_for(gn::notice_e::none).text.empty());
  // The tray keeps the pointers: string literals, null terminated.
  const auto text = gn::text_for(gn::notice_e::vhf_failed);
  EXPECT_EQ(text.text.data()[text.text.size()], '\0');
  EXPECT_EQ(text.arbs_path.data()[text.arbs_path.size()], '\0');
}

TEST(ArbsGamepadNotice, AtMostOneNoticePerMinute) {
  const std::chrono::steady_clock::time_point never {};
  const auto t0 = std::chrono::steady_clock::time_point {} + 1000s;
  EXPECT_TRUE(gn::should_show(never, t0));
  EXPECT_FALSE(gn::should_show(t0, t0 + 1s));
  EXPECT_FALSE(gn::should_show(t0, t0 + 59s));
  EXPECT_TRUE(gn::should_show(t0, t0 + 60s));
}
