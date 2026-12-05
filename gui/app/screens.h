#pragma once

#include "app/image_grid.h"
#include "core/model_prep.h"
#include "core/phases.h"
#include "core/wizard_controller.h"

#include "basalt/basalt.h"

#include <functional>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace kustavi::gui {

// What the system calls the place deleted files go to.
#if defined(_WIN32)
inline constexpr std::string_view trash_name = "Recycle Bin";
#else
inline constexpr std::string_view trash_name = "Trash";
#endif

// What the screens ask of the application beyond the wizard itself.
struct shell_services {
  std::string version;
  // Opens the system's folder chooser. The chosen folder goes to the controller.
  std::function<void()> pick_folder;
  // Opens the folder chooser for a destination and calls the function with the choice.
  std::function<void(std::function<void(std::string)>)> choose_folder;
  // Wakes the event loop from any thread, such as when a video frame is ready.
  std::function<void()> wake;
  // Begins an orderly exit.
  std::function<void()> exit_app;
  // Shows the output of the back-end process.
  // The vision model download's cancel and retry buttons.
  std::function<void()> cancel_download;
  std::function<void()> retry_download;
  // Asks whether to move the open batch's marked photos to the Trash, and moves them. The shell
  // provides it.
  std::function<void()> confirm_trash;
};

// The step indicator at the top: one entry per stage, with the finished ones marked and the current
// one highlighted. `stage_index` equal to `wizard_stage_count` marks every stage as finished.
[[nodiscard]] auto build_step_indicator(int stage_index) -> std::unique_ptr<basalt::widget>;

// S0. The model card shows only while a download is in progress.
[[nodiscard]] auto build_start_screen(model_prep_state const &model, shell_services const &services)
    -> std::unique_ptr<basalt::widget>;

// S1. `busy` receives the indeterminate bar, which the shell ticks every frame.
[[nodiscard]] auto build_scanning_screen(wizard_scanning const &phase, basalt::progress_bar *&busy)
    -> std::unique_ptr<basalt::widget>;

// A pass that runs: a title, a bar that fills as `done` approaches `total`, and the counts.
// A caption under the counts is optional.
[[nodiscard]] auto build_progress_screen(std::string title, std::uint32_t done, std::uint32_t total,
                                         basalt::progress_bar *&busy, std::string caption = {})
    -> std::unique_ptr<basalt::widget>;

// S5: the vision model download that the junk pass waits for, or why it failed.
[[nodiscard]] auto build_junk_prep_screen(model_prep_state const &model,
                                          shell_services const &services)
    -> std::unique_ptr<basalt::widget>;

// S0-B.
[[nodiscard]] auto build_session_restore_screen(wizard_session_restore const &phase,
                                                wizard_controller &controller)
    -> std::unique_ptr<basalt::widget>;

// S2. The grid shows every scanned image, read only.
[[nodiscard]] auto build_confirm_screen(wizard_confirm_folder const &phase, image_grid &grid)
    -> std::unique_ptr<basalt::widget>;

[[nodiscard]] auto build_no_images_screen(wizard_no_images const &phase)
    -> std::unique_ptr<basalt::widget>;

// A call ended in an error.
[[nodiscard]] auto build_failed_screen(wizard_failed const &phase) -> std::unique_ptr<basalt::widget>;

// The buttons along the bottom for the phase, or null when it has none.
// `copy` receives the Copy button of the commit summary, whose state follows the destination.
[[nodiscard]] auto build_action_bar(wizard_phase const &phase, wizard_controller &controller,
                                    shell_services const &services,
                                    basalt::button **copy = nullptr)
    -> std::unique_ptr<basalt::widget>;

// "Preparing vision model — 42% (1.2 / 2.9 GB)".
[[nodiscard]] auto model_card_caption(model_prep_downloading const &state) -> std::string;

} // namespace kustavi::gui
