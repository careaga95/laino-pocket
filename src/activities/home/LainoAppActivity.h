#pragma once

#include <cstdint>

#include "activities/Activity.h"
#include "activities/pocket/PocketApps.h"

// One Laino app's summary and items from Hari's apps document (Lotu renewals,
// ...). Read-only: Up/Down move the selection, Back returns Home.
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
  int selected = 0;

  [[nodiscard]] const pocket::AppEntry* app() const;
};
