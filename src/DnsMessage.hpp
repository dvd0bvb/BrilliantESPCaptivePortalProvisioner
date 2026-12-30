/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <boost/endian.hpp>
#include <cstdint>

namespace brilliant::ESPWifi {

  inline constexpr uint16_t TYPE_A = 0x0001;

  inline constexpr uint16_t RESPONSE_TYPE = 0x8000;
  inline constexpr uint16_t AUTHORITATIVE_AA = 0x0400;

  inline constexpr uint16_t RESERVED_MASK = 0x0070;
  inline constexpr uint16_t RCODE_MASK = 0x000f;

  inline constexpr uint16_t COMPRESSION_PTR_INDICATOR = 0xc000;

  inline constexpr uint16_t FORMERR = 0x0001;

#pragma pack(1)

  struct Header {
    boost::endian::big_uint16_at id;
    boost::endian::big_uint16_at flags;
    boost::endian::big_uint16_at numQuestions;
    boost::endian::big_uint16_at numAnswers;
    boost::endian::big_uint16_at numAuthRR;
    boost::endian::big_uint16_at numAddRR;
  };

  struct Question {
    boost::endian::big_uint16_at type;
    boost::endian::big_uint16_at classCode;
  };

  struct Record {
    boost::endian::big_uint16_at namePtr;
    boost::endian::big_uint16_at type;
    boost::endian::big_uint16_at classCode;
    boost::endian::big_uint32_at ttl;
    boost::endian::big_uint16_at rdLength;
  };

#pragma pack()
}  // namespace brilliant::ESPWifi