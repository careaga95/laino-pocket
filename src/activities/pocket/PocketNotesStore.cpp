#include "PocketNotesStore.h"

#include <HalClock.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <esp_random.h>

#include <ctime>

namespace pocket {
namespace {

constexpr char NOTES_DIRECTORY[] = "/Hari/Notes";

// ~3.9 KB outbox plus an 8 KB text buffer: heap, never the loop task's stack.
bool loadOutbox(NoteOutbox& outbox, char* text) {
  if (!Storage.exists(NOTES_OUTBOX_PATH)) return true;
  const size_t length = Storage.readFileToBuffer(NOTES_OUTBOX_PATH, text, MAX_NOTES_OUTBOX_BYTES);
  return outbox.parse(text, length);
}

uint32_t noteEpoch() {
  time_t now = 0;
  // Unknown time is sent as 1; Hari then dates the note when it arrives.
  constexpr time_t EARLIEST_PLAUSIBLE_UTC = 1704067200;  // 2024-01-01
  if (!halClock.utcEpoch(now) || now < EARLIEST_PLAUSIBLE_UTC) return 1;
  return static_cast<uint32_t>(now);
}

}  // namespace

uint8_t pendingNoteCount() {
  if (!Storage.exists(NOTES_OUTBOX_PATH)) return 0;
  auto outbox = makeUniqueNoThrow<NoteOutbox>();
  auto text = makeUniqueNoThrow<char[]>(MAX_NOTES_OUTBOX_BYTES);
  if (!outbox || !text || !loadOutbox(*outbox, text.get())) return 0;
  return outbox->size();
}

bool queueNote(const NoteKind kind, const char* text, const char* source) {
  auto outbox = makeUniqueNoThrow<NoteOutbox>();
  auto buffer = makeUniqueNoThrow<char[]>(MAX_NOTES_OUTBOX_BYTES);
  if (!outbox || !buffer) {
    LOG_ERR("PKT", "OOM: notes outbox");
    return false;
  }
  // An unreadable outbox is replaced rather than blocking every new note.
  if (!loadOutbox(*outbox, buffer.get())) LOG_ERR("PKT", "Notes outbox unreadable; starting over");
  const uint64_t id = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
  if (!outbox->add(kind, text, source, noteEpoch(), id)) return false;
  const size_t length = outbox->serialize(buffer.get(), MAX_NOTES_OUTBOX_BYTES);
  if (length == 0 || !Storage.ensureDirectoryExists(NOTES_DIRECTORY)) return false;
  HalFile file;
  if (!Storage.openFileForWrite("PKT", NOTES_OUTBOX_PATH, file)) return false;
  const bool written = file.write(reinterpret_cast<const uint8_t*>(buffer.get()), length) == length;
  file.flush();
  file.close();
  if (!written) LOG_ERR("PKT", "Notes outbox short write");
  return written;
}

size_t loadNotesBody(char* destination, const size_t capacity) {
  if (destination == nullptr || capacity == 0 || !Storage.exists(NOTES_OUTBOX_PATH)) return 0;
  const size_t length = Storage.readFileToBuffer(NOTES_OUTBOX_PATH, destination, capacity);
  return length < capacity ? length : 0;
}

void clearNotes() {
  if (Storage.exists(NOTES_OUTBOX_PATH)) Storage.remove(NOTES_OUTBOX_PATH);
}

}  // namespace pocket
