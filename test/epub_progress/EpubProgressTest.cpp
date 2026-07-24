#include <gtest/gtest.h>

#include "EpubProgress.h"

TEST(EpubProgressTest, DecodesLegacyFourBytePosition) {
  const uint8_t data[] = {2, 0, 7, 0};
  EpubProgress::Record progress;

  ASSERT_TRUE(EpubProgress::decode(data, sizeof(data), progress));
  EXPECT_EQ(progress.spineIndex, 2);
  EXPECT_EQ(progress.pageNumber, 7);
  EXPECT_FALSE(progress.hasPageCount);
  EXPECT_FALSE(progress.hasPercent);
}

TEST(EpubProgressTest, DecodesLegacySixBytePositionAndPageCount) {
  const uint8_t data[] = {3, 0, 9, 0, 20, 0};
  EpubProgress::Record progress;

  ASSERT_TRUE(EpubProgress::decode(data, sizeof(data), progress));
  EXPECT_EQ(progress.spineIndex, 3);
  EXPECT_EQ(progress.pageNumber, 9);
  EXPECT_EQ(progress.pageCount, 20);
  EXPECT_TRUE(progress.hasPageCount);
  EXPECT_FALSE(progress.hasPercent);
}

TEST(EpubProgressTest, RoundTripsCurrentProgressWithoutFloatingPoint) {
  EpubProgress::Record expected;
  expected.spineIndex = 4;
  expected.pageNumber = 11;
  expected.pageCount = 30;
  expected.percentBasisPoints = 3764;
  expected.hasPageCount = true;
  expected.hasPercent = true;
  uint8_t data[EpubProgress::CURRENT_BYTES];
  EpubProgress::encode(expected, data);

  EpubProgress::Record actual;
  ASSERT_TRUE(EpubProgress::decode(data, sizeof(data), actual));
  EXPECT_EQ(actual.spineIndex, expected.spineIndex);
  EXPECT_EQ(actual.pageNumber, expected.pageNumber);
  EXPECT_EQ(actual.pageCount, expected.pageCount);
  EXPECT_EQ(actual.percentBasisPoints, expected.percentBasisPoints);
  EXPECT_EQ(EpubProgress::wholePercent(actual.percentBasisPoints), 38);
  EXPECT_TRUE(actual.hasPageCount);
  EXPECT_TRUE(actual.hasPercent);
}

TEST(EpubProgressTest, RejectsTruncatedAndInvalidCurrentRecords) {
  EpubProgress::Record progress;
  const uint8_t truncated[] = {1, 0, 2, 0, 3};
  EXPECT_FALSE(EpubProgress::decode(truncated, sizeof(truncated), progress));

  const uint8_t invalidPercent[] = {1, 0, 2, 0, 3, 0, 0x11, 0x27};
  EXPECT_FALSE(EpubProgress::decode(invalidPercent, sizeof(invalidPercent), progress));
}
