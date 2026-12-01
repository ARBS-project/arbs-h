// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file src/arbs_network_diagnostics.h
 * @brief ARBS-H 0.3.0 (S1): body of GET /api/network/diagnostics (docs/analysis/NET2.md section 4).
 *
 * The handler in confighttp.cpp signs in first (authenticate), never calls print_req and never logs
 * this body; it sends it with Cache-Control: no-store. This builder is pure: it does not log, keep or
 * send anything. Interface addresses are included for the screen (shown hidden by default, D5); the
 * diagnostics body never includes the UPnP WAN address (kind only), adapter names are never included.
 * 0.3.1 (H031): GET /api/network/router-wan returns the router's outside address only on request and only
 * when it is public (router_wan_json below), same sign-in / no print_req / no log / no-store rules.
 */
#pragma once

#include "arbs_connection_attempt.h"
#include "arbs_listener_status.h"
#include "arbs_network_policy.h"

#include <nlohmann/json.hpp>
#include <string_view>
#include <vector>

namespace arbs::netdiag {

  /// Cache-Control value of the diagnostics reply.
  inline constexpr std::string_view cache_control = "no-store";

  struct inputs_t {
    int port = netpolicy::default_port;  ///< effective base port (config::sunshine.port)
    listener_status::snapshot_t listeners {};
    bool upnp_enabled = false;  ///< config flag UPNP
    netpolicy::upnp_status_t upnp {};
    bool origin_wan = false;  ///< origin_web_ui_allowed is wan
    bool interfaces_supported = false;  ///< Windows only
    std::vector<netpolicy::interface_t> interfaces;
    /// 0.3.3 (H033 #2, #3, P1 A): last connection attempt (kinds, flags and sizes only, no address).
    attempt::state_t last_attempt {};
    attempt::clock::time_point now {};
  };

  /**
   * 0.3.3 (H033 #2, #3, P1 A): `last_attempt` of the diagnostics body. null = no request seen since ARBS-H started.
   * ports = the six forwarded ports with the real numbers (base + offset) and received / not received.
   */
  inline nlohmann::json attempt_json(const attempt::state_t &state, int base_port, attempt::clock::time_point now) {
    bool any = state.started;
    for (const auto seen : state.last_seen) {
      any = any || seen != attempt::clock::time_point {};
    }
    if (!any) {
      return nullptr;
    }
    nlohmann::json ports = nlohmann::json::array();
    for (std::size_t i = 0; i < attempt::port_count; ++i) {
      const auto port = static_cast<attempt::port_e>(i);
      const auto meta = attempt::info(port);
      ports.push_back({
        {"role", std::string(meta.role)},
        {"proto", std::string(meta.proto)},
        {"port", base_port + meta.offset},
        {"received", attempt::received(state, port, now)},
      });
    }
    nlohmann::json out;
    out["started"] = state.started;
    out["age_s"] = state.started ? std::chrono::duration_cast<std::chrono::seconds>(now - state.start).count() : 0;
    out["source"] = std::string(attempt::to_string(state.source));
    out["ports"] = ports;
    out["audio_missing_warning"] = state.audio_missing_warning;
    out["audio_port"] = base_port + netpolicy::offset_audio;
    nlohmann::json display;
    display["requested"] = state.requested_width > 0 ? nlohmann::json {{"width", state.requested_width}, {"height", state.requested_height}, {"fps", state.requested_fps}} : nlohmann::json(nullptr);
    display["capture"] = state.capture_width > 0 ? nlohmann::json {{"width", state.capture_width}, {"height", state.capture_height}} : nlohmann::json(nullptr);
    display["virtual_display"] = std::string(attempt::to_string(state.virtual_display));
    display["differs"] = attempt::display_differs(state);
    out["display"] = display;
    return out;
  }

  inline nlohmann::json ports_json(const std::vector<netpolicy::port_entry_t> &ports) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto &entry : ports) {
      out.push_back({{"port", entry.port}, {"role", std::string(entry.role)}});
    }
    return out;
  }

  inline nlohmann::json build(const inputs_t &in) {
    using listener_status::id_e;
    using listener_status::to_string;
    const auto state = [&](id_e id) {
      return std::string(to_string(in.listeners[static_cast<std::size_t>(id)]));
    };

    nlohmann::json out;
    out["status"] = true;
    out["port"] = in.port;
    out["tcp"] = ports_json(netpolicy::tcp_ports(in.port));
    out["udp"] = ports_json(netpolicy::udp_ports(in.port));
    out["web_ui_port"] = in.port + netpolicy::offset_web_ui;
    out["never_open"] = nlohmann::json::array({
      {{"port", in.port + netpolicy::offset_web_ui}, {"why", "web_ui"}},
      {{"port", netpolicy::usbip_port}, {"why", "usbip"}},
    });
    out["port_note"] = std::string(netpolicy::port_note(in.port));
    out["listeners"] = {
      {"nvhttp_http", state(id_e::nvhttp_http)},
      {"nvhttp_https", state(id_e::nvhttp_https)},
      {"confighttp", state(id_e::confighttp)},
      {"rtsp", state(id_e::rtsp)},
      {"stream", state(id_e::stream)},
    };
    const auto &u = in.upnp;
    out["upnp"] = {
      {"enabled", in.upnp_enabled},
      {"igd", std::string(netpolicy::to_string(in.upnp_enabled ? u.igd : netpolicy::igd_e::not_run))},
      {"mapped_ok", in.upnp_enabled ? u.mapped_ok : 0},
      {"mapped_total", in.upnp_enabled ? u.mapped_total : 0},
      {"web_ui_mapped", false},  // S3: never mapped
      {"ipv6_pinhole", std::string(netpolicy::to_string(in.upnp_enabled ? u.ipv6_pinhole : netpolicy::pinhole_e::not_tried))},
      {"wan_kind", std::string(netpolicy::to_string(in.upnp_enabled ? u.wan_kind : netpolicy::wan_kind_e::unknown))},
    };
    nlohmann::json interfaces = nlohmann::json::array();
    if (in.interfaces_supported) {
      for (const auto &item : in.interfaces) {
        if (!netpolicy::listed(item.kind)) {
          continue;
        }
        interfaces.push_back({
          {"kind", std::string(netpolicy::to_string(item.kind))},
          {"address", item.address},
          {"tailscale_like", item.tailscale_like},
        });
      }
    }
    out["interfaces"] = interfaces;
    out["interfaces_supported"] = in.interfaces_supported;
    out["risk"] = {
      {"upnp_with_wan_origin", in.upnp_enabled && in.origin_wan},
      {"origin_wan", in.origin_wan},
    };
    out["last_attempt"] = attempt_json(in.last_attempt, in.port, in.now);
    return out;
  }

  /**
   * 0.3.1 (H031 F3): body of GET /api/network/router-wan. `address` is present only for a public address
   * (router_wan_from_text never keeps a private / 100.64 value). Pure: no log, no storage.
   */
  inline nlohmann::json router_wan_json(const netpolicy::router_wan_t &wan) {
    nlohmann::json out;
    out["status"] = true;
    nlohmann::json body = {
      {"state", std::string(netpolicy::to_string(wan.state))},
      {"kind", std::string(netpolicy::to_string(wan.state == netpolicy::router_wan_e::ok ? wan.kind : netpolicy::wan_kind_e::unknown))},
    };
    if (wan.state == netpolicy::router_wan_e::ok && wan.kind == netpolicy::wan_kind_e::public_ && !wan.address.empty()) {
      body["address"] = wan.address;
    }
    out["router_wan"] = body;
    return out;
  }

}  // namespace arbs::netdiag
