#include "LainoAppActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <string>

#include "MappedInputManager.h"
#include "activities/pocket/PocketAppsCache.h"
#include "activities/pocket/PocketList.h"
#include "activities/pocket/PocketSdCacheStorage.h"
#include "components/UITheme.h"
#include "components/icons/laino_apps.h"
#include "fontIds.h"

void LainoAppActivity::onEnter() {
  Activity::onEnter();
  pocket::PocketSdCacheStorage storage;
  pocket::PocketAppsCache cache{storage};
  loaded = cache.loadBest(document).result == pocket::CacheResult::Success && app() != nullptr;
  selected = 0;
  requestUpdate();
}

void LainoAppActivity::onExit() {
  // Release the items (up to ~8 KB) before the next activity allocates.
  document = {};
  Activity::onExit();
}

const pocket::AppEntry* LainoAppActivity::app() const { return document.appAt(appIndex); }

void LainoAppActivity::loop() {
  using Button = MappedInputManager::Button;
  if (mappedInput.wasReleased(Button::Back)) {
    onGoHome();
    return;
  }
  const auto* entry = app();
  const int count = entry == nullptr ? 0 : entry->itemCount;
  if (count == 0) return;
  if (mappedInput.wasReleased(Button::Up) || mappedInput.wasReleased(Button::Left)) {
    selected = (selected + count - 1) % count;
    requestUpdate();
  } else if (mappedInput.wasReleased(Button::Down) || mappedInput.wasReleased(Button::Right)) {
    selected = (selected + 1) % count;
    requestUpdate();
  }
}

void LainoAppActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  renderer.clearScreen();
  const auto* entry = loaded ? app() : nullptr;
  const int width = renderer.getScreenWidth();
  const uint8_t* logo = entry == nullptr ? nullptr : lainoAppIcon(entry->id);
  // With a logo, the summary sits beside it instead of under the title.
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight},
                 entry == nullptr ? tr(STR_LAINO_HARI) : entry->label,
                 entry == nullptr || logo != nullptr ? nullptr : entry->summary);
  int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  if (logo != nullptr) {
    constexpr int LOGO = 32;
    renderer.drawIcon(logo, metrics.contentSidePadding, top, LOGO);
    renderer.drawText(
        UI_10_FONT_ID, metrics.contentSidePadding + LOGO + 12, top + (LOGO - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
        renderer.truncatedText(UI_10_FONT_ID, entry->summary, width - metrics.contentSidePadding * 2 - LOGO - 12)
            .c_str(),
        true);
    top += LOGO + metrics.verticalSpacing;
  }
  const Rect content{metrics.contentSidePadding, top, width - metrics.contentSidePadding * 2,
                     renderer.getScreenHeight() - top - metrics.buttonHintsHeight - metrics.verticalSpacing};
  if (entry == nullptr || entry->itemCount == 0) {
    renderer.drawCenteredText(UI_10_FONT_ID, content.y + content.height / 3,
                              entry == nullptr ? tr(STR_LAINO_NOT_SYNCED) : tr(STR_LAINO_APP_EMPTY), true);
  } else {
    pocket::drawList(
        renderer, content, entry->itemCount, selected,
        [this, entry](const int index) -> std::string {
          const auto* item = document.itemAt(*entry, static_cast<size_t>(index));
          return item == nullptr ? "" : item->title;
        },
        [this, entry](const int index) -> std::string {
          const auto* item = document.itemAt(*entry, static_cast<size_t>(index));
          return item == nullptr ? "" : item->subtitle;
        });
  }
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
