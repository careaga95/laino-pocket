#pragma once

#include <cstddef>
#include <cstdint>

namespace pocket {

// Quick notes and highlights written on the device, waiting for the next sync to
// reach Hari's Notebook (POST /api/device/pocket/v1/notes, the device's only write).
// The SD file holds the upload body itself, so a sync sends it as stored and deletes
// it once Hari accepts it. Pure parsing and serialization; file I/O in the activity.
inline constexpr char NOTES_OUTBOX_PATH[] = "/Hari/Notes/outbox.json";
inline constexpr uint8_t MAX_OUTBOX_NOTES = 8;
inline constexpr size_t MAX_NOTE_TEXT_BYTES = 400;
inline constexpr size_t MAX_NOTE_SOURCE_BYTES = 64;
inline constexpr size_t NOTE_ID_HEX = 16;
// Eight full notes of escaped text still fit the 8 KiB worker buffer.
inline constexpr size_t MAX_NOTES_OUTBOX_BYTES = 8192;

enum class NoteKind : uint8_t { Note, Highlight };

struct OutboxNote {
  char id[NOTE_ID_HEX + 1]{};
  NoteKind kind = NoteKind::Note;
  char text[MAX_NOTE_TEXT_BYTES + 1]{};
  char source[MAX_NOTE_SOURCE_BYTES + 1]{};
  uint32_t createdAtEpoch = 0;
};

class NoteOutbox {
 public:
  // Accepts the stored upload body; ignores malformed notes. False only for unreadable JSON.
  bool parse(const char* json, size_t length);
  // Trims and cuts text and source at a UTF-8 boundary. False when full or the text is empty.
  bool add(NoteKind kind, const char* text, const char* source, uint32_t createdAtEpoch, uint64_t randomId);
  // Writes {"notes":[...]} and a NUL; 0 when it does not fit.
  size_t serialize(char* destination, size_t capacity) const;
  [[nodiscard]] uint8_t size() const { return count; }
  [[nodiscard]] bool full() const { return count >= MAX_OUTBOX_NOTES; }
  [[nodiscard]] const OutboxNote* at(uint8_t index) const { return index < count ? &notes[index] : nullptr; }

 private:
  OutboxNote notes[MAX_OUTBOX_NOTES]{};
  uint8_t count = 0;
};

}  // namespace pocket
