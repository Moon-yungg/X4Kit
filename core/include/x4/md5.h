#pragma once
// MD5 (RFC 1321): the checksum each catalog line carries for its body
#include <cstdint>
#include <span>
#include <string>

namespace x4 {

std::string md5_hex(std::span<const std::uint8_t> data);  // 32 lower-case hex digits

}  // namespace x4
