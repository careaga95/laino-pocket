#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <string>

#include "PocketReadReceipts.h"

using pocket::ReadReceiptLedger;

namespace {

std::string uuid(int index) {
  char value[pocket::MAX_READING_ID_BYTES + 1];
  std::snprintf(value, sizeof(value), "123e4567-e89b-42d3-a456-4266141740%02d", index);
  return value;
}

pocket::ReadingManifest manifestWith(std::initializer_list<int> indices) {
  pocket::ReadingManifest manifest;
  manifest.items = std::make_unique<pocket::ReadingItem[]>(pocket::MAX_READING_ITEMS);
  for (const int index : indices) {
    std::snprintf(manifest.items[manifest.itemCount].id, sizeof(manifest.items[0].id), "%s", uuid(index).c_str());
    ++manifest.itemCount;
  }
  return manifest;
}

}  // namespace

TEST(PocketReadReceipts, RoundTripsThroughText) {
  ReadReceiptLedger ledger;
  EXPECT_TRUE(ledger.add(uuid(1).c_str()));
  EXPECT_TRUE(ledger.add(uuid(2).c_str()));
  EXPECT_TRUE(ledger.add(uuid(1).c_str()));
  EXPECT_EQ(ledger.size(), 2);

  char text[pocket::READ_RECEIPTS_FILE_BYTES + 1];
  size_t length = 0;
  ASSERT_TRUE(ledger.serialize(text, sizeof(text), length));
  ReadReceiptLedger loaded;
  loaded.parse(text, length);
  EXPECT_EQ(loaded.size(), 2);
  EXPECT_TRUE(loaded.contains(uuid(1).c_str()));
  EXPECT_TRUE(loaded.contains(uuid(2).c_str()));
  EXPECT_FALSE(loaded.contains(uuid(3).c_str()));
}

TEST(PocketReadReceipts, IgnoresMalformedLinesAndRejectsBadIds) {
  const std::string text = "not-a-uuid\n" + uuid(4) + "\n" + uuid(4) + "\n\n" + uuid(5);
  ReadReceiptLedger ledger;
  ledger.parse(text.data(), text.size());
  EXPECT_EQ(ledger.size(), 2);
  EXPECT_FALSE(ledger.add("../../etc/passwd"));
  EXPECT_FALSE(ledger.add(nullptr));
}

TEST(PocketReadReceipts, KeepsOnlyIdsStillInTheManifest) {
  ReadReceiptLedger ledger;
  ledger.add(uuid(1).c_str());
  ledger.add(uuid(2).c_str());
  ledger.add(uuid(3).c_str());
  ledger.retainOnly(manifestWith({3, 1}));
  EXPECT_EQ(ledger.size(), 2);
  EXPECT_TRUE(ledger.contains(uuid(1).c_str()));
  EXPECT_FALSE(ledger.contains(uuid(2).c_str()));
  EXPECT_TRUE(ledger.contains(uuid(3).c_str()));
}

TEST(PocketReadReceipts, StaysBoundedDroppingTheOldest) {
  ReadReceiptLedger ledger;
  for (int index = 0; index < static_cast<int>(pocket::MAX_READING_ITEMS) + 2; ++index) {
    ASSERT_TRUE(ledger.add(uuid(index).c_str()));
  }
  EXPECT_EQ(ledger.size(), pocket::MAX_READING_ITEMS);
  EXPECT_FALSE(ledger.contains(uuid(0).c_str()));
  EXPECT_FALSE(ledger.contains(uuid(1).c_str()));
  EXPECT_TRUE(ledger.contains(uuid(static_cast<int>(pocket::MAX_READING_ITEMS) + 1).c_str()));

  char small[8];
  size_t length = 99;
  EXPECT_FALSE(ledger.serialize(small, sizeof(small), length));
  EXPECT_EQ(length, 0U);
}
