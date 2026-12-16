#include "LainoAppActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "LainoNoteActivity.h"
#include "MappedInputManager.h"
#include "activities/pocket/PocketAppsCache.h"
#include "activities/pocket/PocketNotesStore.h"
#include "activities/pocket/PocketSdCacheStorage.h"
#include "components/UITheme.h"
#include "components/icons/laino_apps.h"
#include "fontIds.h"

void LainoAppActivity::onEnter() {
  Activity::onEnter();
  pocket::PocketSdCacheStorage storage;
  pocket::PocketAppsCache cache{storage};
  loaded = cache.loadBest(document).result == pocket::CacheResult::Success && app() != nullptr;
  page = 0;
  pageCount = 1;
  requestUpdate();
}

void LainoAppActivity::writeNote() {
  const auto* entry = loaded ? app() : nullptr;
  if (entry == nullptr) return;
  if (pocket::pendingNoteCount() >= pocket::MAX_OUTBOX_NOTES) {
    outboxFull = true;
    requestUpdate();
    return;
  }
  // The items on this page, then the app itself: the note is sent with what
  // it is about ("Lotu · Grupo Alfa"), so Hari files it with context.
  std::vector<LainoNoteActivity::Option> options;
  for (int index = pageFirst; index < pageFirst + pageItems; ++index) {
    const auto* item = document.itemAt(*entry, static_cast<size_t>(index));
    if (item == nullptr) break;
    options.push_back({item->title, "", std::string(entry->label) + " · " + item->title});
  }
  char general[64];
  std::snprintf(general, sizeof(general), tr(STR_LAINO_NOTE_GENERAL), entry->label);
  options.push_back({general, "", entry->label});
  auto note = makeUniqueNoThrow<LainoNoteActivity>(renderer, mappedInput, tr(STR_LAINO_NOTE), std::move(options));
  if (!note) return;
  startActivityForResult(std::move(note), [this](const ActivityResult& result) {
    noteSaved = !result.isCancelled;
    requestUpdate();
  });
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
  if (mappedInput.wasReleased(Button::Confirm)) {
    writeNote();
    return;
  }
  if (pageCount <= 1) return;
  if (mappedInput.wasReleased(Button::Up) || mappedInput.wasReleased(Button::Left)) {
    if (page > 0) {
      --page;
      noteSaved = false;
      requestUpdate();
    }
  } else if (mappedInput.wasReleased(Button::Down) || mappedInput.wasReleased(Button::Right)) {
    if (page + 1 < pageCount) {
      ++page;
      noteSaved = false;
      requestUpdate();
    }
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
    // Lay the items out in pages: title in bold (up to 2 lines), subtitle
    // below (up to 3), a hairline between. Only the current page is drawn.
    const int titleLine = renderer.getLineHeight(UI_12_FONT_ID);
    const int subLine = renderer.getLineHeight(UI_10_FONT_ID);
    constexpr int PAD = 10;
    const int counterHeight = renderer.getLineHeight(SMALL_FONT_ID) + 6;
    const int bottom = content.y + content.height - counterHeight;
    int pageIndex = 0;
    int y = content.y;
    pageItems = 0;
    for (size_t index = 0; index < entry->itemCount; ++index) {
      const auto* item = document.itemAt(*entry, index);
      if (item == nullptr) break;
      const auto title = renderer.wrappedText(UI_12_FONT_ID, item->title, content.width, 2, EpdFontFamily::BOLD);
      const auto subtitle = item->subtitle[0] == '\0'
                                ? std::vector<std::string>{}
                                : renderer.wrappedText(UI_10_FONT_ID, item->subtitle, content.width, 3);
      const int height =
          PAD + static_cast<int>(title.size()) * titleLine + static_cast<int>(subtitle.size()) * subLine + PAD;
      if (y + height > bottom && y > content.y) {
        ++pageIndex;
        y = content.y;
      }
      if (pageIndex == page) {
        if (pageItems == 0) pageFirst = static_cast<int>(index);
        ++pageItems;
        int lineY = y + PAD;
        for (const auto& line : title) {
          renderer.drawText(UI_12_FONT_ID, content.x, lineY, line.c_str(), true, EpdFontFamily::BOLD);
          lineY += titleLine;
        }
        for (const auto& line : subtitle) {
          renderer.drawText(UI_10_FONT_ID, content.x, lineY, line.c_str(), true);
          lineY += subLine;
        }
        renderer.drawLine(content.x, y + height - 1, content.x + content.width, y + height - 1);
      }
      y += height;
    }
    pageCount = pageIndex + 1;
    if (page >= pageCount) page = pageCount - 1;
    if (noteSaved || outboxFull) {
      renderer.drawCenteredText(SMALL_FONT_ID, bottom + 6,
                                outboxFull ? tr(STR_LAINO_NOTE_FULL) : tr(STR_LAINO_NOTE_SAVED), true,
                                EpdFontFamily::BOLD);
    } else if (pageCount > 1) {
      char counter[16];
      std::snprintf(counter, sizeof(counter), "%d/%d", page + 1, pageCount);
      renderer.drawCenteredText(SMALL_FONT_ID, bottom + 6, counter, true);
    }
  }
  const bool paged = pageCount > 1;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), entry != nullptr ? tr(STR_LAINO_NOTE) : "", paged ? "<" : "",
                                            paged ? ">" : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
