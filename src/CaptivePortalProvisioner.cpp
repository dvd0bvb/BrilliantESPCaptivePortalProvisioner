/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#include "BrilliantESPCaptivePortalProvisioner/CaptivePortalProvisioner.hpp"

#include <sys/types.h>

#include <mutex>
#include <stop_token>
#include <type_traits>

#include "BrilliantESPEventAwaitable/EventAwaitable.hpp"
#include "BrilliantESPEventLoop/EventLoop.hpp"
#include "BrilliantESPHttp/server/HttpServerError.hpp"
#include "BrilliantESPHttp/server/ServeStatic.hpp"
#include "BrilliantESPHttp/server/Server.hpp"
#include "BrilliantESPNetif/DhcpClient.hpp"
#include "BrilliantESPNetif/DhcpServer.hpp"
#include "BrilliantESPNetif/Netif.hpp"
#include "BrilliantESPNetif/NetifRegistry.hpp"
#include "BrilliantESPNvs/Nvs.hpp"
#include "BrilliantESPWifi/Driver.hpp"
#include "DnsServer.hpp"
#include "IntfSettings.hpp"
#include "NetworkProvisioningMgr.hpp"
#include "assert.h"
#include "boost/capy/ex/executor_ref.hpp"
#include "boost/capy/ex/this_coro.hpp"
#include "boost/capy/io_result.hpp"
#include "boost/capy/io_task.hpp"
#include "constants.pb-c.h"
#include "esp_err.h"
#include "esp_event_base.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_log_buffer.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_netif_types.h"
#include "esp_wifi_types_generic.h"
#include "intf_settings.pb-c.h"
#include "lwip/ip_addr.h"
#include "network_provisioning/manager.h"
#include "nvs.h"
#include "provision.html.hpp"
#include "provision.js.hpp"
#include "style.css.hpp"

#define CO_RETURN_ON_UNEXPECTED(e, ...)                 \
  do {                                                  \
    if (!e) {                                           \
      ESP_LOGW(TAG, "%s: %d", __FILENAME__, __LINE__);  \
      co_return {e.error() __VA_OPT__(, ) __VA_ARGS__}; \
    }                                                   \
  } while (false)

#define CO_RETURN_ON_ERROR_CODE(exp, ...)              \
  do {                                                 \
    if (const auto ec = exp) {                         \
      ESP_LOGW(TAG, "%s: %d", __FILENAME__, __LINE__); \
      co_return {ec __VA_OPT__(, ) __VA_ARGS__};       \
    }                                                  \
  } while (false)

namespace brilliant::ESPWifi {

  inline constexpr auto TAG = "CapPortPrv";

  inline constexpr auto CONFIG_NVS_NAMESPACE = "brilliant";

  inline constexpr auto AP_PW_NVS_KEY = "ap_pass";

  struct ProvEvent {};
  struct WifiEvent {};
  struct IpEvent {};

  struct NetifCallbackHelper {
    std::mutex* mut;
    IntfSettings* settings;
    ESPNvs::Nvs::KeyValueStore* kv;
  };

  auto handleNetifConfig(uint32_t session, const uint8_t* in, ssize_t inSize,
                         uint8_t** out, ssize_t* outSize, void* privData)
      -> esp_err_t {
    ESP_LOG_BUFFER_HEX(TAG, in, inSize);

    auto h = static_cast<NetifCallbackHelper*>(privData);
    RespSetIntfSettings resp = RESP_SET_INTF_SETTINGS__INIT;
    auto cmd = cmd_set_intf_settings__unpack(nullptr, inSize, in);
    if (!cmd) {
      resp.status = STATUS__InvalidProto;
      resp.error_msg = const_cast<char*>("Received invalid protobuf");
    } else {
      auto result = parseSettings(cmd);
      if (!result) {
        resp.status = result.error();
      } else {
        std::scoped_lock lock(*h->mut);
        *h->settings = std::move(*result);
        resp.error_msg = const_cast<char*>("Success");
      }
    }

    cmd_set_intf_settings__free_unpacked(cmd, nullptr);

    const auto size = resp_set_intf_settings__get_packed_size(&resp);
    if (size <= 0) {
      return ESP_FAIL;
    }

    auto buf = reinterpret_cast<uint8_t*>(malloc(size));
    if (!buf) {
      return ESP_ERR_NO_MEM;
    }

    resp_set_intf_settings__pack(&resp, buf);
    *out = buf;
    *outSize = size;
    return ESP_OK;
  }

  CaptivePortalProvisioner::CaptivePortalProvisioner(ESPHttp::Server& server,
                                                     ESPNetif::Netif& apNetif,
                                                     ESPNetif::Netif& staNetif)
      : _server(server), _apNetif(apNetif), _staNetif(staNetif) {}

  auto CaptivePortalProvisioner::provision() -> boost::capy::io_task<> {
    auto nvs = ESPNvs::Nvs::get();
    CO_RETURN_ON_UNEXPECTED(nvs);

    // TODO be sure to note need for encrypted NVS partition
    auto kv = nvs.value()->getKvStore(CONFIG_NVS_NAMESPACE, NVS_READONLY);
    CO_RETURN_ON_UNEXPECTED(kv);

    auto loop = ESPEventLoop::EventLoop::getDefault();
    CO_RETURN_ON_UNEXPECTED(loop);

    auto apIpInfo = _apNetif.getIpInfo();
    CO_RETURN_ON_UNEXPECTED(apIpInfo);

    IntfSettings staNetifSettings{};

    // TODO retrieve prev netif settings from nvs and apply if they exist
    // otherwise create default wifi sta
    ESPNetif::DhcpClient dhcpClient(_staNetif);

    auto wifiDriver = Driver::create();
    CO_RETURN_ON_UNEXPECTED(wifiDriver);

    bool triedConnectFromNvs = false;
    auto stopToken = co_await boost::capy::this_coro::stop_token;

    std::mutex netifSettingsMut;
    NetifCallbackHelper helper{.mut = &netifSettingsMut,
                               .settings = &staNetifSettings,
                               .kv = &kv.value()};

    while (!stopToken.stop_requested()) {
      auto ipAwaiter = ESPEventLoop::EventAwaitable<IpEvent>::create(
          *loop.value(), IP_EVENT, IP_EVENT_STA_LOST_IP);
      CO_RETURN_ON_UNEXPECTED(ipAwaiter);

      bool connected = false;

      {
        auto networkProvMgr =
            NetworkProvisioningManager::create({"intf-settings"});
        CO_RETURN_ON_UNEXPECTED(networkProvMgr);

        if (!triedConnectFromNvs) {
          auto provisioned = networkProvMgr->isProvisioned();
          CO_RETURN_ON_UNEXPECTED(provisioned);

          if (provisioned.value()) {
            auto [ec, success] = co_await tryStoredCredentials(*wifiDriver);
            if (ec) {
              co_return ec;
            }
            connected = success;
          }
          triedConnectFromNvs = true;
        }

        if (!connected) {
          DnsServer dnsServer;
          CO_RETURN_ON_ERROR_CODE(dnsServer.start(apIpInfo->ip));

          CO_RETURN_ON_ERROR_CODE(_server.get(
              "/provision", ESPHttp::serveStatic(provision_html_gz,
                                                 {.contentType = "text/html",
                                                  .contentEncoding = "gzip"})));
          CO_RETURN_ON_ERROR_CODE(_server.get(
              "/provision.js",
              ESPHttp::serveStatic(provision_js_gz,
                                   {.contentType = "application/javascript",
                                    .contentEncoding = "gzip"})));
          // TODO style.css should eventually be in a common repo
          CO_RETURN_ON_ERROR_CODE(_server.get(
              "/style.css",
              ESPHttp::serveStatic(style_css_gz, {.contentType = "text/css",
                                                  .contentEncoding = "gzip"})));
          if (const auto ret = httpd_register_err_handler(
                  _server.handle(), HTTPD_404_NOT_FOUND,
                  [](httpd_req_t* req, httpd_err_code_t) {
                    httpd_resp_set_status(req, "302 Found");
                    httpd_resp_set_hdr(req, "Location",
                                       "http://esp-setup.arpa/provision");
                    ESP_LOGI(TAG, "sending 302");
                    return httpd_resp_send(req,
                                           "Redirect to the captive portal",
                                           HTTPD_RESP_USE_STRLEN);
                  });
              ret != ESP_OK) {
            co_return make_error_code(ESPHttp::HttpServerErrc{ret});
          }

          networkProvMgr->useHttpServer(_server);

          std::vector<char> buffer(64);
          auto charsRead = kv.value().get(AP_PW_NVS_KEY, buffer);
          CO_RETURN_ON_UNEXPECTED(charsRead);

          auto provAwaiter = ESPEventLoop::EventAwaitable<ProvEvent>::create(
              *loop.value(), NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID);
          CO_RETURN_ON_UNEXPECTED(provAwaiter);

          CO_RETURN_ON_ERROR_CODE(
              networkProvMgr->start("TODO AP SSID", buffer.data()));

          CO_RETURN_ON_ERROR_CODE(networkProvMgr->registerEndpoint(
              "intf-settings", &handleNetifConfig, &helper));

          bool loop = true;
          while (loop && !stopToken.stop_requested()) {
            auto [ec, wrapper] = co_await provAwaiter->wait();
            if (ec) {
              co_return ec;
            }

            switch (wrapper->id) {
            case NETWORK_PROV_WIFI_CRED_RECV: {
              IntfSettings snapshot{};
              {
                std::scoped_lock lock(netifSettingsMut);
                snapshot = staNetifSettings;
              }

              const bool success = std::visit(
                  [&snapshot, &dhcpClient, this](auto&& settings) -> bool {
                    using T = std::decay_t<decltype(settings)>;
                    if constexpr (std::is_same_v<T, AutoSettings>) {
                      if (const auto ec = dhcpClient.start();
                          ec.value() !=
                              ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED &&
                          ec.value() != ESP_OK) {
                        ESP_LOGE(TAG, "DHCP client failed to start: %s",
                                 ec.message().c_str());
                      }
                      return true;
                    } else {
                      dhcpClient.stop();
                      bool error = false;

                      if constexpr (std::is_same_v<T, Ip4StaticSettings>) {
                        if (const auto ec =
                                _staNetif.setIpInfo(settings.netifInfo)) {
                          ESP_LOGE(
                              TAG,
                              "setIpInfo failed (%s); falling back to DHCP");
                          error = true;
                        }
                      } else if constexpr (std::is_same_v<T,
                                                          Ip6StaticSettings>) {
                        // TODO how to remove existing?
                        if (const auto ec =
                                _staNetif.addIp6(settings.netifInfo.ip)) {
                          ESP_LOGE(TAG,
                                   "addIp6 failed (%s); falling back to DHCP");
                          error = true;
                        }
                      }

                      if (const auto ec =
                              _staNetif.setPrimaryDnsInfo(settings.primaryDns);
                          ec && !error) {
                        ESP_LOGE(TAG,
                                 "setPrimaryDnsInfo failed (%s); falling back "
                                 "to DHCP",
                                 ec.message().c_str());
                        error = true;
                      }

                      if (settings.secondaryDns) {
                        if (const auto ec = _staNetif.setBackupDnsInfo(
                                *settings.secondaryDns);
                            ec && !error) {
                          ESP_LOGE(TAG,
                                   "setBackupDnsInfo failed (%s); falling back "
                                   "to DHCP",
                                   ec.message().c_str());
                          error = true;
                        }
                      }

                      if (error) {
                        if (const auto ec = dhcpClient.start();
                            ec.value() !=
                                ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED &&
                            ec.value() != ESP_OK) {
                          ESP_LOGE(TAG, "DHCP client failed to start: %s",
                                   ec.message().c_str());
                        }
                      }
                      return !error;
                    }
                  },
                  snapshot);

              if (!success) {
                std::scoped_lock lock(netifSettingsMut);
                staNetifSettings = AutoSettings{};
              }
              break;
            }
            case NETWORK_PROV_WIFI_CRED_SUCCESS:
              connected = true;
              break;
            case NETWORK_PROV_WIFI_CRED_FAIL:
              if (const auto ec = networkProvMgr->resetOnFailure()) {
                ESP_LOGE(TAG, "network provisioning reset failed: %s",
                         ec.message().c_str());
              }
              break;
            case NETWORK_PROV_END:
              loop = false;
              break;
            }
          }

          dnsServer.stop();
          _server.removeEndpoint("/provision", HTTP_GET);
          _server.removeEndpoint("/provision.js", HTTP_GET);
          _server.removeEndpoint("/style.css", HTTP_GET);
          // remove 404 handler
          httpd_register_err_handler(_server.handle(), HTTPD_404_NOT_FOUND,
                                     nullptr);
        }
      }

      if (connected && !stopToken.stop_requested()) {
        // store STA netif settings

        triedConnectFromNvs =
            false;  // this shouldn't be false if we reprovision
        // add http server endpoints for reprovisioning, modifying STA netif
        // settings
        // these already exist in network provisioning, can we use them?

        auto [ec, wrapper] = co_await ipAwaiter->wait();
        // remove above endpoints
        if (ec) {
          co_return ec;
        }
      }
    }
  }

  auto CaptivePortalProvisioner::tryStoredCredentials(Driver& driver)
      -> boost::capy::io_task<bool> {
    auto loop = ESPEventLoop::EventLoop::getDefault();
    CO_RETURN_ON_UNEXPECTED(loop, false);

    auto ipAwaiter = ESPEventLoop::EventAwaitable<IpEvent>::create(
        *loop.value(), IP_EVENT, IP_EVENT_STA_GOT_IP);
    CO_RETURN_ON_UNEXPECTED(ipAwaiter, false);

    auto wifiAwaiter = ESPEventLoop::EventAwaitable<WifiEvent>::create(
        *loop.value(), WIFI_EVENT, ESP_EVENT_ANY_ID);
    CO_RETURN_ON_UNEXPECTED(wifiAwaiter, false);

    CO_RETURN_ON_ERROR_CODE(driver.setMode(WIFI_MODE_STA), false);
    CO_RETURN_ON_ERROR_CODE(driver.start(), false);

    bool connected = false;
    bool connecting = true;
    auto stopToken = co_await boost::capy::this_coro::stop_token;

    while (connecting && !stopToken.stop_requested()) {
      auto result = co_await boost::capy::when_any(ipAwaiter->wait(),
                                                   wifiAwaiter->wait());
      CO_RETURN_ON_ERROR_CODE(
          std::visit(
              [&driver, &connecting,
               &connected](auto&& wrapper) -> std::error_code {
                using WrapperType =
                    std::remove_pointer_t<std::decay_t<decltype(wrapper)>>;
                if constexpr (std::is_same_v<WrapperType,
                                             ESPEventLoop::EventAwaitable<
                                                 WifiEvent>::Wrapper>) {
                  switch (wrapper->id) {
                  case WIFI_EVENT_STA_START:
                    if (const auto ec = driver.connect()) {
                      return ec;
                    }
                    break;
                  case WIFI_EVENT_STA_DISCONNECTED:
                    // failed to connect
                    connecting = false;
                    break;
                  }
                  return {};
                } else if constexpr (std::is_same_v<
                                         WrapperType,
                                         ESPEventLoop::EventAwaitable<
                                             IpEvent>::Wrapper>) {
                  // got ip, all done
                  connecting = false;
                  connected = true;
                  return {};
                } else {
                  return wrapper;
                }
              },
              result),
          false);
    }
    co_return {{}, connected};
  }
}  // namespace brilliant::ESPWifi