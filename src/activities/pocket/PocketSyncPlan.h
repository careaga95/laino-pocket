#pragma once

#include <cstddef>
#include <cstdint>

#include "PocketReading.h"

namespace pocket {

// One Pocket sync, as an ordered list of network steps the activity runs one at a time on its
// worker: the snapshot, the reading manifest, then the EPUBs the manifest lists but the SD card
// lacks, then read receipts for finished items. Pure state so it is host-testable; the activity
// owns the workers and only asks the plan what comes next.

enum class SyncStepKind : uint8_t { None, Snapshot, Manifest, Apps, Notes, Download, ReadReceipt };

struct SyncStep {
  SyncStepKind kind = SyncStepKind::None;
  uint8_t itemIndex = 0;  // index in the stored manifest for Download and ReadReceipt
};

enum class SyncStepOutcome : uint8_t {
  Succeeded,
  Failed,   // this step failed; later independent steps still run
  StopAll,  // offline, unauthorized, revoked or cancelled: nothing else can succeed
};

// Each EPUB can be up to 8 MiB; three per sync bounds a sync to a few minutes of Wi-Fi.
inline constexpr uint8_t MAX_SYNC_DOWNLOADS = 3;
// A book counts as finished, and earns a read receipt, at 98 % or more.
inline constexpr uint8_t READ_RECEIPT_PERCENT = 98;

struct ReadingItemState {
  bool downloaded = false;
  uint8_t progressPercent = 0;
  bool receiptSent = false;
};

class SyncPlan {
 public:
  // Snapshot, manifest, apps, then the notes outbox when it has notes; downloads and receipts
  // are added once the manifest is stored.
  void startFull(bool sendNotes = false);
  // Manifest only (the Reading list's own refresh); downloads and receipts follow the same way.
  void startReadings();
  // A single download the user asked for from the Reading list.
  void startDownload(uint8_t itemIndex);

  // Called once the manifest step succeeded and the manifest is stored, with one state per item.
  // Downloads and receipts are appended after any step still queued (such as Apps).
  // Does nothing after a failed manifest, a single download, or a second call.
  void planReadingWork(const ReadingItemState* items, size_t count);

  [[nodiscard]] SyncStep current() const;
  [[nodiscard]] bool active() const { return current().kind != SyncStepKind::None; }
  [[nodiscard]] uint8_t failedSteps() const { return failed; }

  void finishCurrent(SyncStepOutcome outcome);
  void clear();

 private:
  static constexpr size_t CAPACITY = 4 + MAX_SYNC_DOWNLOADS + MAX_READING_ITEMS;
  SyncStep steps[CAPACITY]{};
  uint8_t count = 0;
  uint8_t position = 0;
  uint8_t failed = 0;
  bool readingWorkPlanned = false;
  bool manifestStored = false;

  void push(SyncStepKind kind, uint8_t itemIndex = 0);
};

}  // namespace pocket
