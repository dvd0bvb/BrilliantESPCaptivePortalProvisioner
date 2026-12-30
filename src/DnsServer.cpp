#include "DnsServer.hpp"

#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <stop_token>
#include <system_error>
#include <thread>
#include <vector>

#include "DnsMessage.hpp"
#include "Error.hpp"
#include "esp_err.h"
#include "esp_pthread.h"
#include "lwip/sockets.h"

namespace brilliant::ESPWifi {

  inline constexpr auto DNS_THREAD_NAME = "dns_srv";
  inline constexpr auto DNS_TASK_STACK_SIZE = 2048;

  inline auto lastErrnoCode() -> std::error_code {
    return {errno, std::generic_category()};
  }

  auto DnsServer::start(esp_ip4_addr_t apNetifIp) -> std::error_code {
    stop();

    const int fd = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
      return lastErrnoCode();
    }

    constexpr int reuse = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
      const auto ec = lastErrnoCode();
      ::close(fd);
      return ec;
    }

    // timeout 250ms
    timeval tv{.tv_sec = 0, .tv_usec = 250'000};
    if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
      const auto ec = lastErrnoCode();
      ::close(fd);
      return ec;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = ::htons(53);            // DNS port
    addr.sin_addr.s_addr = apNetifIp.addr;  // bind to the AP's IP

    if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) <
        0) {
      const auto ec = lastErrnoCode();
      ::close(fd);
      return ec;
    }

    esp_pthread_cfg_t prevConfig{};
    if (esp_pthread_get_cfg(&prevConfig) == ESP_ERR_NOT_FOUND) {
      prevConfig = esp_pthread_get_default_config();
    }

    auto newConfig = prevConfig;
    newConfig.stack_size = DNS_TASK_STACK_SIZE;
    newConfig.thread_name = DNS_THREAD_NAME;
    if (const auto ret = esp_pthread_set_cfg(&newConfig); ret != ESP_OK) {
      ::close(fd);
      // TODO should probably have its own error category
      return make_error_code(NetworkProvErrc{ret});
    }

    _worker = std::jthread([this, apNetifIp, fd](std::stop_token stopToken) {
      this->run(std::move(stopToken), apNetifIp, fd);
    });

    if (const auto ret = esp_pthread_set_cfg(&prevConfig); ret != ESP_OK) {
      stop();
      return make_error_code(NetworkProvErrc{ret});
    }

    return {};
  }

  void DnsServer::stop() {
    if (_worker.joinable()) {
      _worker.request_stop();
      _worker.join();
    }
  }

  void DnsServer::run(std::stop_token stopToken, esp_ip4_addr_t apNetifIp,
                      int fd) {
    std::vector<std::byte> buffer(512);

    while (!stopToken.stop_requested()) {
      sockaddr_storage from{};
      socklen_t fromLen = sizeof(from);

      const ssize_t ret =
          ::recvfrom(fd, buffer.data(), buffer.size(), 0,
                     reinterpret_cast<sockaddr*>(&from), &fromLen);
      if (ret < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
          continue;
        }
        // TODO: log errno; break on fatal socket error if appropriate.
        continue;
      }
      if (static_cast<size_t>(ret) < sizeof(Header)) {
        continue;
      }

      auto* base = buffer.data();
      const auto* end = base + static_cast<size_t>(ret);

      Header header{};
      std::memcpy(&header, base, sizeof(Header));

      if (header.numQuestions.value() != 1) {
        continue;
      }

      auto* p = base + sizeof(Header);
      while (p < end && *p != std::byte{}) {
        const auto len = static_cast<std::size_t>(*p);
        if (len >= 64 || static_cast<std::size_t>(end - p) < len + 1) {
          p = nullptr;
          break;
        }
        p += len + 1;
      }
      if (!p || p >= end) {
        continue;  // Missing null terminator or compressed name.
      }
      ++p;  // Consume terminating 0x00.
      if (static_cast<std::size_t>(end - p) < sizeof(Question)) {
        continue;
      }

      Question question{};
      std::memcpy(&question, p, sizeof(Question));
      p += sizeof(Question);

      auto flags = header.flags.value();
      flags &= ~(RESERVED_MASK | RCODE_MASK);
      flags |= (RESPONSE_TYPE | AUTHORITATIVE_AA);

      header.numAuthRR = 0;
      header.numAddRR = 0;

      std::size_t responseSize = static_cast<std::size_t>(p - base);
      if (question.type.value() == TYPE_A) {
        const std::size_t needed = static_cast<std::size_t>(p - base) +
                                   sizeof(Record) + sizeof(esp_ip4_addr_t);
        if (needed > buffer.size()) {
          continue;
        }

        header.numAnswers = 1;

        Record record{
            .namePtr = static_cast<uint16_t>(COMPRESSION_PTR_INDICATOR |
                                             sizeof(Header)),
            .type = TYPE_A,
            .classCode = question.classCode,
            .ttl = 300,
            .rdLength = sizeof(esp_ip4_addr_t),
        };

        std::memcpy(p, &record, sizeof(Record));
        p += sizeof(Record);
        std::memcpy(p, &apNetifIp, sizeof(esp_ip4_addr_t));
        responseSize = needed;
      } else {
        header.numAnswers = 0;
      }

      header.flags = flags;
      std::memcpy(buffer.data(), &header, sizeof(Header));

      (void)::sendto(fd, buffer.data(), responseSize, 0,
                     reinterpret_cast<const sockaddr*>(&from), fromLen);
    }

    if (fd >= 0) {
      ::close(fd);
    }
  }

}  // namespace brilliant::ESPWifi
