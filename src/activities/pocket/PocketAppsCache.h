#pragma once

#include "PocketApps.h"
#include "PocketBundleCache.h"

namespace pocket {

inline constexpr char APPS_SLOT_A_PATH[] = "/laino/pocket/apps-a.bin";
inline constexpr char APPS_SLOT_B_PATH[] = "/laino/pocket/apps-b.bin";

class PocketAppsCache final {
  PocketCacheStorage& storage;

  CacheOutcome inspect(CacheSlot slot, char* jsonBuffer, size_t jsonCapacity, size_t* payloadLength = nullptr);

 public:
  explicit PocketAppsCache(PocketCacheStorage& storage) : storage(storage) {}

  CacheOutcome loadBest(AppsDocument& destination);
  CacheOutcome store(const char* json, size_t jsonLength);
};

}  // namespace pocket
