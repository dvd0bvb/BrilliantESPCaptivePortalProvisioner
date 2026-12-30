/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#include "IntfSettings.hpp"

#include <cstring>
#include <expected>

#include "constants.pb-c.h"
#include "esp_netif_ip_addr.h"
#include "esp_netif_types.h"
#include "intf_settings.pb-c.h"

namespace brilliant::ESPWifi {

  auto parseSettings(CmdSetIntfSettings* cmd)
      -> std::expected<IntfSettings, Status> {
    if (cmd->mode == IP_MODE__AUTO) {
      return IntfSettings(AutoSettings{});
    }

    if (cmd->static_ip->type == IP_TYPE__IPV4) {
      Ip4StaticSettings staticSettings{};
      constexpr auto IP4_SIZE = sizeof(staticSettings.netifInfo.ip);
      // TODO verify byte array length for ip fields

      std::memcpy(&staticSettings.netifInfo.ip, cmd->static_ip->ip.data,
                  IP4_SIZE);
      std::memcpy(&staticSettings.netifInfo.netmask,
                  cmd->static_ip->netmask.data, IP4_SIZE);
      std::memcpy(&staticSettings.netifInfo.gw, cmd->static_ip->gateway.data,
                  IP4_SIZE);

      staticSettings.primaryDns.ip.type = ESP_IPADDR_TYPE_V4;
      std::memcpy(&staticSettings.primaryDns.ip.u_addr.ip4.addr,
                  cmd->static_ip->dns_primary.data, IP4_SIZE);
      if (cmd->static_ip->dns_secondary.len > 0) {
        staticSettings.secondaryDns.emplace();
        staticSettings.secondaryDns->ip.type = ESP_IPADDR_TYPE_V4;
        std::memcpy(&staticSettings.secondaryDns->ip.u_addr.ip4.addr,
                    cmd->static_ip->dns_primary.data, IP4_SIZE);
      }
      return IntfSettings(std::move(staticSettings));
    } else {
      Ip6StaticSettings staticSettings{};
      constexpr auto IP6_SIZE = sizeof(staticSettings.netifInfo.ip.addr);
      // TODO verify byte array length

      std::memcpy(staticSettings.netifInfo.ip.addr, cmd->static_ip->ip.data,
                  IP6_SIZE);
      staticSettings.primaryDns.ip.type = ESP_IPADDR_TYPE_V6;
      std::memcpy(staticSettings.primaryDns.ip.u_addr.ip6.addr,
                  cmd->static_ip->dns_primary.data, IP6_SIZE);
      if (cmd->static_ip->dns_secondary.len > 0) {
        staticSettings.secondaryDns.emplace();
        staticSettings.secondaryDns->ip.type = ESP_IPADDR_TYPE_V6;
        std::memcpy(staticSettings.secondaryDns->ip.u_addr.ip6.addr,
                    cmd->static_ip->dns_secondary.data, IP6_SIZE);
      }
      return IntfSettings(std::move(staticSettings));
    }
  }

}  // namespace brilliant::ESPWifi
