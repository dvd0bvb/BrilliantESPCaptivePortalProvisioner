/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#include "BrilliantESPCaptivePortalProvisioner/CaptivePortalProvisioner.hpp"
#include "BrilliantESPEventLoop/EventLoop.hpp"
#include "BrilliantESPHttp/server/Server.hpp"
#include "BrilliantESPNetif/Netif.hpp"
#include "BrilliantESPNetif/NetifRegistry.hpp"
#include "boost/capy/ex/run_async.hpp"
#include "boost/capy/ex/thread_pool.hpp"
#include "boost/capy/io_result.hpp"
#include "esp_http_server.h"
#include "esp_log.h"

extern "C" void app_main() {
  boost::capy::thread_pool threadPool{};

  if (auto loopResult = brilliant::ESPEventLoop::EventLoop::getDefault();
      !loopResult) {
    ESP_LOGE("main", "There was an error creating the default event loop: %s",
             loopResult.error().message().c_str());
    return;
  }

  auto apNetif =
      []() -> std::expected<brilliant::ESPNetif::Netif*, std::error_code> {
    auto found = brilliant::ESPNetif::NetifRegistry::instance().find(
        brilliant::ESPNetif::DEFAULT_WIFI_AP_NAME);
    if (found) {
      return found;
    }
    return brilliant::ESPNetif::NetifRegistry::instance()
        .emplaceDefaultWifiAp();
  }();
  if (!apNetif) {
    ESP_LOGE("main", "There was an error creating the default apNetif: %s",
             apNetif.error().message().c_str());
    return;
  }

  auto staNetif =
      []() -> std::expected<brilliant::ESPNetif::Netif*, std::error_code> {
    auto found = brilliant::ESPNetif::NetifRegistry::instance().find(
        brilliant::ESPNetif::DEFAULT_WIFI_STA_NAME);
    if (found) {
      return found;
    }
    return brilliant::ESPNetif::NetifRegistry::instance()
        .emplaceDefaultWifiSta();
  }();
  if (!staNetif) {
    ESP_LOGE("main", "There was an error creating the default STA netif: %s",
             staNetif.error().message().c_str());
    return;
  }

  brilliant::ESPHttp::Server server;

  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 10;
  if (auto ec = server.start(config)) {
    ESP_LOGE("main", "There was an error starting the http server: %s",
             ec.message().c_str());
    return;
  }

  brilliant::ESPWifi::CaptivePortalProvisioner provisioner(
      server, *apNetif.value(), *staNetif.value());
  boost::capy::run_async(
      threadPool.get_executor(), [](boost::capy::io_result<> result) {
        auto ec = result.ec;
        if (ec) {
          ESP_LOGE("main", "There was an error during provisioning: %s",
                   ec.message().c_str());
        }
      })(provisioner.provision());

  threadPool.join();
}