#pragma once

#include <cstdint>

#include "activities/Activity.h"
#include "activities/pocket/PocketApps.h"

// One Laino app's summary and items from Hari's apps document (Lotu renewals,
// ...). Read-only, so it reads like a page rather than a menu: every item in
// full (wrapped, nothing truncated mid-word), a page counter, and the side
// buttons turn pages. OK writes a quick note about an item on the page.
// Back returns Home.
class LainoAppActivity final : public Activity {
 public:
  LainoAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, uint8_t appIndex)
      : Activity("LainoApp", renderer, mappedInput), appIndex(appIndex) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  uint8_t appIndex;
  pocket::AppsDocument document;
  bool loaded = false;
  int page = 0;
  int pageCount = 1;  // set by render(), which measures the items
  int pageFirst = 0;  // items on the current page, also set by render()
  int pageItems = 0;
  bool outboxFull = false;
  bool noteSaved = false;

  void writeNote();

  [[nodiscard]] const pocket::AppEntry* app() const;
};
