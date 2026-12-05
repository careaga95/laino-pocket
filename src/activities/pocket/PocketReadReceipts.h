#pragma once

#include <cstddef>
#include <cstdint>

#include "PocketReading.h"

namespace pocket {

// The reading items this device already reported as read to Hari, so a finished book is
// acknowledged once and not on every sync. Stored on SD as one UUID per line; pure parsing and
// serialization here, file I/O in the activity.
inline constexpr char READ_RECEIPTS_PATH[] = "/Hari/Reading/.read-receipts";
inline constexpr size_t READ_RECEIPTS_FILE_BYTES = MAX_READING_ITEMS * (MAX_READING_ID_BYTES + 1);

class ReadReceiptLedger {
 public:
  // Ignores malformed lines and anything past MAX_READING_ITEMS ids.
  void parse(const char* text, size_t length);
  [[nodiscard]] bool contains(const char* id) const;
  bool add(const char* id);
  // Forgets ids no longer in the manifest, which keeps the ledger bounded by the queue.
  void retainOnly(const ReadingManifest& manifest);
  // Writes "id\n" lines and a terminating NUL; false when the buffer is too small.
  bool serialize(char* destination, size_t capacity, size_t& length) const;
  [[nodiscard]] uint8_t size() const { return count; }

 private:
  char ids[MAX_READING_ITEMS][MAX_READING_ID_BYTES + 1]{};
  uint8_t count = 0;
};

}  // namespace pocket
