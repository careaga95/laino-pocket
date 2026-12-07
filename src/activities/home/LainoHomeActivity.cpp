#include "LainoHomeActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/ActivityManager.h"
#include "activities/pocket/PocketReadingCache.h"
#include "activities/pocket/PocketReadingDownload.h"
#include "activities/pocket/PocketSdCacheStorage.h"
#include "activities/pocket/PocketSnapshotCache.h"
#include "components/UITheme.h"
#include "components/icons/book.h"
#include "components/icons/laino_mark.h"
#include "components/icons/library.h"
#include "components/icons/settings2.h"
#include "components/icons/transfer.h"
#include "fontIds.h"
#include "util/BookProgress.h"

namespace {

constexpr int SIDE = 16;
constexpr int ICON = 32;
constexpr int LIST_ROW = 60;
constexpr int SYSTEM_ROW = 48;
constexpr int GAP = 8;

void copyText(char* destination, const size_t capacity, const char* source) {
  std::snprintf(destination, capacity, "%s", source == nullptr ? "" : source);
}

const uint8_t* iconFor(const LainoHomeActivity::Item item) {
  switch (item) {
    case LainoHomeActivity::Item::Hari:
      return LainoMarkIcon;
    case LainoHomeActivity::Item::Readings:
    case LainoHomeActivity::Item::Continue:
      return BookIcon;
    case LainoHomeActivity::Item::Library:
      return LibraryIcon;
    case LainoHomeActivity::Item::Transfer:
      return TransferIcon;
    case LainoHomeActivity::Item::Settings:
      return Settings2Icon;
  }
  return nullptr;
}

}  // namespace

void LainoHomeActivity::onEnter() {
  Activity::onEnter();
  loadSummary();
  loadContinueReading();
  buildItems();
  selected = 0;
  requestUpdate();
}

void LainoHomeActivity::loadSummary() {
  summary = {};
  pocket::PocketSdCacheStorage storage;
  {
    // Transient: the expanded snapshot is released before Home renders.
    auto snapshot = makeUniqueNoThrow<pocket::PocketSnapshot>();
    pocket::PocketSnapshotCache cache{storage};
    if (snapshot && cache.loadBest(*snapshot).result == pocket::CacheResult::Success && !snapshot->fixture) {
      summary.synced = true;
      if (const auto* next = snapshot->nextMeeting()) {
        copyText(summary.next, sizeof(summary.next), next->title);
        copyText(summary.nextDetail, sizeof(summary.nextDetail), next->subtitle);
      }
      if (const auto* priority = snapshot->priorityAt(0)) {
        copyText(summary.priority, sizeof(summary.priority), priority->title);
      }
      for (size_t index = 0; index < snapshot->sectionCount; ++index) {
        const auto* section = snapshot->sectionAt(index);
        if (section == nullptr) continue;
        if (section->id == pocket::SnapshotSectionId::Agenda) summary.agenda = section->total;
        if (section->id == pocket::SnapshotSectionId::Tasks) summary.tasks = section->total;
        if (section->id == pocket::SnapshotSectionId::Waiting) summary.waiting = section->total;
      }
    } else if (!snapshot) {
      LOG_ERR("LHOME", "OOM: snapshot summary");
    }
  }
  {
    pocket::ReadingManifest manifest;
    pocket::PocketReadingCache cache{storage};
    if (cache.loadBest(manifest).result == pocket::CacheResult::Success) {
      summary.hasReadings = manifest.itemCount > 0;
      for (size_t index = 0; index < manifest.itemCount; ++index) {
        const auto* item = manifest.itemAt(index);
        if (item == nullptr) continue;
        if (pocket::isReadingDownloaded(*item))
          ++summary.readingsLocal;
        else
          ++summary.readingsMissing;
      }
    }
  }
}

void LainoHomeActivity::loadContinueReading() {
  continuePath.clear();
  continueTitle.clear();
  continuePercent = -1;
  for (const auto& book : RECENT_BOOKS.getBooks()) {
    if (RecentBooksStore::isMissing(book)) continue;
    continuePath = book.path;
    continueTitle = book.title.empty() ? book.path : book.title;
    continuePercent = loadBookProgress(book.path);
    break;
  }
}

void LainoHomeActivity::buildItems() {
  itemCount = 0;
  items[itemCount++] = Item::Hari;
  if (summary.hasReadings) items[itemCount++] = Item::Readings;
  if (!continuePath.empty()) items[itemCount++] = Item::Continue;
  items[itemCount++] = Item::Library;
  items[itemCount++] = Item::Transfer;
  items[itemCount++] = Item::Settings;
}

bool LainoHomeActivity::mosaic() const { return SETTINGS.lainoHomeLayout == CrossPointSettings::LAINO_HOME_MOSAIC; }

const char* LainoHomeActivity::itemTitle(const Item item) const {
  switch (item) {
    case Item::Hari:
      return tr(STR_LAINO_HARI);
    case Item::Readings:
      return tr(STR_LAINO_READINGS);
    case Item::Continue:
      return continueTitle.c_str();
    case Item::Library:
      return tr(STR_LIBRARY);
    case Item::Transfer:
      return tr(STR_FILE_TRANSFER);
    case Item::Settings:
      return tr(STR_SETTINGS_TITLE);
  }
  return "";
}

void LainoHomeActivity::itemDetail(const Item item, char* buffer, const size_t capacity) const {
  buffer[0] = '\0';
  if (item == Item::Hari) {
    if (summary.synced)
      std::snprintf(buffer, capacity, tr(STR_LAINO_HARI_SUMMARY_FORMAT), static_cast<unsigned long>(summary.agenda),
                    static_cast<unsigned long>(summary.tasks), static_cast<unsigned long>(summary.waiting));
    else
      copyText(buffer, capacity, tr(STR_LAINO_NOT_SYNCED));
  } else if (item == Item::Readings) {
    std::snprintf(buffer, capacity, tr(STR_LAINO_READINGS_SUMMARY_FORMAT), static_cast<unsigned>(summary.readingsLocal),
                  static_cast<unsigned>(summary.readingsMissing));
  } else if (item == Item::Continue) {
    if (continuePercent >= 0)
      std::snprintf(buffer, capacity, "%s · %d%%", tr(STR_LAINO_CONTINUE), continuePercent);
    else
      copyText(buffer, capacity, tr(STR_LAINO_CONTINUE));
  }
}

void LainoHomeActivity::activate(const Item item) {
  switch (item) {
    case Item::Hari:
      activityManager.goToPocket(false);
      break;
    case Item::Readings:
      activityManager.goToPocket(true);
      break;
    case Item::Continue:
      activityManager.goToReader(continuePath);
      break;
    case Item::Library:
      activityManager.goToLibrary();
      break;
    case Item::Transfer:
      activityManager.goToFileTransfer();
      break;
    case Item::Settings:
      activityManager.goToSettings();
      break;
  }
}

void LainoHomeActivity::moveList(const int delta) {
  if (itemCount == 0) return;
  selected = static_cast<uint8_t>((selected + itemCount + delta) % itemCount);
  requestUpdate();
}

// Mosaic grid: Hari spans the first row; apps and the book share rows of two;
// Library, Transfer and Settings form the last row of three.
namespace {
struct Cell {
  int row;
  int col;
};
}  // namespace

void LainoHomeActivity::moveMosaic(const int rowDelta, const int colDelta) {
  if (itemCount == 0) return;
  Cell cells[MAX_ITEMS];
  int row = 0;
  int col = 0;
  uint8_t index = 0;
  for (; index < itemCount && items[index] == Item::Hari; ++index) cells[index] = {row++, 0};
  for (; index < itemCount && items[index] != Item::Library; ++index) {
    cells[index] = {row, col};
    if (++col == 2) {
      col = 0;
      ++row;
    }
  }
  if (col != 0) ++row;
  for (col = 0; index < itemCount; ++index) cells[index] = {row, col++};
  const Cell current = cells[selected];
  if (colDelta != 0) {
    for (uint8_t i = 0; i < itemCount; ++i) {
      if (cells[i].row == current.row && cells[i].col == current.col + colDelta) {
        selected = i;
        requestUpdate();
        return;
      }
    }
    moveList(colDelta);
    return;
  }
  const int targetRow = current.row + rowDelta;
  int best = -1;
  for (uint8_t i = 0; i < itemCount; ++i) {
    if (cells[i].row != targetRow) continue;
    if (best < 0 || std::abs(cells[i].col - current.col) < std::abs(cells[best].col - current.col)) best = i;
  }
  if (best >= 0) {
    selected = static_cast<uint8_t>(best);
    requestUpdate();
  }
}

void LainoHomeActivity::loop() {
  using Button = MappedInputManager::Button;
  if (mappedInput.wasReleased(Button::Confirm)) {
    if (selected < itemCount) activate(items[selected]);
    return;
  }
  if (mappedInput.wasReleased(Button::Back)) {
    if (!continuePath.empty()) activityManager.goToReader(continuePath);
    return;
  }
  if (mosaic()) {
    if (mappedInput.wasReleased(Button::Up)) moveMosaic(-1, 0);
    if (mappedInput.wasReleased(Button::Down)) moveMosaic(1, 0);
    if (mappedInput.wasReleased(Button::Left)) moveMosaic(0, -1);
    if (mappedInput.wasReleased(Button::Right)) moveMosaic(0, 1);
  } else {
    if (mappedInput.wasReleased(Button::Up) || mappedInput.wasReleased(Button::Left)) moveList(-1);
    if (mappedInput.wasReleased(Button::Down) || mappedInput.wasReleased(Button::Right)) moveList(1);
  }
}

void LainoHomeActivity::renderToday(const int x, const int y, const int width) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  constexpr int HEIGHT = 128;
  renderer.drawRoundedRect(x, y, width, HEIGHT, 2, metrics.controlRadius, true);
  const int textX = x + 14;
  const int textWidth = width - 28;
  renderer.drawText(SMALL_FONT_ID, textX, y + 10, tr(STR_LAINO_TODAY_NEXT), true, EpdFontFamily::BOLD);
  const char* next = summary.next[0] != '\0' ? summary.next
                     : summary.synced        ? tr(STR_LAINO_NOTHING_NEXT)
                                             : tr(STR_LAINO_NOT_SYNCED);
  renderer.drawText(UI_12_FONT_ID, textX, y + 28, renderer.truncatedText(UI_12_FONT_ID, next, textWidth).c_str(), true,
                    EpdFontFamily::BOLD);
  if (summary.nextDetail[0] != '\0') {
    renderer.drawText(SMALL_FONT_ID, textX, y + 54,
                      renderer.truncatedText(SMALL_FONT_ID, summary.nextDetail, textWidth).c_str(), true);
  }
  renderer.drawLine(textX, y + 76, x + width - 14, y + 76);
  renderer.drawText(SMALL_FONT_ID, textX, y + 84, tr(STR_LAINO_TODAY_PRIORITY), true, EpdFontFamily::BOLD);
  if (summary.priority[0] != '\0') {
    renderer.drawText(UI_10_FONT_ID, textX, y + 102,
                      renderer.truncatedText(UI_10_FONT_ID, summary.priority, textWidth).c_str(), true,
                      EpdFontFamily::BOLD);
  }
}

void LainoHomeActivity::drawRow(const int x, const int y, const int width, const int height, const Item item,
                                const bool isSelected) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  if (isSelected) renderer.fillRoundedRect(x, y, width, height, metrics.controlRadius, Color::Black);
  const int iconX = x + 12;
  const int iconY = y + (height - ICON) / 2;
  if (isSelected) renderer.fillRoundedRect(iconX - 3, iconY - 3, ICON + 6, ICON + 6, 6, Color::White);
  renderer.drawIcon(iconFor(item), iconX, iconY, ICON);
  const int textX = iconX + ICON + 14;
  const int textWidth = x + width - textX - 12;
  char detail[80];
  itemDetail(item, detail, sizeof(detail));
  const bool twoLines = detail[0] != '\0';
  const int titleY = twoLines ? y + 8 : y + (height - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
  renderer.drawText(UI_12_FONT_ID, textX, titleY,
                    renderer.truncatedText(UI_12_FONT_ID, itemTitle(item), textWidth).c_str(), !isSelected,
                    EpdFontFamily::BOLD);
  if (twoLines) {
    renderer.drawText(SMALL_FONT_ID, textX, y + 34, renderer.truncatedText(SMALL_FONT_ID, detail, textWidth).c_str(),
                      !isSelected);
  }
}

void LainoHomeActivity::drawTile(const int x, const int y, const int width, const int height, const Item item,
                                 const bool isSelected) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  if (isSelected)
    renderer.fillRoundedRect(x, y, width, height, metrics.controlRadius, Color::Black);
  else
    renderer.drawRoundedRect(x, y, width, height, 2, metrics.controlRadius, true);
  const int textWidth = width - 24;
  if (height <= SYSTEM_ROW) {
    const char* title = itemTitle(item);
    const int titleWidth = renderer.getTextWidth(UI_10_FONT_ID, title);
    renderer.drawText(UI_10_FONT_ID, x + std::max(8, (width - titleWidth) / 2),
                      y + (height - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
                      renderer.truncatedText(UI_10_FONT_ID, title, width - 16).c_str(), !isSelected);
    return;
  }
  renderer.drawText(UI_12_FONT_ID, x + 12, y + 10,
                    renderer.truncatedText(UI_12_FONT_ID, itemTitle(item), textWidth).c_str(), !isSelected,
                    EpdFontFamily::BOLD);
  char detail[80];
  itemDetail(item, detail, sizeof(detail));
  if (item == Item::Hari && summary.next[0] != '\0') {
    std::snprintf(detail, sizeof(detail), "%s · %s", summary.next, summary.priority);
  }
  renderer.drawText(SMALL_FONT_ID, x + 12, y + 40, renderer.truncatedText(SMALL_FONT_ID, detail, textWidth).c_str(),
                    !isSelected);
}

void LainoHomeActivity::renderList(const int top) {
  const int width = renderer.getScreenWidth() - SIDE * 2;
  int y = top;
  renderToday(SIDE, y, width);
  y += 128 + 14;
  for (uint8_t index = 0; index < itemCount; ++index) {
    const Item item = items[index];
    const bool system = item == Item::Library || item == Item::Transfer || item == Item::Settings;
    const int height = system ? SYSTEM_ROW : LIST_ROW;
    drawRow(SIDE, y, width, height, item, index == selected);
    y += height + (system ? 2 : 4);
  }
}

void LainoHomeActivity::renderMosaic(const int top) {
  const int width = renderer.getScreenWidth() - SIDE * 2;
  const int half = (width - GAP) / 2;
  const int third = (width - GAP * 2) / 3;
  constexpr int TILE = 96;
  int y = top;
  uint8_t index = 0;
  for (; index < itemCount && items[index] == Item::Hari; ++index) {
    drawTile(SIDE, y, width, TILE, items[index], index == selected);
    y += TILE + GAP;
  }
  int col = 0;
  for (; index < itemCount && items[index] != Item::Library; ++index) {
    drawTile(SIDE + col * (half + GAP), y, half, TILE, items[index], index == selected);
    if (++col == 2) {
      col = 0;
      y += TILE + GAP;
    }
  }
  if (col != 0) y += TILE + GAP;
  for (col = 0; index < itemCount; ++index, ++col) {
    drawTile(SIDE + col * (third + GAP), y, third, SYSTEM_ROW, items[index], index == selected);
  }
}

void LainoHomeActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  renderer.clearScreen();
  const int headerY = metrics.topPadding;
  GUI.drawHeader(renderer, Rect{0, headerY, renderer.getScreenWidth(), metrics.headerHeight}, "Laino", nullptr, false);
  const int top = headerY + metrics.headerHeight + 8;
  if (mosaic())
    renderMosaic(top);
  else
    renderList(top);
  const auto labels = mappedInput.mapLabels(continuePath.empty() ? "" : tr(STR_RESUME), tr(STR_OPEN),
                                            mosaic() ? "<" : tr(STR_DIR_UP), mosaic() ? ">" : tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
