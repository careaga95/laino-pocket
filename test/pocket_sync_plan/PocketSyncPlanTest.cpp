#include <gtest/gtest.h>

#include "PocketSyncPlan.h"

using pocket::ReadingItemState;
using pocket::SyncPlan;
using pocket::SyncStepKind;
using pocket::SyncStepOutcome;

namespace {

ReadingItemState item(bool downloaded, uint8_t percent = 0, bool receiptSent = false) {
  return ReadingItemState{downloaded, percent, receiptSent};
}

}  // namespace

TEST(PocketSyncPlan, FullSyncRunsSnapshotThenManifestThenReadingWork) {
  SyncPlan plan;
  plan.startFull();
  EXPECT_EQ(plan.current().kind, SyncStepKind::Snapshot);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Manifest);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Apps);

  const ReadingItemState items[] = {item(false), item(true, 100), item(true, 40), item(false)};
  plan.planReadingWork(items, 4);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Apps);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  ASSERT_EQ(plan.current().kind, SyncStepKind::Download);
  EXPECT_EQ(plan.current().itemIndex, 0);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  ASSERT_EQ(plan.current().kind, SyncStepKind::Download);
  EXPECT_EQ(plan.current().itemIndex, 3);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  ASSERT_EQ(plan.current().kind, SyncStepKind::ReadReceipt);
  EXPECT_EQ(plan.current().itemIndex, 1);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_FALSE(plan.active());
  EXPECT_EQ(plan.failedSteps(), 0);
}

TEST(PocketSyncPlan, DownloadsAreBoundedPerSyncNewestFirst) {
  SyncPlan plan;
  plan.startReadings();
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  ReadingItemState items[8];
  plan.planReadingWork(items, 8);
  for (uint8_t expected = 0; expected < pocket::MAX_SYNC_DOWNLOADS; ++expected) {
    ASSERT_EQ(plan.current().kind, SyncStepKind::Download);
    EXPECT_EQ(plan.current().itemIndex, expected);
    plan.finishCurrent(SyncStepOutcome::Succeeded);
  }
  EXPECT_FALSE(plan.active());
}

TEST(PocketSyncPlan, ReceiptsOnlyForFinishedDownloadedUnsentItems) {
  SyncPlan plan;
  plan.startReadings();
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  const ReadingItemState items[] = {item(true, 97), item(true, 98), item(true, 100, true), item(false, 100),
                                    item(true, 255)};
  plan.planReadingWork(items, 5);
  ASSERT_EQ(plan.current().kind, SyncStepKind::Download);  // item 3 is not on the card
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  ASSERT_EQ(plan.current().kind, SyncStepKind::ReadReceipt);
  EXPECT_EQ(plan.current().itemIndex, 1);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_FALSE(plan.active());
}

TEST(PocketSyncPlan, SnapshotFailureStillRefreshesReadings) {
  SyncPlan plan;
  plan.startFull();
  plan.finishCurrent(SyncStepOutcome::Failed);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Manifest);
  EXPECT_EQ(plan.failedSteps(), 1);
}

TEST(PocketSyncPlan, ManifestFailureSkipsReadingWorkButKeepsApps) {
  SyncPlan plan;
  plan.startFull();
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  plan.finishCurrent(SyncStepOutcome::Failed);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Apps);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_FALSE(plan.active());
  const ReadingItemState items[] = {item(false)};
  plan.planReadingWork(items, 1);
  EXPECT_FALSE(plan.active());
}

TEST(PocketSyncPlan, ReadingWorkIsPlannedOncePerSync) {
  SyncPlan plan;
  plan.startReadings();
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  const ReadingItemState items[] = {item(false)};
  plan.planReadingWork(items, 1);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  plan.planReadingWork(items, 1);
  EXPECT_FALSE(plan.active());
}

TEST(PocketSyncPlan, StopAllAbandonsTheRestAndAFailedDownloadDoesNot) {
  SyncPlan plan;
  plan.startReadings();
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  const ReadingItemState items[] = {item(false), item(false), item(true, 100)};
  plan.planReadingWork(items, 3);
  plan.finishCurrent(SyncStepOutcome::Failed);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Download);
  EXPECT_EQ(plan.current().itemIndex, 1);
  plan.finishCurrent(SyncStepOutcome::StopAll);
  EXPECT_FALSE(plan.active());
  EXPECT_EQ(plan.failedSteps(), 2);
}

TEST(PocketSyncPlan, SingleDownloadPlansNothingElse) {
  SyncPlan plan;
  plan.startDownload(4);
  ASSERT_EQ(plan.current().kind, SyncStepKind::Download);
  EXPECT_EQ(plan.current().itemIndex, 4);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  const ReadingItemState items[] = {item(false)};
  plan.planReadingWork(items, 1);
  EXPECT_FALSE(plan.active());
}

TEST(PocketSyncPlan, FullSyncSendsWaitingNotesAfterApps) {
  SyncPlan plan;
  plan.startFull(true);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Apps);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_EQ(plan.current().kind, SyncStepKind::Notes);
  plan.finishCurrent(SyncStepOutcome::Failed);
  EXPECT_FALSE(plan.active());
  EXPECT_EQ(plan.failedSteps(), 1);

  plan.startFull(false);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  plan.finishCurrent(SyncStepOutcome::Succeeded);
  EXPECT_FALSE(plan.active());
}
