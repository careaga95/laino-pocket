#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "LainoTodaySummary.h"
#include "activities/Activity.h"

// Home for the Laino theme: today's glance on top, then the Laino apps that
// already have data on this device, the book being read and the system
// entries. Two layouts share the same items: a list and a mosaic (Settings →
// Display → Laino Home). The summary is read once from the Pocket caches on
// entry and kept as a few hundred bytes; the full snapshot is released.
class LainoHomeActivity final : public Activity {
 public:
  enum class Item : uint8_t { Hari, Readings, App, Note, Continue, Library, Transfer, Settings };

  explicit LainoHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Home", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isHomeActivity() const override { return true; }

 private:
  static constexpr uint8_t MAX_ITEMS = 7 + laino::TodaySummary::MAX_APPS;

  laino::TodaySummary summary;
  std::string continuePath;
  std::string continueTitle;
  int continuePercent = -1;
  Item items[MAX_ITEMS]{};
  uint8_t itemApp[MAX_ITEMS]{};  // app index for Item::App rows
  uint8_t pendingNotes = 0;      // quick notes waiting for the next sync
  bool noteOutboxFull = false;
  bool refreshAfterRender = false;    // first Home after waking, when Hari is due
  std::atomic<bool> rendered{false};  // set by the render task
  uint8_t itemCount = 0;
  uint8_t selected = 0;

  void loadContinueReading();
  void buildItems();
  void activate(uint8_t index);
  void writeNote();
  void formatNextLabel(char* buffer, size_t capacity) const;
  void moveList(int delta);
  void moveMosaic(int rowDelta, int colDelta);
  [[nodiscard]] bool mosaic() const;
  [[nodiscard]] const uint8_t* iconAt(uint8_t index) const;
  [[nodiscard]] const char* itemTitle(uint8_t index) const;
  void itemDetail(uint8_t index, char* buffer, size_t capacity) const;

  void renderToday(int x, int y, int width) const;
  void renderList(int top);
  void renderMosaic(int top);
  void drawRow(int x, int y, int width, int height, uint8_t index, bool isSelected) const;
  void drawTile(int x, int y, int width, int height, uint8_t index, bool isSelected) const;
};
