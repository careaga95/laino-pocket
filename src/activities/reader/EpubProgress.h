#pragma once

#include <cstddef>
#include <cstdint>

namespace EpubProgress {

inline constexpr size_t LEGACY_POSITION_BYTES = 4;
inline constexpr size_t POSITION_WITH_PAGE_COUNT_BYTES = 6;
inline constexpr size_t CURRENT_BYTES = 8;
inline constexpr uint16_t MAX_BASIS_POINTS = 10000;

struct Record {
  uint16_t spineIndex = 0;
  uint16_t pageNumber = 0;
  uint16_t pageCount = 0;
  uint16_t percentBasisPoints = 0;
  bool hasPageCount = false;
  bool hasPercent = false;
};

inline uint16_t readLe16(const uint8_t* data) {
  return static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8U);
}

inline void writeLe16(uint8_t* data, const uint16_t value) {
  data[0] = static_cast<uint8_t>(value & 0xFFU);
  data[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
}

inline bool decode(const uint8_t* data, const size_t length, Record& destination) {
  if (data == nullptr ||
      (length != LEGACY_POSITION_BYTES && length != POSITION_WITH_PAGE_COUNT_BYTES && length != CURRENT_BYTES)) {
    return false;
  }

  Record decoded;
  decoded.spineIndex = readLe16(data);
  decoded.pageNumber = readLe16(data + 2);
  if (length >= POSITION_WITH_PAGE_COUNT_BYTES) {
    decoded.pageCount = readLe16(data + 4);
    decoded.hasPageCount = true;
  }
  if (length == CURRENT_BYTES) {
    decoded.percentBasisPoints = readLe16(data + 6);
    if (decoded.percentBasisPoints > MAX_BASIS_POINTS) return false;
    decoded.hasPercent = true;
  }
  destination = decoded;
  return true;
}

inline void encode(const Record& source, uint8_t (&destination)[CURRENT_BYTES]) {
  writeLe16(destination, source.spineIndex);
  writeLe16(destination + 2, source.pageNumber);
  writeLe16(destination + 4, source.pageCount);
  writeLe16(destination + 6,
            source.percentBasisPoints > MAX_BASIS_POINTS ? MAX_BASIS_POINTS : source.percentBasisPoints);
}

inline uint8_t wholePercent(const uint16_t basisPoints) {
  const uint16_t clamped = basisPoints > MAX_BASIS_POINTS ? MAX_BASIS_POINTS : basisPoints;
  return static_cast<uint8_t>((clamped + 50U) / 100U);
}

}  // namespace EpubProgress
