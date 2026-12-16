#include "PocketSyncPlan.h"

namespace pocket {

void SyncPlan::clear() {
  count = 0;
  position = 0;
  failed = 0;
  readingWorkPlanned = false;
  manifestStored = false;
}

void SyncPlan::push(const SyncStepKind kind, const uint8_t itemIndex) {
  if (count >= CAPACITY) return;
  steps[count++] = SyncStep{kind, itemIndex};
}

void SyncPlan::startFull(const bool sendNotes) {
  clear();
  push(SyncStepKind::Snapshot);
  push(SyncStepKind::Manifest);
  push(SyncStepKind::Apps);
  if (sendNotes) push(SyncStepKind::Notes);
}

void SyncPlan::startReadings() {
  clear();
  push(SyncStepKind::Manifest);
}

void SyncPlan::startDownload(const uint8_t itemIndex) {
  clear();
  readingWorkPlanned = true;
  if (itemIndex < MAX_READING_ITEMS) push(SyncStepKind::Download, itemIndex);
}

SyncStep SyncPlan::current() const { return position < count ? steps[position] : SyncStep{}; }

void SyncPlan::planReadingWork(const ReadingItemState* items, const size_t itemCount) {
  if (!manifestStored || readingWorkPlanned) return;
  readingWorkPlanned = true;
  if (items == nullptr) return;
  // The manifest is newest first, so the newest missing items download first.
  uint8_t downloads = 0;
  for (size_t index = 0; index < itemCount && index < MAX_READING_ITEMS && downloads < MAX_SYNC_DOWNLOADS; ++index) {
    if (!items[index].downloaded) {
      push(SyncStepKind::Download, static_cast<uint8_t>(index));
      ++downloads;
    }
  }
  for (size_t index = 0; index < itemCount && index < MAX_READING_ITEMS; ++index) {
    const ReadingItemState& item = items[index];
    if (item.downloaded && !item.receiptSent && item.progressPercent >= READ_RECEIPT_PERCENT &&
        item.progressPercent <= 100) {
      push(SyncStepKind::ReadReceipt, static_cast<uint8_t>(index));
    }
  }
}

void SyncPlan::finishCurrent(const SyncStepOutcome outcome) {
  if (position >= count) return;
  if (steps[position].kind == SyncStepKind::Manifest && outcome == SyncStepOutcome::Succeeded) manifestStored = true;
  if (outcome == SyncStepOutcome::StopAll) {
    ++failed;
    position = count;
    return;
  }
  // A failed step skips only itself; without a stored manifest no reading work gets planned.
  if (outcome == SyncStepOutcome::Failed) ++failed;
  ++position;
}

}  // namespace pocket
