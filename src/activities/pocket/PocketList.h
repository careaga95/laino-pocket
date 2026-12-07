#pragma once

#include <functional>
#include <string>

class GfxRenderer;
struct Rect;

namespace pocket {

// Title + subtitle (+ right-aligned value) list with one inverted selected row and page arrows. CrossPoint 2.0
// moved its lists to FreeInkUI screens; Pocket keeps this small immediate-mode list so its
// views render the same way until they move to the new UI framework.
void drawList(const GfxRenderer& renderer, const Rect& rect, int itemCount, int selectedIndex,
              const std::function<std::string(int index)>& rowTitle,
              const std::function<std::string(int index)>& rowSubtitle,
              const std::function<std::string(int index)>& rowValue = nullptr);

}  // namespace pocket
