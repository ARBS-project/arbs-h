// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file src/arbs_connection_attempt.h
 * @brief ARBS-H 0.3.3 (H033 #2, #3, P1 plan A): what the server saw during the last connection attempt.
 *
 * One record, kept in memory only (nothing is written to disk), read by GET /api/network/diagnostics
 * (arbs_network_diagnostics.h `last_attempt`):
 *   - #3: for each of the six forwarded ports (TCP https/http/rtsp, UDP video/control/audio) whether the server
 *     received anything during the attempt ("received" / "not received"). The attempt starts when a client asks to
 *     launch or resume a stream (HTTPS). The source is kept only as a kind (same network / 100.64 range / outside),
 *     never as an address.
 *   - #2: the video ping arrived but no audio datagram in `audio_warning_after` (5 s, EA-H033-R-01) -> a warning that
 *     names UDP <base+11> (log + ARBS WebUI), before the 10 s Initial Ping Timeout ends the session.
 *   - P1 plan A: requested mode (WxH@fps from the client), the virtual display outcome (target found / setup skipped)
 *     and the capture size actually used, so "asked 1080p, streamed 720p" is visible (log + ARBS WebUI).
 * Pure rules + a mutex-guarded holder. No log, no I/O here (callers log; see stream.cpp, nvhttp.cpp, rtsp.cpp,
 * platform/windows/display_*.cpp).
 */
#pragma once

#include "arbs_network_policy.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace arbs::attempt {

  using clock = std::chrono::steady_clock;

  enum class port_e : std::size_t {
    https,
    http,
    rtsp,
    video,
    control,
    audio,
    count,
  };

  inline constexpr std::size_t port_count = static_cast<std::size_t>(port_e::count);

  struct port_info_t {
    std::string_view role;
    std::string_view proto;
    int offset;
    /// A request this long before the attempt still counts (HTTP/HTTPS are asked before launch).
    std::chrono::seconds lead;
  };

  constexpr port_info_t info(port_e port) {
    switch (port) {
      case port_e::https:
        return {"https", "TCP", netpolicy::offset_https, std::chrono::seconds {120}};
      case port_e::http:
        return {"http", "TCP", netpolicy::offset_http, std::chrono::seconds {120}};
      case port_e::rtsp:
        return {"rtsp", "TCP", netpolicy::offset_rtsp, std::chrono::seconds {0}};
      case port_e::video:
        return {"video", "UDP", netpolicy::offset_video, std::chrono::seconds {0}};
      case port_e::control:
        return {"control", "UDP", netpolicy::offset_control, std::chrono::seconds {0}};
      case port_e::audio:
        return {"audio", "UDP", netpolicy::offset_audio, std::chrono::seconds {0}};
      case port_e::count:
        break;
    }
    return {"", "", 0, std::chrono::seconds {0}};
  }

  /// Kind of the launch request's address. The address itself is never kept.
  enum class source_e {
    unknown,
    lan,  ///< private IPv4, link-local, IPv6 ULA, loopback
    cgnat,  ///< 100.64.0.0/10 (Tailscale or a carrier NAT)
    outside,  ///< public IPv4 or global IPv6
  };

  constexpr std::string_view to_string(source_e source) {
    switch (source) {
      case source_e::lan:
        return "lan";
      case source_e::cgnat:
        return "cgnat";
      case source_e::outside:
        return "outside";
      case source_e::unknown:
        break;
    }
    return "unknown";
  }

  constexpr source_e source_from_kind(netpolicy::addr_kind_e kind) {
    switch (kind) {
      case netpolicy::addr_kind_e::private_v4:
      case netpolicy::addr_kind_e::link_local:
      case netpolicy::addr_kind_e::ipv6_ula:
      case netpolicy::addr_kind_e::loopback:
        return source_e::lan;
      case netpolicy::addr_kind_e::cgnat_v4:
        return source_e::cgnat;
      case netpolicy::addr_kind_e::public_v4:
      case netpolicy::addr_kind_e::ipv6_global:
        return source_e::outside;
      case netpolicy::addr_kind_e::other:
        break;
    }
    return source_e::unknown;
  }

  /// IPv6 bytes, IPv4-mapped (::ffff:a.b.c.d) read as IPv4.
  constexpr source_e source_from_v6_bytes(const std::array<std::uint8_t, 16> &bytes) {
    bool mapped = bytes[10] == 0xFF && bytes[11] == 0xFF;
    for (int i = 0; i < 10; ++i) {
      mapped = mapped && bytes[i] == 0;
    }
    if (mapped) {
      return source_from_kind(netpolicy::kind_of_v4({bytes[12], bytes[13], bytes[14], bytes[15]}));
    }
    return source_from_kind(netpolicy::kind_of_v6(bytes));
  }

  /// Any address type with is_v4() / to_v4().to_bytes() / to_v6().to_bytes() (boost::asio::ip::address).
  template<class Address>
  source_e source_of(const Address &address) {
    if (address.is_v4()) {
      return source_from_kind(netpolicy::kind_of_v4(address.to_v4().to_bytes()));
    }
    if (address.is_v6()) {
      return source_from_v6_bytes(address.to_v6().to_bytes());
    }
    return source_e::unknown;
  }

  /// Virtual display outcome seen by the display helper for this attempt.
  enum class virtual_display_e {
    unknown,  ///< not used or not reached
    ready,  ///< target found, display settings applied to it
    skipped,  ///< target identity not ready: settings skipped, the existing display was captured
    /// 0.3.4 (H034 D3): settings sent to the virtual display, but after the APPLY its mode is not the requested one
    /// (diagnostics only: nothing is removed, retried or moved to a physical display).
    mode_differs,
  };

  constexpr std::string_view to_string(virtual_display_e state) {
    switch (state) {
      case virtual_display_e::ready:
        return "ready";
      case virtual_display_e::skipped:
        return "skipped";
      case virtual_display_e::mode_differs:
        return "mode_differs";
      case virtual_display_e::unknown:
        break;
    }
    return "unknown";
  }

  struct state_t {
    bool started = false;
    clock::time_point start {};
    source_e source = source_e::unknown;
    std::array<clock::time_point, port_count> last_seen {};  ///< default = never
    bool audio_missing_warning = false;
    int requested_width = 0;
    int requested_height = 0;
    int requested_fps = 0;  ///< whole frames per second
    virtual_display_e virtual_display = virtual_display_e::unknown;
    int capture_width = 0;
    int capture_height = 0;
  };

  /// Without an attempt, a request this recent still shows as received.
  inline constexpr std::chrono::seconds recent_without_attempt {600};

  /// #3: did the server receive anything on `port` during the attempt?
  inline bool received(const state_t &state, port_e port, clock::time_point now) {
    const auto seen = state.last_seen[static_cast<std::size_t>(port)];
    if (seen == clock::time_point {}) {
      return false;
    }
    if (!state.started) {
      return now - seen <= recent_without_attempt;
    }
    return seen >= state.start - info(port).lead;
  }

  /// #2: wait time before the "audio port not arriving" warning (EA-H033-R-01: 5 s, half the 10 s ping timeout).
  inline constexpr std::chrono::seconds audio_warning_after {5};

  /// #2: warn when the video ping already came in, nothing at all reached the audio socket and 5 s have passed.
  constexpr bool audio_warning_due(clock::duration waited, bool video_ping_received, std::uint64_t audio_datagrams) {
    return waited >= audio_warning_after && video_ping_received && audio_datagrams == 0;
  }

  /// #2: log line (English like the rest of the log). The port is the real one (base + 11).
  inline std::string audio_warning_log(int base_port) {
    const auto port = std::to_string(base_port + netpolicy::offset_audio);
    return "ARBS: UDP " + port + " (audio) is not arriving: the video ping came in, but nothing reached the audio port in 5 seconds. "
                                 "Check the router rule for UDP " +
           port + ".";
  }

  /// P1 plan A: the stream does not use the requested size (both known and different), or the virtual display was skipped.
  inline bool display_differs(const state_t &state) {
    if (state.virtual_display == virtual_display_e::skipped || state.virtual_display == virtual_display_e::mode_differs) {
      return true;
    }
    return state.requested_width > 0 && state.capture_width > 0 &&
           (state.requested_width != state.capture_width || state.requested_height != state.capture_height);
  }

  /// P1 plan A: requested mode text, no client identity ("1920x1080@60").
  inline std::string mode_text(int width, int height, int fps) {
    return std::to_string(width) + "x" + std::to_string(height) + "@" + std::to_string(fps);
  }

  /// P1 plan A: log line when the capture size is known and differs from the request.
  inline std::string display_log(const state_t &state) {
    std::string out = "ARBS: requested display mode " + mode_text(state.requested_width, state.requested_height, state.requested_fps) +
                      ", capturing " + std::to_string(state.capture_width) + "x" + std::to_string(state.capture_height);
    if (state.virtual_display == virtual_display_e::skipped) {
      out += " (virtual display not ready: display settings were skipped and the existing display is captured)";
    } else if (state.virtual_display == virtual_display_e::mode_differs) {
      out += " (virtual display found, but its mode was not the requested one after the display settings were applied)";
    }
    return out;
  }

  /// Rounds the session fps (millihertz above 1000, otherwise whole Hz) to whole frames per second.
  constexpr int whole_fps(int fps_or_millihz) {
    return fps_or_millihz >= 1000 ? (fps_or_millihz + 500) / 1000 : fps_or_millihz;
  }

  /// Thread-safe holder of the last attempt.
  class store_t {
  public:
    /// A client asked to launch / resume (HTTPS): new attempt, HTTPS received.
    void begin(source_e source, int width, int height, int fps, clock::time_point now) {
      std::lock_guard lock {mutex_};
      const auto http_seen = state_.last_seen[static_cast<std::size_t>(port_e::http)];
      const auto https_seen = state_.last_seen[static_cast<std::size_t>(port_e::https)];
      state_ = {};
      state_.started = true;
      state_.start = now;
      state_.source = source;
      state_.requested_width = width;
      state_.requested_height = height;
      state_.requested_fps = whole_fps(fps);
      // Requests just before the launch (server info over HTTP / HTTPS) belong to this attempt.
      state_.last_seen[static_cast<std::size_t>(port_e::http)] = http_seen;
      state_.last_seen[static_cast<std::size_t>(port_e::https)] = https_seen > now ? https_seen : now;
    }

    void mark(port_e port, clock::time_point now) {
      std::lock_guard lock {mutex_};
      state_.last_seen[static_cast<std::size_t>(port)] = now;
    }

    void set_audio_missing_warning() {
      std::lock_guard lock {mutex_};
      state_.audio_missing_warning = true;
    }

    void set_virtual_display(virtual_display_e value) {
      std::lock_guard lock {mutex_};
      state_.virtual_display = value;
    }

    /// Returns the updated record so the caller can log a difference.
    state_t set_capture(int width, int height) {
      std::lock_guard lock {mutex_};
      state_.capture_width = width;
      state_.capture_height = height;
      return state_;
    }

    state_t get() const {
      std::lock_guard lock {mutex_};
      return state_;
    }

    void reset() {
      std::lock_guard lock {mutex_};
      state_ = {};
    }

  private:
    mutable std::mutex mutex_;
    state_t state_ {};
  };

  /// The single record of this process.
  inline store_t &last() {
    static store_t store;
    return store;
  }

}  // namespace arbs::attempt
