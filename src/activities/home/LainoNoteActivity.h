#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"

// Quick note to Hari in two presses: pick a start (a template such as
// "Llamar a ", or the thing the note is about), type, done. The note waits in
// the SD outbox until the next sync. Finishes with MenuResult{1} when a note
// was queued, cancelled otherwise.
class LainoNoteActivity final : public Activity {
 public:
  struct Option {
    std::string label;   // shown in the list
    std::string prefix;  // starts the keyboard text
    std::string about;   // sent as the note's source ("Lotu · Grupo Alfa"); empty for none
  };

  LainoNoteActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string title,
                    std::vector<Option> options)
      : Activity("LainoNote", renderer, mappedInput), title(std::move(title)), options(std::move(options)) {}

  // The templates offered from Home: free text, call, to-do, idea, buy.
  static std::vector<Option> templates();

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  std::string title;
  std::vector<Option> options;
  int selected = 0;
  bool autoWrite = false;

  void write(const Option& option);
};
