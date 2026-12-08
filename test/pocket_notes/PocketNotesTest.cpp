#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "PocketNotes.h"

using pocket::NoteKind;
using pocket::NoteOutbox;

TEST(PocketNotes, AddsTrimsAndRoundTripsThroughTheStoredBody) {
  NoteOutbox outbox;
  ASSERT_TRUE(outbox.add(NoteKind::Note, "  Llamar a Ana  ", nullptr, 1784822700, 0xa1b2c3d4e5f60718ULL));
  ASSERT_TRUE(outbox.add(NoteKind::Highlight, "Una \"frase\"", "Libro", 1784822701, 1));
  char body[pocket::MAX_NOTES_OUTBOX_BYTES];
  const size_t length = outbox.serialize(body, sizeof(body));
  ASSERT_GT(length, 0u);
  EXPECT_NE(std::string(body).find("\"id\":\"a1b2c3d4e5f60718\""), std::string::npos);
  EXPECT_NE(std::string(body).find("\"text\":\"Llamar a Ana\""), std::string::npos);
  EXPECT_EQ(std::string(body).find("\"source\":\"\""), std::string::npos);

  NoteOutbox reread;
  ASSERT_TRUE(reread.parse(body, length));
  ASSERT_EQ(reread.size(), 2);
  EXPECT_STREQ(reread.at(1)->id, "0000000000000001");
  EXPECT_EQ(reread.at(1)->kind, NoteKind::Highlight);
  EXPECT_STREQ(reread.at(1)->text, "Una \"frase\"");
  EXPECT_STREQ(reread.at(1)->source, "Libro");
}

TEST(PocketNotes, RefusesEmptyTextAndStopsWhenFull) {
  NoteOutbox outbox;
  EXPECT_FALSE(outbox.add(NoteKind::Note, "   ", nullptr, 1, 1));
  for (uint8_t index = 0; index < pocket::MAX_OUTBOX_NOTES; ++index) {
    ASSERT_TRUE(outbox.add(NoteKind::Note, "x", nullptr, 1, index + 1));
  }
  EXPECT_TRUE(outbox.full());
  EXPECT_FALSE(outbox.add(NoteKind::Note, "y", nullptr, 1, 99));
}

TEST(PocketNotes, CutsLongTextAtAUtf8Boundary) {
  std::string text;
  while (text.size() < pocket::MAX_NOTE_TEXT_BYTES + 10) text += "ñ";
  NoteOutbox outbox;
  ASSERT_TRUE(outbox.add(NoteKind::Note, text.c_str(), nullptr, 1, 1));
  const size_t length = std::strlen(outbox.at(0)->text);
  EXPECT_LE(length, pocket::MAX_NOTE_TEXT_BYTES);
  EXPECT_EQ(length % 2, 0u);
}

TEST(PocketNotes, FullOutboxOfEscapedTextFitsTheUploadBuffer) {
  std::string text(pocket::MAX_NOTE_TEXT_BYTES, '"');
  NoteOutbox outbox;
  for (uint8_t index = 0; index < pocket::MAX_OUTBOX_NOTES; ++index) {
    ASSERT_TRUE(outbox.add(NoteKind::Highlight, text.c_str(), std::string(64, 'L').c_str(), 1784822700, index));
  }
  char body[pocket::MAX_NOTES_OUTBOX_BYTES];
  EXPECT_GT(outbox.serialize(body, sizeof(body)), 0u);
}

TEST(PocketNotes, ParseSkipsMalformedNotesAndRejectsBrokenJson) {
  NoteOutbox outbox;
  const char json[] =
      "{\"notes\":[{\"id\":\"XYZ\",\"kind\":\"note\",\"text\":\"a\",\"createdAtEpoch\":1},"
      "{\"id\":\"00000000000000aa\",\"kind\":\"other\",\"text\":\"a\",\"createdAtEpoch\":1},"
      "{\"id\":\"00000000000000ab\",\"kind\":\"note\",\"text\":\"ok\",\"createdAtEpoch\":5}]}";
  ASSERT_TRUE(outbox.parse(json, sizeof(json) - 1));
  ASSERT_EQ(outbox.size(), 1);
  EXPECT_STREQ(outbox.at(0)->text, "ok");
  EXPECT_FALSE(outbox.parse("{nope", 5));
}
