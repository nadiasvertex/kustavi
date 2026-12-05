#pragma once

#include "app/image_grid.h"
#include "app/image_loader.h"
#include "app/commit_screens.h"
#include "app/detail_view.h"
#include "app/review_screen.h"
#include "app/screens.h"
#include "app/trips_screen.h"
#include "core/model_status.h"
#include "core/ui_timers.h"
#include "core/wizard_controller.h"

#include "basalt/basalt.h"

#include <functional>
#include <memory>
#include <optional>

namespace kustavi::gui {

// The wizard's frame: the step indicator, the screen for the current phase, and the action bar. It
// builds the widget tree from the controller's state and builds it again when the state changes.
// The crash and log dialogs open over it.
class wizard_shell {
public:
  // `tree` gets the shell as its root. The controller, the model status and the loader outlive
  // the shell.
  // `master_loader` decodes the full-size pictures of the detail view and `videos` makes its players.
  wizard_shell(basalt::widget_tree &tree, wizard_controller &controller, model_status &model,
               image_loader &loader, image_loader &master_loader, shell_services services,
               video_player_factory videos = {});
  wizard_shell(wizard_shell const &) = delete;
  auto operator=(wizard_shell const &) -> wizard_shell & = delete;
  ~wizard_shell();

  // The controller or the model status changed. The tree is rebuilt on the next `update`.
  auto mark_dirty() -> void;
  // The controller changed. A change that only moves the quality thresholds updates the panel in
  // place, so a slider that is being dragged stays. Any other change is built on the next `update`.
  auto phase_changed() -> void;
  // Rebuilds the screens if something changed, gives finished images to the grid, and moves the
  // busy bar. Call it once per frame, before layout.
  auto update() -> void;

  // Timers for the messages that go away by themselves. Without them a message stays up until
  // the next one replaces it.
  auto set_timers(ui_timers *timers) -> void { timers_ = timers; }
  // A short message at the bottom of the window that goes away after a few seconds.
  auto show_toast(std::string const &text) -> void;

  // Opens the detail view of a photo over the screen. Another one that is open is closed first.
  auto open_detail(image_info const &image) -> void;
  auto close_detail() -> void;
  [[nodiscard]] auto detail() -> detail_view * { return detail_.get(); }

  // Asks before moving the open batch's marked photos to the Trash.
  auto confirm_trash() -> void;
  // The dialog that `confirm_trash` shows, while it is up.
  [[nodiscard]] auto trash_dialog() -> basalt::dialog *;


  [[nodiscard]] auto overlays() -> basalt::overlay_host & { return *host_; }
  [[nodiscard]] auto services() -> shell_services & { return services_; }
  // True while the screen needs another frame, such as a busy bar.
  [[nodiscard]] auto animating() const -> bool { return busy_ != nullptr; }

private:
  auto rebuild() -> void;
  auto build_body() -> std::unique_ptr<basalt::widget>;
  auto flagged_review(deletion_step step, std::string header) -> std::unique_ptr<basalt::widget>;
  [[nodiscard]] auto detail_info_for(image_info const &image) const -> detail_info;
  auto show_trash_outcome(trash_outcome const &outcome) -> void;
  auto show_message_dialog(std::string title, std::string message) -> void;

  basalt::widget_tree &tree_;
  wizard_controller &controller_;
  model_status &model_;
  image_loader &loader_;
  image_loader &master_loader_;
  shell_services services_;
  video_player_factory videos_;
  basalt::overlay_host *host_ = nullptr;
  basalt::box *frame_ = nullptr;
  basalt::progress_bar *busy_ = nullptr;
  // Declared after the widgets that it points into: it goes first on destruction.
  decoded_image_cache images_;
  trips_view_state trips_state_;
  std::unique_ptr<trips_screen> trips_;
  review_view_state review_state_;
  std::unique_ptr<flagged_review_screen> flagged_;
  std::unique_ptr<similar_review_screen> similar_;
  std::unique_ptr<deletion_review_screen> deletion_;
  std::unique_ptr<commit_summary_screen> summary_;
  basalt::button *copy_button_ = nullptr;
  float similar_scroll_ = 0;
  std::size_t built_phase_index_ = static_cast<std::size_t>(-1);
  std::uint64_t built_revision_ = 0;
  std::unique_ptr<image_grid> grid_;
  ui_timers *timers_ = nullptr;
  std::optional<basalt::widget_id> toast_;
  std::optional<ui_timers::timer_id> toast_timer_;
  std::unique_ptr<detail_view> detail_;
  std::unique_ptr<detail_view> retired_detail_;
  std::optional<basalt::widget_id> detail_overlay_;
  std::optional<basalt::widget_id> trash_dialog_;
  basalt::dialog *trash_dialog_widget_ = nullptr;
  bool was_trips_review_ = false;
  bool dirty_ = true;
};

} // namespace kustavi::gui
