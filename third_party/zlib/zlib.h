// Minimal stand-in for the parts of zlib that //base uses.
//
// //base/metrics/crc32.cc only calls crc32_z().  Vendoring zlib (2 MB, and it
// needs its own GN/cmake config) is not worth it for a single CRC table, so the
// two entry points are implemented here with the same semantics as zlib's.

#ifndef THIRD_PARTY_ZLIB_ZLIB_H_
#define THIRD_PARTY_ZLIB_ZLIB_H_

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned char Bytef;
typedef unsigned long uLong;
typedef size_t z_size_t;
typedef unsigned int uInt;

#ifndef Z_NULL
#define Z_NULL 0
#endif

// Computes the CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320) of the
// |len| bytes at |buf|, continuing from |crc|.  As in zlib, the caller passes
// the previous result directly and the function performs the final XOR.
uLong crc32_z(uLong crc, const Bytef* buf, z_size_t len);
uLong crc32(uLong crc, const Bytef* buf, uInt len);

#ifdef __cplusplus
}
#endif

#endif  // THIRD_PARTY_ZLIB_ZLIB_H_
