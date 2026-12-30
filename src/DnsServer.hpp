#pragma once

#include <stop_token>
#include <thread>

#include "esp_netif_ip_addr.h"

namespace brilliant::ESPWifi {

  class DnsServer {
  public:
    auto start(esp_ip4_addr_t apNetifIp) -> std::error_code;

    void stop();

  private:
    void run(std::stop_token stopToken, esp_ip4_addr_t apNetifIp, int fd);

    std::jthread _worker;
  };

}  // namespace brilliant::ESPWifi