#include "PocketNotes.h"

#include <ArduinoJson.h>

#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace pocket {
namespace {

bool isHexId(const char* id) {
  if (id == nullptr || std::strlen(id) != NOTE_ID_HEX) return false;
  for (size_t index = 0; index < NOTE_ID_HEX; ++index) {
    const char c = id[index];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

// Copies trimmed text, cut before a partial UTF-8 sequence. Returns the copied length.
size_t copyTrimmed(char* destination, const size_t capacity, const char* source) {
  destination[0] = '\0';
  if (source == nullptr) return 0;
  while (*source != '\0' && std::isspace(static_cast<unsigned char>(*source))) ++source;
  size_t length = std::strlen(source);
  while (length > 0 && std::isspace(static_cast<unsigned char>(source[length - 1]))) --length;
  if (length >= capacity) {
    length = capacity - 1;
    // Step back over continuation bytes, then drop the lead byte they belonged to.
    while (length > 0 && (static_cast<unsigned char>(source[length]) & 0xC0) == 0x80) --length;
  }
  std::memcpy(destination, source, length);
  destination[length] = '\0';
  return length;
}

}  // namespace

bool NoteOutbox::parse(const char* json, const size_t length) {
  count = 0;
  if (json == nullptr || length == 0) return true;
  JsonDocument doc;
  if (deserializeJson(doc, json, length, DeserializationOption::NestingLimit(3))) return false;
  for (JsonObject item : doc["notes"].as<JsonArray>()) {
    if (count >= MAX_OUTBOX_NOTES) break;
    const char* id = item["id"] | "";
    const char* kind = item["kind"] | "";
    const uint32_t created = item["createdAtEpoch"] | 0u;
    if (!isHexId(id) || created == 0) continue;
    const bool highlight = std::strcmp(kind, "highlight") == 0;
    if (!highlight && std::strcmp(kind, "note") != 0) continue;
    OutboxNote& note = notes[count];
    if (copyTrimmed(note.text, sizeof(note.text), item["text"] | "") == 0) continue;
    copyTrimmed(note.source, sizeof(note.source), item["source"] | "");
    std::memcpy(note.id, id, NOTE_ID_HEX + 1);
    note.kind = highlight ? NoteKind::Highlight : NoteKind::Note;
    note.createdAtEpoch = created;
    ++count;
  }
  return true;
}

bool NoteOutbox::add(const NoteKind kind, const char* text, const char* source, const uint32_t createdAtEpoch,
                     const uint64_t randomId) {
  if (full() || createdAtEpoch == 0) return false;
  OutboxNote& note = notes[count];
  note = OutboxNote{};
  if (copyTrimmed(note.text, sizeof(note.text), text) == 0) return false;
  copyTrimmed(note.source, sizeof(note.source), source);
  std::snprintf(note.id, sizeof(note.id), "%016" PRIx64, randomId);
  note.kind = kind;
  note.createdAtEpoch = createdAtEpoch;
  ++count;
  return true;
}

size_t NoteOutbox::serialize(char* destination, const size_t capacity) const {
  if (destination == nullptr || capacity == 0) return 0;
  JsonDocument doc;
  JsonArray list = doc["notes"].to<JsonArray>();
  for (uint8_t index = 0; index < count; ++index) {
    const OutboxNote& note = notes[index];
    JsonObject item = list.add<JsonObject>();
    item["id"] = note.id;
    item["kind"] = note.kind == NoteKind::Highlight ? "highlight" : "note";
    item["text"] = note.text;
    if (note.source[0] != '\0') item["source"] = note.source;
    item["createdAtEpoch"] = note.createdAtEpoch;
  }
  if (doc.overflowed() || measureJson(doc) >= capacity) return 0;
  return serializeJson(doc, destination, capacity);
}

}  // namespace pocket
