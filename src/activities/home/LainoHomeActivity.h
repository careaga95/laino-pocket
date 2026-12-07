#pragma once

#include <cstdint>
#include <string>

#include "activities/Activity.h"

// Home for the Laino theme: today's glance on top, then the Laino apps that
// already have data on this device, the book being read and the system
// entries. Two layouts share the same items: a list and a mosaic (Settings →
// Display → Laino Home). The summary is read once from the Pocket caches on
// entry and kept as a few hundred bytes; the full snapshot is released.
class LainoHomeActivity final : public Activity {
 public:
  enum class Item : uint8_t { Hari, Readings, Continue, Library, Transfer, Settings };

  explicit LainoHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Home", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isHomeActivity() const override { return true; }

 private:
  static constexpr uint8_t MAX_ITEMS = 6;

  struct Summary {
    bool synced = false;
    char next[73]{};
    char nextDetail[97]{};
    char priority[73]{};
    uint32_t agenda = 0;
    uint32_t tasks = 0;
    uint32_t waiting = 0;
    uint8_t readingsLocal = 0;
    uint8_t readingsMissing = 0;
    bool hasReadings = false;
  };

  Summary summary;
  std::string continuePath;
  std::string continueTitle;
  int continuePercent = -1;
  Item items[MAX_ITEMS]{};
  uint8_t itemCount = 0;
  uint8_t selected = 0;

  void loadSummary();
  void loadContinueReading();
  void buildItems();
  void activate(Item item);
  void moveList(int delta);
  void moveMosaic(int rowDelta, int colDelta);
  [[nodiscard]] bool mosaic() const;
  [[nodiscard]] const char* itemTitle(Item item) const;
  void itemDetail(Item item, char* buffer, size_t capacity) const;

  void renderToday(int x, int y, int width) const;
  void renderList(int top);
  void renderMosaic(int top);
  void drawRow(int x, int y, int width, int height, Item item, bool isSelected) const;
  void drawTile(int x, int y, int width, int height, Item item, bool isSelected) const;
};
