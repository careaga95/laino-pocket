#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace pocket {

// Laino apps document (GET /api/device/pocket/v1/apps): one short summary per
// Laino app that Hari reads for this device (Lotu, Diru, ...). Separate from
// the snapshot so a new app never changes the snapshot contract.
inline constexpr unsigned APPS_PROTOCOL_VERSION = 1;
inline constexpr size_t MAX_APPS_JSON_BYTES = 8192;
inline constexpr size_t MAX_APPS = 6;
inline constexpr size_t MAX_APP_ITEMS = 8;
inline constexpr size_t MAX_APP_ID_BYTES = 16;
inline constexpr size_t MAX_APP_LABEL_BYTES = 24;
inline constexpr size_t MAX_APP_SUMMARY_BYTES = 96;
inline constexpr size_t MAX_APP_ITEM_TITLE_BYTES = 72;
inline constexpr size_t MAX_APP_ITEM_SUBTITLE_BYTES = 96;

struct AppItem {
  char title[MAX_APP_ITEM_TITLE_BYTES + 1]{};
  char subtitle[MAX_APP_ITEM_SUBTITLE_BYTES + 1]{};
};

struct AppEntry {
  char id[MAX_APP_ID_BYTES + 1]{};
  char label[MAX_APP_LABEL_BYTES + 1]{};
  char summary[MAX_APP_SUMMARY_BYTES + 1]{};
  uint8_t firstItem = 0;
  uint8_t itemCount = 0;
  uint8_t urgency = 0;  // optional: 1 = soon, 2 = now; Hari lists the most urgent first
};

struct AppsDocument {
  uint64_t generatedAtEpoch = 0;
  AppEntry apps[MAX_APPS]{};
  uint8_t appCount = 0;
  std::unique_ptr<AppItem[]> items;
  uint8_t itemCount = 0;

  [[nodiscard]] const AppEntry* appAt(const size_t index) const { return index < appCount ? &apps[index] : nullptr; }
  [[nodiscard]] const AppItem* itemAt(const AppEntry& app, const size_t index) const {
    return items && index < app.itemCount && app.firstItem + index < itemCount ? &items[app.firstItem + index]
                                                                               : nullptr;
  }
};

enum class AppsParseResult : uint8_t {
  Success,
  EmptyInput,
  DocumentTooLarge,
  MalformedJson,
  UnsupportedProtocolVersion,
  MissingRequiredField,
  WrongFieldType,
  TooManyApps,
  TooManyItems,
  TextTooLong,
  InvalidValue,
  DuplicateApp,
  OutOfMemory,
};

AppsParseResult parseAppsDocument(const char* json, size_t jsonLength, AppsDocument& destination);
AppsParseResult validateAppsDocument(const char* json, size_t jsonLength);
const char* appsParseResultName(AppsParseResult result);

}  // namespace pocket
