#include "LainoHomeActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <variant>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/ActivityManager.h"
#include "activities/pocket/PocketNotesStore.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "components/icons/book.h"
#include "components/icons/laino_apps.h"
#include "components/icons/library.h"
#include "components/icons/settings2.h"
#include "components/icons/transfer.h"
#include "fontIds.h"
#include "util/BookProgress.h"

namespace {
constexpr unsigned long URGENT_HOLD_MS = 1000;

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
      return HariAppIcon;
    case LainoHomeActivity::Item::Readings:
    case LainoHomeActivity::Item::Continue:
    case LainoHomeActivity::Item::App:
      return BookIcon;
    case LainoHomeActivity::Item::Note:
      return NoteAppIcon;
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
  laino::loadTodaySummary(summary);
  pendingNotes = summary.synced ? pocket::pendingNoteCount() : 0;
  noteOutboxFull = pendingNotes >= pocket::MAX_OUTBOX_NOTES;
  loadContinueReading();
  buildItems();
  selected = 0;
  requestUpdate();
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
  for (uint8_t app = 0; app < summary.appCount && itemCount < MAX_ITEMS - 5; ++app) {
    itemApp[itemCount] = app;
    items[itemCount++] = Item::App;
  }
  // Quick notes need a paired Hari to reach; they wait on SD until the next sync.
  if (summary.synced) items[itemCount++] = Item::Note;
  if (!continuePath.empty()) items[itemCount++] = Item::Continue;
  items[itemCount++] = Item::Library;
  items[itemCount++] = Item::Transfer;
  items[itemCount++] = Item::Settings;
}

bool LainoHomeActivity::mosaic() const { return SETTINGS.lainoHomeLayout == CrossPointSettings::LAINO_HOME_MOSAIC; }

const uint8_t* LainoHomeActivity::iconAt(const uint8_t index) const {
  if (items[index] == Item::App) {
    const uint8_t* logo = lainoAppIcon(summary.apps[itemApp[index]].id);
    if (logo != nullptr) return logo;
  }
  return iconFor(items[index]);
}

const char* LainoHomeActivity::itemTitle(const uint8_t index) const {
  const Item item = items[index];
  if (item == Item::App) return summary.apps[itemApp[index]].label;
  switch (item) {
    case Item::Hari:
      return tr(STR_LAINO_HARI);
    case Item::Readings:
      return tr(STR_LAINO_READINGS);
    case Item::Note:
      return tr(STR_LAINO_NOTE);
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

void LainoHomeActivity::itemDetail(const uint8_t index, char* buffer, const size_t capacity) const {
  buffer[0] = '\0';
  const Item item = items[index];
  if (item == Item::App) {
    copyText(buffer, capacity, summary.apps[itemApp[index]].summary);
    return;
  }
  if (item == Item::Hari) {
    if (summary.synced)
      std::snprintf(buffer, capacity, tr(STR_LAINO_HARI_SUMMARY_FORMAT), static_cast<unsigned long>(summary.agenda),
                    static_cast<unsigned long>(summary.tasks), static_cast<unsigned long>(summary.waiting));
    else
      copyText(buffer, capacity, tr(STR_LAINO_NOT_SYNCED));
  } else if (item == Item::Readings) {
    std::snprintf(buffer, capacity, tr(STR_LAINO_READINGS_SUMMARY_FORMAT), static_cast<unsigned>(summary.readingsLocal),
                  static_cast<unsigned>(summary.readingsMissing));
  } else if (item == Item::Note) {
    if (noteOutboxFull)
      copyText(buffer, capacity, tr(STR_LAINO_NOTE_FULL));
    else if (pendingNotes > 0)
      std::snprintf(buffer, capacity, tr(STR_LAINO_NOTE_PENDING_FORMAT), static_cast<unsigned>(pendingNotes));
    else
      copyText(buffer, capacity, tr(STR_LAINO_NOTE_HINT));
  } else if (item == Item::Continue) {
    if (continuePercent >= 0)
      std::snprintf(buffer, capacity, "%s · %d%%", tr(STR_LAINO_CONTINUE), continuePercent);
    else
      copyText(buffer, capacity, tr(STR_LAINO_CONTINUE));
  }
}

void LainoHomeActivity::writeNote() {
  if (pendingNotes >= pocket::MAX_OUTBOX_NOTES) {
    noteOutboxFull = true;
    requestUpdate();
    return;
  }
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_LAINO_NOTE), "",
                                                           pocket::MAX_NOTE_TEXT_BYTES);
  if (!keyboard) return;
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    const auto* entry = std::get_if<KeyboardResult>(&result.data);
    if (entry == nullptr || entry->text.empty()) return;
    if (pocket::queueNote(pocket::NoteKind::Note, entry->text.c_str(), nullptr)) ++pendingNotes;
    noteOutboxFull = pendingNotes >= pocket::MAX_OUTBOX_NOTES;
    requestUpdate();
  });
}

void LainoHomeActivity::activate(const uint8_t index) {
  switch (items[index]) {
    case Item::App:
      activityManager.goToLainoApp(itemApp[index]);
      break;
    case Item::Hari:
      activityManager.goToPocket(false);
      break;
    case Item::Readings:
      activityManager.goToPocket(true);
      break;
    case Item::Note:
      writeNote();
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
  // Hold OK: open the most urgent app. Hari lists apps most urgent first, so
  // that is the first one; with no apps synced, fall back to Hari's Today.
  if (mappedInput.wasLongPressed(Button::Confirm, URGENT_HOLD_MS)) {
    if (summary.appCount > 0) {
      activityManager.goToLainoApp(0);
    } else {
      activityManager.goToPocket();
    }
    return;
  }
  if (mappedInput.wasReleased(Button::Confirm)) {
    if (selected < itemCount) activate(selected);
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
  if (summary.priorityCount > 0) {
    renderer.drawText(UI_10_FONT_ID, textX, y + 102,
                      renderer.truncatedText(UI_10_FONT_ID, summary.priorities[0], textWidth).c_str(), true,
                      EpdFontFamily::BOLD);
  }
}

void LainoHomeActivity::drawRow(const int x, const int y, const int width, const int height, const uint8_t index,
                                const bool isSelected) const {
  const Item item = items[index];
  const auto& metrics = UITheme::getInstance().getMetrics();
  if (isSelected) renderer.fillRoundedRect(x, y, width, height, metrics.controlRadius, Color::Black);
  const int iconX = x + 12;
  const int iconY = y + (height - ICON) / 2;
  if (isSelected) renderer.fillRoundedRect(iconX - 3, iconY - 3, ICON + 6, ICON + 6, 6, Color::White);
  renderer.drawIcon(iconAt(index), iconX, iconY, ICON);
  const int textX = iconX + ICON + 14;
  const int textWidth = x + width - textX - 12;
  char detail[80];
  itemDetail(index, detail, sizeof(detail));
  const bool twoLines = detail[0] != '\0';
  const int titleY = twoLines ? y + 8 : y + (height - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
  renderer.drawText(UI_12_FONT_ID, textX, titleY,
                    renderer.truncatedText(UI_12_FONT_ID, itemTitle(index), textWidth).c_str(), !isSelected,
                    EpdFontFamily::BOLD);
  if (twoLines) {
    renderer.drawText(SMALL_FONT_ID, textX, y + 34, renderer.truncatedText(SMALL_FONT_ID, detail, textWidth).c_str(),
                      !isSelected);
  }
}

void LainoHomeActivity::drawTile(const int x, const int y, const int width, const int height, const uint8_t index,
                                 const bool isSelected) const {
  const Item item = items[index];
  const auto& metrics = UITheme::getInstance().getMetrics();
  if (isSelected)
    renderer.fillRoundedRect(x, y, width, height, metrics.controlRadius, Color::Black);
  else
    renderer.drawRoundedRect(x, y, width, height, 2, metrics.controlRadius, true);
  const int textWidth = width - 24;
  if (height <= SYSTEM_ROW) {
    const char* title = itemTitle(index);
    const int titleWidth = renderer.getTextWidth(UI_10_FONT_ID, title);
    renderer.drawText(UI_10_FONT_ID, x + std::max(8, (width - titleWidth) / 2),
                      y + (height - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
                      renderer.truncatedText(UI_10_FONT_ID, title, width - 16).c_str(), !isSelected);
    return;
  }
  if (isSelected) renderer.fillRoundedRect(x + 9, y + 7, ICON + 6, ICON + 6, 6, Color::White);
  renderer.drawIcon(iconAt(index), x + 12, y + 10, ICON);
  const int titleX = x + 12 + ICON + 10;
  renderer.drawText(UI_12_FONT_ID, titleX, y + 10 + (ICON - renderer.getLineHeight(UI_12_FONT_ID)) / 2,
                    renderer.truncatedText(UI_12_FONT_ID, itemTitle(index), x + width - 12 - titleX).c_str(),
                    !isSelected, EpdFontFamily::BOLD);
  char detail[80];
  itemDetail(index, detail, sizeof(detail));
  if (item == Item::Hari && summary.next[0] != '\0') {
    std::snprintf(detail, sizeof(detail), "%s · %s", summary.next, summary.priorities[0]);
  }
  renderer.drawText(SMALL_FONT_ID, x + 12, y + 10 + ICON + 6,
                    renderer.truncatedText(SMALL_FONT_ID, detail, textWidth).c_str(), !isSelected);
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
    drawRow(SIDE, y, width, height, index, index == selected);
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
    drawTile(SIDE, y, width, TILE, index, index == selected);
    y += TILE + GAP;
  }
  int col = 0;
  for (; index < itemCount && items[index] != Item::Library; ++index) {
    drawTile(SIDE + col * (half + GAP), y, half, TILE, index, index == selected);
    if (++col == 2) {
      col = 0;
      y += TILE + GAP;
    }
  }
  if (col != 0) y += TILE + GAP;
  for (col = 0; index < itemCount; ++index, ++col) {
    drawTile(SIDE + col * (third + GAP), y, third, SYSTEM_ROW, index, index == selected);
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
