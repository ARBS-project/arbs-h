// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file tests/unit/test_arbs_connection_attempt.cpp
 * @brief ARBS-H 0.3.3 (H033 #2, #3, P1 plan A): last connection attempt record and its diagnostics JSON.
 */
#include "src/arbs_connection_attempt.h"
#include "src/arbs_network_diagnostics.h"

#include <array>
#include <gtest/gtest.h>
#include <string>

namespace {
  namespace at = arbs::attempt;
  using namespace std::chrono_literals;

  const at::clock::time_point t0 = at::clock::time_point {} + 10000s;

  struct fake_v6 {
    std::array<unsigned char, 16> to_bytes() const {
      return {};
    }
  };

  struct fake_v4 {
    std::array<unsigned char, 4> bytes;

    bool is_v4() const {
      return true;
    }

    bool is_v6() const {
      return false;
    }

    const fake_v4 &to_v4() const {
      return *this;
    }

    std::array<unsigned char, 4> to_bytes() const {
      return bytes;
    }

    fake_v6 to_v6() const {
      return {};
    }
  };

  nlohmann::json port_entry(const nlohmann::json &attempt, const std::string &role) {
    for (const auto &entry : attempt["ports"]) {
      if (entry["role"] == role) {
        return entry;
      }
    }
    return nullptr;
  }
}  // namespace

TEST(ArbsConnectionAttempt, SourceIsAKindNeverAnAddress) {
  EXPECT_EQ(at::source_of(fake_v4 {{192, 168, 0, 5}}), at::source_e::lan);
  EXPECT_EQ(at::source_of(fake_v4 {{100, 101, 2, 3}}), at::source_e::cgnat);
  EXPECT_EQ(at::source_of(fake_v4 {{203, 0, 113, 7}}), at::source_e::outside);
  EXPECT_EQ(at::source_of(fake_v4 {{127, 0, 0, 1}}), at::source_e::lan);
  std::array<std::uint8_t, 16> mapped {};
  mapped[10] = mapped[11] = 0xFF;
  mapped[12] = 198;
  mapped[13] = 51;
  mapped[14] = 100;
  mapped[15] = 23;
  EXPECT_EQ(at::source_from_v6_bytes(mapped), at::source_e::outside);
  std::array<std::uint8_t, 16> global {0x20, 0x01, 0x0d, 0xb8};
  EXPECT_EQ(at::source_from_v6_bytes(global), at::source_e::outside);
  std::array<std::uint8_t, 16> ula {0xFD, 0x7A, 0x11, 0x5C};
  EXPECT_EQ(at::source_from_v6_bytes(ula), at::source_e::lan);
}

// #3: the user's case of H032 N-02 (UDP base+11 missing at the router): every port but audio received.
TEST(ArbsConnectionAttempt, PortsReceivedDuringTheAttempt) {
  at::store_t store;
  store.mark(at::port_e::http, t0 - 30s);  // server info just before the launch
  store.begin(at::source_e::outside, 1920, 1080, 60000, t0);
  store.mark(at::port_e::rtsp, t0 + 1s);
  store.mark(at::port_e::video, t0 + 2s);
  store.mark(at::port_e::control, t0 + 2s);
  const auto state = store.get();
  const auto now = t0 + 12s;
  EXPECT_TRUE(at::received(state, at::port_e::https, now));
  EXPECT_TRUE(at::received(state, at::port_e::http, now));
  EXPECT_TRUE(at::received(state, at::port_e::rtsp, now));
  EXPECT_TRUE(at::received(state, at::port_e::video, now));
  EXPECT_TRUE(at::received(state, at::port_e::control, now));
  EXPECT_FALSE(at::received(state, at::port_e::audio, now));

  const auto json = arbs::netdiag::attempt_json(state, 45989, now);
  EXPECT_EQ(json["source"], "outside");
  EXPECT_EQ(json["age_s"], 12);
  ASSERT_EQ(json["ports"].size(), 6u);
  EXPECT_EQ(port_entry(json, "https")["port"], 45984);
  EXPECT_EQ(port_entry(json, "https")["proto"], "TCP");
  EXPECT_EQ(port_entry(json, "http")["port"], 45989);
  EXPECT_EQ(port_entry(json, "rtsp")["port"], 46010);
  EXPECT_EQ(port_entry(json, "video")["port"], 45998);
  EXPECT_EQ(port_entry(json, "control")["port"], 45999);
  EXPECT_EQ(port_entry(json, "audio")["port"], 46000);
  EXPECT_EQ(port_entry(json, "audio")["proto"], "UDP");
  EXPECT_EQ(port_entry(json, "audio")["received"], false);
  EXPECT_EQ(port_entry(json, "video")["received"], true);
  EXPECT_EQ(json["audio_port"], 46000);
  // No address anywhere in the record.
  EXPECT_EQ(json.dump().find("203.0.113"), std::string::npos);
}

TEST(ArbsConnectionAttempt, OldRequestsDoNotCountForANewAttempt) {
  at::store_t store;
  store.begin(at::source_e::lan, 1280, 720, 60, t0);
  store.mark(at::port_e::audio, t0 + 2s);
  store.mark(at::port_e::http, t0 - 600s);
  store.begin(at::source_e::outside, 1920, 1080, 60, t0 + 3600s);
  const auto state = store.get();
  EXPECT_FALSE(at::received(state, at::port_e::audio, t0 + 3610s));
  EXPECT_FALSE(at::received(state, at::port_e::http, t0 + 3610s));
  EXPECT_TRUE(at::received(state, at::port_e::https, t0 + 3610s));
  EXPECT_FALSE(state.audio_missing_warning);
}

TEST(ArbsConnectionAttempt, NoRecordIsNull) {
  const at::state_t empty {};
  EXPECT_TRUE(arbs::netdiag::attempt_json(empty, 45989, t0).is_null());
  arbs::netdiag::inputs_t in;
  in.now = t0;
  EXPECT_TRUE(arbs::netdiag::build(in)["last_attempt"].is_null());
  // A request without an attempt (server info only) is shown, as received for 10 minutes.
  at::store_t store;
  store.mark(at::port_e::https, t0);
  const auto json = arbs::netdiag::attempt_json(store.get(), 45989, t0 + 60s);
  EXPECT_FALSE(json["started"].get<bool>());
  EXPECT_EQ(port_entry(json, "https")["received"], true);
  EXPECT_EQ(arbs::netdiag::attempt_json(store.get(), 45989, t0 + 601s)["ports"][0]["received"], false);
}

// #2: warn after 5 s only when the video ping came in and nothing reached the audio port.
TEST(ArbsConnectionAttempt, AudioWarningAfterFiveSeconds) {
  EXPECT_EQ(at::audio_warning_after, 5s);
  EXPECT_FALSE(at::audio_warning_due(4999ms, true, 0));
  EXPECT_TRUE(at::audio_warning_due(5s, true, 0));
  EXPECT_TRUE(at::audio_warning_due(9s, true, 0));
  EXPECT_FALSE(at::audio_warning_due(9s, false, 0));  // video missing too: a different problem
  EXPECT_FALSE(at::audio_warning_due(9s, true, 3));  // audio datagrams arrived (wrong payload is another message)
  // Real port (base + 11), not a fixed 46000.
  EXPECT_NE(at::audio_warning_log(45989).find("UDP 46000 (audio)"), std::string::npos);
  EXPECT_NE(at::audio_warning_log(47989).find("UDP 48000 (audio)"), std::string::npos);
  EXPECT_NE(at::audio_warning_log(47989).find("router rule for UDP 48000"), std::string::npos);

  at::store_t store;
  store.begin(at::source_e::outside, 1920, 1080, 60, t0);
  store.set_audio_missing_warning();
  EXPECT_EQ(arbs::netdiag::attempt_json(store.get(), 45989, t0 + 6s)["audio_missing_warning"], true);
}

// P1 plan A: the user's case = asked 1920x1080@60, virtual display skipped, captured 1280x720.
TEST(ArbsConnectionAttempt, RequestedAndCapturedSize) {
  EXPECT_EQ(at::whole_fps(60000), 60);
  EXPECT_EQ(at::whole_fps(59940), 60);
  EXPECT_EQ(at::whole_fps(120), 120);
  EXPECT_EQ(at::mode_text(1920, 1080, 60), "1920x1080@60");

  at::store_t store;
  store.begin(at::source_e::outside, 1920, 1080, 60000, t0);
  store.set_virtual_display(at::virtual_display_e::skipped);
  const auto state = store.set_capture(1280, 720);
  EXPECT_TRUE(at::display_differs(state));
  const auto line = at::display_log(state);
  EXPECT_NE(line.find("requested display mode 1920x1080@60"), std::string::npos);
  EXPECT_NE(line.find("capturing 1280x720"), std::string::npos);
  EXPECT_NE(line.find("virtual display not ready"), std::string::npos);
  const auto json = arbs::netdiag::attempt_json(state, 45989, t0 + 1s);
  EXPECT_EQ(json["display"]["requested"]["width"], 1920);
  EXPECT_EQ(json["display"]["requested"]["fps"], 60);
  EXPECT_EQ(json["display"]["capture"]["height"], 720);
  EXPECT_EQ(json["display"]["virtual_display"], "skipped");
  EXPECT_EQ(json["display"]["differs"], true);

  store.begin(at::source_e::lan, 1920, 1080, 60, t0 + 100s);
  store.set_virtual_display(at::virtual_display_e::ready);
  EXPECT_FALSE(at::display_differs(store.set_capture(1920, 1080)));
  EXPECT_TRUE(at::display_differs(store.set_capture(1280, 720)));
}

// ARBS-H 0.3.4 (H034 D3): virtual display found and set, but its mode after the APPLY is not the requested one.
TEST(ArbsConnectionAttempt, H034VirtualDisplayModeDiffers) {
  at::store_t store;
  store.begin(at::source_e::lan, 1920, 1080, 60, t0);
  store.set_virtual_display(at::virtual_display_e::ready);
  store.set_virtual_display(at::virtual_display_e::mode_differs);
  auto state = store.get();
  EXPECT_TRUE(at::display_differs(state)) << "shown even before the capture size is known";
  EXPECT_EQ(at::to_string(at::virtual_display_e::mode_differs), "mode_differs");
  state = store.set_capture(1280, 720);
  const auto line = at::display_log(state);
  EXPECT_NE(line.find("its mode was not the requested one"), std::string::npos);
  EXPECT_EQ(line.find("not ready"), std::string::npos);
  const auto json = arbs::netdiag::attempt_json(state, 45989, t0 + 1s);
  EXPECT_EQ(json["display"]["virtual_display"], "mode_differs");
  EXPECT_EQ(json["display"]["differs"], true);
}
