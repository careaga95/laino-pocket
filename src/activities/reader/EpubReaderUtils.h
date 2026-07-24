#pragma once

#include <Epub.h>
#include <Logging.h>

#include "EpubProgress.h"
#include "ProgressFile.h"

namespace EpubReaderUtils {

// Persists reader progress for an EPUB to its cache directory. A non-negative
// normalizedOverride preserves an exact progress value imported from another
// reader when its local page count is not available. Returns true on success.
inline bool saveProgress(const Epub& epub, int spineIndex, int pageNumber, int pageCount,
                         float normalizedOverride = -1.0f) {
  if (spineIndex < 0 || spineIndex > 0xFFFF || pageNumber < 0 || pageNumber > 0xFFFF || pageCount < 0 ||
      pageCount > 0xFFFF) {
    LOG_ERR("ERS", "Progress values out of range: spine=%d page=%d count=%d", spineIndex, pageNumber, pageCount);
    return false;
  }
  float normalized = normalizedOverride;
  if (normalized < 0.0f) {
    float intraChapter = 0.0f;
    if (pageCount > 0) {
      const int completedPages = pageNumber < pageCount ? pageNumber + 1 : pageCount;
      intraChapter = static_cast<float>(completedPages) / static_cast<float>(pageCount);
    }
    normalized = epub.calculateProgress(spineIndex, intraChapter);
  }
  if (!(normalized >= 0.0f)) normalized = 0.0f;
  if (normalized > 1.0f) normalized = 1.0f;

  EpubProgress::Record progress;
  progress.spineIndex = static_cast<uint16_t>(spineIndex);
  progress.pageNumber = static_cast<uint16_t>(pageNumber);
  progress.pageCount = static_cast<uint16_t>(pageCount);
  progress.percentBasisPoints = static_cast<uint16_t>(normalized * EpubProgress::MAX_BASIS_POINTS + 0.5f);
  progress.hasPageCount = true;
  progress.hasPercent = true;
  uint8_t data[EpubProgress::CURRENT_BYTES];
  EpubProgress::encode(progress, data);
  if (!ProgressFile::writeAtomic(epub.getCachePath(), data, sizeof(data))) {
    return false;
  }
  LOG_DBG("ERS", "Progress saved: spine=%d page=%d percent=%u", spineIndex, pageNumber,
          static_cast<unsigned>(EpubProgress::wholePercent(progress.percentBasisPoints)));
  return true;
}

}  // namespace EpubReaderUtils
