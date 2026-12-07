#include "PocketList.h"

#include <GfxRenderer.h>

#include <algorithm>

#include "components/UITheme.h"
#include "fontIds.h"

namespace pocket {
namespace {

void drawPageArrows(const GfxRenderer& renderer, const Rect& rect) {
  constexpr int indicatorWidth = 20;
  constexpr int arrowSize = 6;
  constexpr int margin = 15;
  const int centerX = rect.x + rect.width - indicatorWidth / 2 - margin;
  const int top = rect.y;
  const int bottom = rect.y + rect.height - arrowSize;
  for (int i = 0; i < arrowSize; ++i) {
    renderer.drawLine(centerX - i, top + i, centerX + i, top + i);
    const int up = arrowSize - 1 - i;
    renderer.drawLine(centerX - up, bottom - arrowSize + 1 + i, centerX + up, bottom - arrowSize + 1 + i);
  }
}

}  // namespace

void drawList(const GfxRenderer& renderer, const Rect& rect, const int itemCount, const int selectedIndex,
              const std::function<std::string(int index)>& rowTitle,
              const std::function<std::string(int index)>& rowSubtitle,
              const std::function<std::string(int index)>& rowValue) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int rowHeight = std::max(1, metrics.listWithSubtitleRowHeight);
  const int pageItems = std::max(1, rect.height / rowHeight);
  if (itemCount <= 0) return;
  if ((itemCount + pageItems - 1) / pageItems > 1) drawPageArrows(renderer, rect);

  const int selected = std::clamp(selectedIndex, 0, itemCount - 1);
  const int selectedY = rect.y + selected % pageItems * rowHeight - 2;
  if (metrics.listRowRadius > 0)
    renderer.fillRoundedRect(rect.x, selectedY, rect.width, rowHeight, metrics.listRowRadius, Color::Black);
  else
    renderer.fillRect(rect.x, selectedY, rect.width, rowHeight);
  const int textX = rect.x + metrics.contentSidePadding;
  const int contentWidth = std::max(0, rect.width - 5 - metrics.contentSidePadding * 2);
  const int pageStart = selected / pageItems * pageItems;
  for (int i = pageStart; i < itemCount && i < pageStart + pageItems; ++i) {
    const int itemY = rect.y + (i % pageItems) * rowHeight;
    const bool black = i != selected;
    int textWidth = contentWidth;
    if (rowValue) {
      const std::string value = rowValue(i);
      if (!value.empty()) {
        const int valueWidth = renderer.getTextWidth(UI_10_FONT_ID, value.c_str());
        renderer.drawText(UI_10_FONT_ID, textX + contentWidth - valueWidth, itemY + 10, value.c_str(), black);
        textWidth = std::max(0, contentWidth - valueWidth - 10);
      }
    }
    const std::string title = rowTitle(i);
    renderer.drawText(UI_10_FONT_ID, textX, itemY,
                      renderer.truncatedText(UI_10_FONT_ID, title.c_str(), textWidth).c_str(), black);
    if (!rowSubtitle) continue;
    const std::string subtitle = rowSubtitle(i);
    if (subtitle.empty()) continue;
    renderer.drawText(SMALL_FONT_ID, textX, itemY + 22,
                      renderer.truncatedText(SMALL_FONT_ID, subtitle.c_str(), textWidth).c_str(), black);
  }
}

}  // namespace pocket
