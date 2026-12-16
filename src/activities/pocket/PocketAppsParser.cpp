#include <ArduinoJson.h>

#include <cstring>
#include <new>
#include <utility>

#include "PocketApps.h"

namespace pocket {
namespace {

template <size_t Capacity>
AppsParseResult copyText(JsonVariantConst value, char (&destination)[Capacity], const bool required = true) {
  if (value.isNull()) return required ? AppsParseResult::MissingRequiredField : AppsParseResult::Success;
  if (!value.is<const char*>()) return AppsParseResult::WrongFieldType;
  const char* source = value.as<const char*>();
  const size_t length = std::strlen(source);
  if (length >= Capacity) return AppsParseResult::TextTooLong;
  if (required && length == 0) return AppsParseResult::InvalidValue;
  for (size_t index = 0; index < length; ++index) {
    const auto c = static_cast<uint8_t>(source[index]);
    if (c < 0x20 || c == 0x7f) return AppsParseResult::InvalidValue;
  }
  std::memcpy(destination, source, length + 1);
  return AppsParseResult::Success;
}

bool isAppId(const char* value) {
  const size_t length = std::strlen(value);
  if (length == 0) return false;
  for (size_t index = 0; index < length; ++index) {
    const char c = value[index];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  }
  return true;
}

}  // namespace

AppsParseResult parseAppsDocument(const char* json, const size_t jsonLength, AppsDocument& destination) {
  if (json == nullptr || jsonLength == 0) return AppsParseResult::EmptyInput;
  if (jsonLength > MAX_APPS_JSON_BYTES) return AppsParseResult::DocumentTooLarge;
  JsonDocument document;
  if (deserializeJson(document, json, jsonLength)) return AppsParseResult::MalformedJson;
  JsonObjectConst root = document.as<JsonObjectConst>();
  if (root.isNull()) return AppsParseResult::WrongFieldType;
  if (!root["protocolVersion"].is<unsigned>()) return AppsParseResult::MissingRequiredField;
  if (root["protocolVersion"].as<unsigned>() != APPS_PROTOCOL_VERSION) {
    return AppsParseResult::UnsupportedProtocolVersion;
  }
  if (!root["generatedAtEpoch"].is<uint64_t>()) return AppsParseResult::MissingRequiredField;
  if (!root["apps"].is<JsonArrayConst>()) return AppsParseResult::MissingRequiredField;
  JsonArrayConst apps = root["apps"].as<JsonArrayConst>();
  if (apps.size() > MAX_APPS) return AppsParseResult::TooManyApps;

  size_t totalItems = 0;
  for (JsonVariantConst app : apps) {
    if (!app.is<JsonObjectConst>()) return AppsParseResult::WrongFieldType;
    JsonVariantConst items = app["items"];
    if (items.isNull()) continue;
    if (!items.is<JsonArrayConst>()) return AppsParseResult::WrongFieldType;
    if (items.size() > MAX_APP_ITEMS) return AppsParseResult::TooManyItems;
    totalItems += items.size();
  }

  AppsDocument parsed;
  parsed.generatedAtEpoch = root["generatedAtEpoch"].as<uint64_t>();
  if (parsed.generatedAtEpoch == 0) return AppsParseResult::InvalidValue;
  if (totalItems > 0) {
    parsed.items.reset(new (std::nothrow) AppItem[totalItems]);
    if (!parsed.items) return AppsParseResult::OutOfMemory;
  }
  for (JsonVariantConst value : apps) {
    JsonObjectConst source = value.as<JsonObjectConst>();
    AppEntry& app = parsed.apps[parsed.appCount];
    AppsParseResult result = copyText(source["id"], app.id);
    if (result != AppsParseResult::Success) return result;
    if (!isAppId(app.id)) return AppsParseResult::InvalidValue;
    for (uint8_t previous = 0; previous < parsed.appCount; ++previous) {
      if (std::strcmp(parsed.apps[previous].id, app.id) == 0) return AppsParseResult::DuplicateApp;
    }
    result = copyText(source["label"], app.label);
    if (result != AppsParseResult::Success) return result;
    result = copyText(source["summary"], app.summary, false);
    if (result != AppsParseResult::Success) return result;
    // Optional and newer than the protocol: anything but 0-2 reads as 0.
    const JsonVariantConst urgency = source["urgency"];
    app.urgency = urgency.is<unsigned>() && urgency.as<unsigned>() <= 2 ? urgency.as<uint8_t>() : 0;
    app.firstItem = parsed.itemCount;
    JsonVariantConst items = source["items"];
    if (!items.isNull()) {
      for (JsonVariantConst itemValue : items.as<JsonArrayConst>()) {
        if (!itemValue.is<JsonObjectConst>()) return AppsParseResult::WrongFieldType;
        JsonObjectConst itemSource = itemValue.as<JsonObjectConst>();
        AppItem& item = parsed.items[parsed.itemCount];
        result = copyText(itemSource["title"], item.title);
        if (result != AppsParseResult::Success) return result;
        result = copyText(itemSource["subtitle"], item.subtitle, false);
        if (result != AppsParseResult::Success) return result;
        ++parsed.itemCount;
        ++app.itemCount;
      }
    }
    ++parsed.appCount;
  }
  destination = std::move(parsed);
  return AppsParseResult::Success;
}

AppsParseResult validateAppsDocument(const char* json, const size_t jsonLength) {
  AppsDocument parsed;
  return parseAppsDocument(json, jsonLength, parsed);
}

const char* appsParseResultName(const AppsParseResult result) {
  switch (result) {
    case AppsParseResult::Success:
      return "success";
    case AppsParseResult::EmptyInput:
      return "empty_input";
    case AppsParseResult::DocumentTooLarge:
      return "document_too_large";
    case AppsParseResult::MalformedJson:
      return "malformed_json";
    case AppsParseResult::UnsupportedProtocolVersion:
      return "unsupported_protocol";
    case AppsParseResult::MissingRequiredField:
      return "missing_field";
    case AppsParseResult::WrongFieldType:
      return "wrong_type";
    case AppsParseResult::TooManyApps:
      return "too_many_apps";
    case AppsParseResult::TooManyItems:
      return "too_many_items";
    case AppsParseResult::TextTooLong:
      return "text_too_long";
    case AppsParseResult::InvalidValue:
      return "invalid_value";
    case AppsParseResult::DuplicateApp:
      return "duplicate_app";
    case AppsParseResult::OutOfMemory:
      return "out_of_memory";
  }
  return "unknown";
}

}  // namespace pocket
