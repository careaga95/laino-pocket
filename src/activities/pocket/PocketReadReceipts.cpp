#include "PocketReadReceipts.h"

#include <cstring>

namespace pocket {

void ReadReceiptLedger::parse(const char* text, const size_t length) {
  count = 0;
  if (text == nullptr) return;
  size_t start = 0;
  while (start < length && count < MAX_READING_ITEMS) {
    size_t end = start;
    while (end < length && text[end] != '\n') ++end;
    if (end - start == MAX_READING_ID_BYTES) {
      char candidate[MAX_READING_ID_BYTES + 1]{};
      std::memcpy(candidate, text + start, MAX_READING_ID_BYTES);
      if (isReadingUuid(candidate) && !contains(candidate)) {
        std::memcpy(ids[count], candidate, sizeof(candidate));
        ++count;
      }
    }
    start = end + 1;
  }
}

bool ReadReceiptLedger::contains(const char* id) const {
  if (id == nullptr) return false;
  for (uint8_t index = 0; index < count; ++index) {
    if (std::strcmp(ids[index], id) == 0) return true;
  }
  return false;
}

bool ReadReceiptLedger::add(const char* id) {
  if (!isReadingUuid(id)) return false;
  if (contains(id)) return true;
  if (count >= MAX_READING_ITEMS) {
    // Oldest first: drop the first entry to make room.
    std::memmove(ids[0], ids[1], sizeof(ids[0]) * (MAX_READING_ITEMS - 1));
    count = MAX_READING_ITEMS - 1;
  }
  std::memcpy(ids[count], id, MAX_READING_ID_BYTES + 1);
  ++count;
  return true;
}

void ReadReceiptLedger::retainOnly(const ReadingManifest& manifest) {
  uint8_t kept = 0;
  for (uint8_t index = 0; index < count; ++index) {
    bool listed = false;
    for (size_t item = 0; item < manifest.itemCount && !listed; ++item) {
      const ReadingItem* reading = manifest.itemAt(item);
      listed = reading != nullptr && std::strcmp(reading->id, ids[index]) == 0;
    }
    if (!listed) continue;
    if (kept != index) std::memcpy(ids[kept], ids[index], sizeof(ids[0]));
    ++kept;
  }
  count = kept;
}

bool ReadReceiptLedger::serialize(char* destination, const size_t capacity, size_t& length) const {
  length = 0;
  const size_t needed = static_cast<size_t>(count) * (MAX_READING_ID_BYTES + 1);
  if (destination == nullptr || capacity < needed + 1) return false;
  size_t used = 0;
  for (uint8_t index = 0; index < count; ++index) {
    std::memcpy(destination + used, ids[index], MAX_READING_ID_BYTES);
    used += MAX_READING_ID_BYTES;
    destination[used++] = '\n';
  }
  destination[used] = '\0';
  length = used;
  return true;
}

}  // namespace pocket
