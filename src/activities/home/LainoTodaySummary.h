#pragma once

#include <cstdint>

namespace laino {

// A few hundred bytes describing today, read from the Pocket caches on SD.
// Shared by Laino Home and the Laino sleep screen; the expanded snapshot and
// manifest are released before this returns.
struct TodaySummary {
  static constexpr uint8_t MAX_PRIORITIES = 3;
  static constexpr uint8_t MAX_APPS = 6;
  struct AppLine {
    char id[17]{};
    char label[25]{};
    char summary[97]{};
    char top[97]{};       // first item, e.g. the most urgent renewal
    uint8_t urgency = 0;  // 1 = soon, 2 = now
  };
  bool synced = false;
  uint64_t generatedAtEpoch = 0;
  uint64_t refreshAfterEpoch = 0;  // Hari's hint for the next sync
  char next[73]{};
  uint64_t nextStartsAtEpoch = 0;  // 0 when unknown or all-day
  char nextDetail[97]{};
  char priorities[MAX_PRIORITIES][73]{};
  uint8_t priorityCount = 0;
  uint32_t agenda = 0;
  uint32_t tasks = 0;
  uint32_t waiting = 0;
  uint32_t owe = 0;
  uint8_t readingsLocal = 0;
  uint8_t readingsMissing = 0;
  bool hasReadings = false;
  AppLine apps[MAX_APPS]{};
  uint8_t appCount = 0;
};

void loadTodaySummary(TodaySummary& summary);

}  // namespace laino
