#include "LainoTheme.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <string>

#include "components/icons/blocks.h"
#include "components/icons/book.h"
#include "components/icons/bookmark.h"
#include "components/icons/folder.h"
#include "components/icons/hotspot.h"
#include "components/icons/library.h"
#include "components/icons/recent.h"
#include "components/icons/settings2.h"
#include "components/icons/transfer.h"
#include "components/icons/wifi.h"
#include "fontIds.h"

namespace {

constexpr int ICON_SIZE = 32;
constexpr int ICON_TILE_PADDING = 3;
constexpr int TEXT_INSET = 16;
constexpr int ICON_GAP = 12;

const uint8_t* iconFor(const UIIcon icon) {
  switch (icon) {
    case UIIcon::Folder:
      return FolderIcon;
    case UIIcon::Book:
      return BookIcon;
    case UIIcon::Recent:
      return RecentIcon;
    case UIIcon::Settings:
      return Settings2Icon;
    case UIIcon::Transfer:
      return TransferIcon;
    case UIIcon::Library:
      return LibraryIcon;
    case UIIcon::Plugins:
      return BlocksIcon;
    case UIIcon::Wifi:
      return WifiIcon;
    case UIIcon::Hotspot:
      return HotspotIcon;
    case UIIcon::Bookmark:
      return BookmarkIcon;
    default:
      return nullptr;
  }
}

}  // namespace

void LainoTheme::drawButtonMenu(GfxRenderer& renderer, const Rect rect, const int buttonCount, const int selectedIndex,
                                const std::function<std::string(int index)>& buttonLabel,
                                const std::function<UIIcon(int index)>& rowIcon) const {
  const auto& m = LainoMetrics::values;
  const int rowStep = m.menuRowHeight + m.menuSpacing;
  const int pageItems = std::max(1, (rect.height + m.menuSpacing) / rowStep);
  const int safeSelectedIndex = std::max(0, selectedIndex);
  const int pageStartIndex = (safeSelectedIndex / pageItems) * pageItems;

  if (buttonCount > pageItems) {
    const int pageCount = (buttonCount + pageItems - 1) / pageItems;
    const int currentPage = pageStartIndex / pageItems;
    const int scrollAreaHeight = pageItems * rowStep - m.menuSpacing;
    const int scrollBarHeight = std::max(10, scrollAreaHeight * pageItems / buttonCount);
    const int scrollBarY = rect.y + currentPage * (scrollAreaHeight - scrollBarHeight) / (pageCount - 1);
    renderer.fillRect(rect.x + rect.width - m.scrollBarRightOffset - m.scrollBarWidth, scrollBarY, m.scrollBarWidth,
                      scrollBarHeight);
  }

  for (int i = pageStartIndex; i < buttonCount && i < pageStartIndex + pageItems; ++i) {
    const Rect tile{rect.x + m.contentSidePadding, rect.y + (i - pageStartIndex) * rowStep,
                    rect.width - m.contentSidePadding * 2, m.menuRowHeight};
    const bool selected = selectedIndex == i;
    if (selected) renderer.fillRoundedRect(tile.x, tile.y, tile.width, tile.height, m.controlRadius, Color::Black);

    int textX = tile.x + TEXT_INSET;
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int textY = tile.y + (m.menuRowHeight - lineHeight) / 2;
    const uint8_t* icon = rowIcon ? iconFor(rowIcon(i)) : nullptr;
    if (icon != nullptr) {
      const int iconY = tile.y + (m.menuRowHeight - ICON_SIZE) / 2;
      // Icons draw in black only, so a selected row gives the icon a white tile.
      if (selected) {
        renderer.fillRoundedRect(textX - ICON_TILE_PADDING, iconY - ICON_TILE_PADDING,
                                 ICON_SIZE + ICON_TILE_PADDING * 2, ICON_SIZE + ICON_TILE_PADDING * 2, 6, Color::White);
      }
      renderer.drawIcon(icon, textX, iconY, ICON_SIZE);
      textX += ICON_SIZE + ICON_GAP;
    }
    const std::string label = buttonLabel(i);
    renderer.drawText(UI_12_FONT_ID, textX, textY, label.c_str(), !selected,
                      selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
  }
}
