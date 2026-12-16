#include "LainoNoteActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Memory.h>

#include <variant>

#include "MappedInputManager.h"
#include "activities/pocket/PocketList.h"
#include "activities/pocket/PocketNotesStore.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

std::vector<LainoNoteActivity::Option> LainoNoteActivity::templates() {
  return {
      {tr(STR_LAINO_NOTE_FREE), "", ""},
      {tr(STR_LAINO_NOTE_CALL), tr(STR_LAINO_NOTE_CALL_PREFIX), ""},
      {tr(STR_LAINO_NOTE_TODO), tr(STR_LAINO_NOTE_TODO_PREFIX), ""},
      {tr(STR_LAINO_NOTE_IDEA), tr(STR_LAINO_NOTE_IDEA_PREFIX), ""},
      {tr(STR_LAINO_NOTE_BUY), tr(STR_LAINO_NOTE_BUY_PREFIX), ""},
  };
}

void LainoNoteActivity::onEnter() {
  Activity::onEnter();
  selected = 0;
  // A single option needs no choice: loop() goes straight to the keyboard.
  autoWrite = options.size() == 1;
  requestUpdate();
}

void LainoNoteActivity::write(const Option& option) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, title, option.prefix,
                                                           pocket::MAX_NOTE_TEXT_BYTES);
  if (!keyboard) return;
  const std::string about = option.about;
  const std::string prefix = option.prefix;
  startActivityForResult(std::move(keyboard), [this, about, prefix](const ActivityResult& result) {
    const auto* entry = result.isCancelled ? nullptr : std::get_if<KeyboardResult>(&result.data);
    // A note that is only the template's start says nothing: drop it.
    if (entry == nullptr || entry->text.empty() || entry->text == prefix) {
      if (options.size() == 1) {
        ActivityResult cancelled;
        cancelled.isCancelled = true;
        setResult(std::move(cancelled));
        finish();
      }
      return;
    }
    const bool queued =
        pocket::queueNote(pocket::NoteKind::Note, entry->text.c_str(), about.empty() ? nullptr : about.c_str());
    if (queued) {
      setResult(MenuResult{1});
    } else {
      ActivityResult cancelled;
      cancelled.isCancelled = true;
      setResult(std::move(cancelled));
    }
    finish();
  });
}

void LainoNoteActivity::loop() {
  using Button = MappedInputManager::Button;
  if (autoWrite) {
    autoWrite = false;
    write(options[0]);
    return;
  }
  if (mappedInput.wasReleased(Button::Back)) {
    ActivityResult cancelled;
    cancelled.isCancelled = true;
    setResult(std::move(cancelled));
    finish();
    return;
  }
  const int count = static_cast<int>(options.size());
  if (count == 0) return;
  if (mappedInput.wasReleased(Button::Confirm)) {
    write(options[static_cast<size_t>(selected)]);
    return;
  }
  if (mappedInput.wasReleased(Button::Up) || mappedInput.wasReleased(Button::Left)) {
    selected = (selected + count - 1) % count;
    requestUpdate();
  } else if (mappedInput.wasReleased(Button::Down) || mappedInput.wasReleased(Button::Right)) {
    selected = (selected + 1) % count;
    requestUpdate();
  }
}

void LainoNoteActivity::render(RenderLock&&) {
  if (options.size() == 1) return;  // the keyboard opens right away
  const auto& metrics = UITheme::getInstance().getMetrics();
  renderer.clearScreen();
  const int width = renderer.getScreenWidth();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, title.c_str(),
                 tr(STR_LAINO_NOTE_HINT));
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const Rect content{metrics.contentSidePadding, top, width - metrics.contentSidePadding * 2,
                     renderer.getScreenHeight() - top - metrics.buttonHintsHeight - metrics.verticalSpacing};
  pocket::drawList(
      renderer, content, static_cast<int>(options.size()), selected,
      [this](const int index) -> std::string { return options[static_cast<size_t>(index)].label; },
      [](const int) -> std::string { return ""; });
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_LAINO_NOTE_WRITE), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
