/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <system_error>
#include <type_traits>

#include "esp_err.h"

namespace brilliant::ESPWifi {

  struct NetworkProvErrc {
    esp_err_t errc;
  };

  class NetworkProvErrorCategory : public std::error_category {
    [[nodiscard]] inline auto name() const noexcept -> const char* override {
      return "NetworkProvError";
    }

    [[nodiscard]] inline auto message(int e) const -> std::string override {
      return esp_err_to_name(e);
    }
  };

  inline auto make_error_code(NetworkProvErrc errc) noexcept -> std::error_code {
    static NetworkProvErrorCategory category;
    return {static_cast<int>(errc.errc), category};
  }
}  // namespace brilliant::ESPWifi

namespace std {
  template <>
  struct is_error_code_enum<brilliant::ESPWifi::NetworkProvErrc>
      : std::true_type {};
}  // namespace std
