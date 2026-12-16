#include "LainoTodaySummary.h"

#include <Logging.h>
#include <Memory.h>

#include <cstdio>

#include "activities/pocket/PocketAppsCache.h"
#include "activities/pocket/PocketReadingCache.h"
#include "activities/pocket/PocketReadingDownload.h"
#include "activities/pocket/PocketSdCacheStorage.h"
#include "activities/pocket/PocketSnapshotCache.h"

namespace laino {
namespace {

void copyText(char* destination, const size_t capacity, const char* source) {
  std::snprintf(destination, capacity, "%s", source == nullptr ? "" : source);
}

}  // namespace

void loadTodaySummary(TodaySummary& summary) {
  summary = {};
  pocket::PocketSdCacheStorage storage;
  {
    auto snapshot = makeUniqueNoThrow<pocket::PocketSnapshot>();
    pocket::PocketSnapshotCache cache{storage};
    if (!snapshot) {
      LOG_ERR("LAINO", "OOM: snapshot summary");
    } else if (cache.loadBest(*snapshot).result == pocket::CacheResult::Success && !snapshot->fixture) {
      summary.synced = true;
      summary.generatedAtEpoch = snapshot->generatedAtEpoch;
      summary.refreshAfterEpoch = snapshot->refreshAfterEpoch;
      if (const auto* next = snapshot->nextMeeting()) {
        copyText(summary.next, sizeof(summary.next), next->title);
        summary.nextStartsAtEpoch = snapshot->nextMeetingStartsAtEpoch;
        copyText(summary.nextDetail, sizeof(summary.nextDetail), next->subtitle);
      }
      for (uint8_t index = 0; index < TodaySummary::MAX_PRIORITIES; ++index) {
        const auto* priority = snapshot->priorityAt(index);
        if (priority == nullptr) break;
        copyText(summary.priorities[summary.priorityCount++], sizeof(summary.priorities[0]), priority->title);
      }
      for (size_t index = 0; index < snapshot->sectionCount; ++index) {
        const auto* section = snapshot->sectionAt(index);
        if (section == nullptr) continue;
        switch (section->id) {
          case pocket::SnapshotSectionId::Agenda:
            summary.agenda = section->total;
            break;
          case pocket::SnapshotSectionId::Tasks:
            summary.tasks = section->total;
            break;
          case pocket::SnapshotSectionId::Waiting:
            summary.waiting = section->total;
            break;
          case pocket::SnapshotSectionId::Owe:
            summary.owe = section->total;
            break;
        }
      }
    }
  }
  {
    pocket::AppsDocument apps;
    pocket::PocketAppsCache cache{storage};
    if (cache.loadBest(apps).result == pocket::CacheResult::Success) {
      for (uint8_t index = 0; index < apps.appCount && summary.appCount < TodaySummary::MAX_APPS; ++index) {
        auto& line = summary.apps[summary.appCount++];
        copyText(line.id, sizeof(line.id), apps.apps[index].id);
        copyText(line.label, sizeof(line.label), apps.apps[index].label);
        copyText(line.summary, sizeof(line.summary), apps.apps[index].summary);
        line.urgency = apps.apps[index].urgency;
        if (const auto* first = apps.itemAt(apps.apps[index], 0)) {
          std::snprintf(line.top, sizeof(line.top), "%s%s%s", first->title, first->subtitle[0] != '\0' ? " · " : "",
                        first->subtitle);
        }
      }
    }
  }
  pocket::ReadingManifest manifest;
  pocket::PocketReadingCache cache{storage};
  if (cache.loadBest(manifest).result != pocket::CacheResult::Success) return;
  summary.hasReadings = manifest.itemCount > 0;
  for (size_t index = 0; index < manifest.itemCount; ++index) {
    const auto* item = manifest.itemAt(index);
    if (item == nullptr) continue;
    if (pocket::isReadingDownloaded(*item))
      ++summary.readingsLocal;
    else
      ++summary.readingsMissing;
  }
}

}  // namespace laino
