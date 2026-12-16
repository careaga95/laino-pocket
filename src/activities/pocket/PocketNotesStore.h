#pragma once

#include <cstddef>
#include <cstdint>

#include "PocketNotes.h"

namespace pocket {

// SD side of the notes outbox (PocketNotes.h). Callers run on the UI loop, and a
// sync never overlaps writing a note, so load-modify-save needs no lock.

// Notes waiting for the next sync; 0 when there is no outbox.
uint8_t pendingNoteCount();
// Adds one note to the outbox. False when it is full, the text is empty, or SD fails.
bool queueNote(NoteKind kind, const char* text, const char* source);
// Copies the stored upload body; 0 when there is nothing to send.
size_t loadNotesBody(char* destination, size_t capacity);
// After Hari accepted the upload.
void clearNotes();

}  // namespace pocket
