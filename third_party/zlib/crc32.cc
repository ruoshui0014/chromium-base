// zlib compatible CRC-32, see zlib.h for why this exists.

#include "third_party/zlib/zlib.h"

namespace {

// Reflected CRC-32 table for polynomial 0xEDB88320.
struct Crc32Table {
  uLong entries[256];

  constexpr Crc32Table() : entries() {
    for (uLong n = 0; n < 256; ++n) {
      uLong c = n;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? (0xEDB88320UL ^ (c >> 1)) : (c >> 1);
      }
      entries[n] = c;
    }
  }
};

constexpr Crc32Table kTable;

}  // namespace

extern "C" {

uLong crc32_z(uLong crc, const Bytef* buf, z_size_t len) {
  if (buf == Z_NULL) {
    return 0;
  }
  crc = crc ^ 0xFFFFFFFFUL;
  while (len-- > 0) {
    crc = kTable.entries[(crc ^ *buf++) & 0xFF] ^ (crc >> 8);
  }
  return crc ^ 0xFFFFFFFFUL;
}

uLong crc32(uLong crc, const Bytef* buf, uInt len) {
  return crc32_z(crc, buf, static_cast<z_size_t>(len));
}

}  // extern "C"
