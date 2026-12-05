#pragma once

#include "core/backend_error.h"
#include "core/domain.h"
#include "core/wizard_step.h"

#include "proto/service.pb.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace kustavi::gui {

// The coarse stages in the step indicator. Passes run in any order, so the indicator shows where
// the user is in the overall flow and not which pass is running.
enum class wizard_stage : std::uint8_t { select, organize, review, copy };

inline constexpr int wizard_stage_count = 4;

[[nodiscard]] constexpr auto label_of(wizard_stage stage) -> std::string_view {
  constexpr std::array labels{"Select", "Organize", "Review", "Copy"};
  return labels[static_cast<std::size_t>(stage)];
}

// S0: the start screen.
struct wizard_start {};

// S1: a folder scan in flight.
struct wizard_scanning {
  std::string folder;
  std::uint32_t files_seen = 0;
  std::uint32_t images_found = 0;
  std::string current_path;
};

// S0-B: the folder holds a saved session, and the user chooses to resume or start fresh.
struct wizard_session_restore {
  std::string folder;
  std::uint32_t image_count = 0;
  // The step index that the back end recorded before the previous exit.
  int saved_step_index = 0;
};

// S2: the scan finished and the user checks the result.
struct wizard_confirm_folder {
  std::string folder;
  std::uint32_t image_count = 0;
  // "<id>: <reason>" for each image file that could not be read.
  std::vector<std::string> scan_errors;
};

// The scan found no images.
struct wizard_no_images {
  std::string folder;
};

// The trips pass is running.
struct wizard_trips_running {
  std::uint32_t done = 0;
  std::uint32_t total = 0;
};

// The trips review: the clustering with the user's edits laid over it.
struct wizard_trips_review {
  // The effective trips in order of start time, grouped by folder name.
  std::vector<trip_info> trips;
  std::vector<trip_folder_info> folders;
  // The photos in no trip, in scan order.
  std::vector<std::string> unassigned_ids;
  // Photos that the back end clustered and a step has since marked for deletion.
  int marked_count = 0;
};

// The quality pass is running.
struct wizard_quality_running {
  std::uint32_t done = 0;
  std::uint32_t total = 0;
};

// The quality review of the photos that the pass flagged.
struct wizard_quality_review {
  int flagged_count = 0;
  int total_images = 0;
  // The thresholds differ from the ones of the last run, so a new run can change the result.
  bool rerun_enabled = false;
  // What the stored metrics flag at the thresholds now; nothing before the first answer.
  std::optional<int> preview_flagged;
};

// Waiting for the vision model before the junk pass can start.
struct wizard_junk_prep {};

struct wizard_junk_running {
  std::uint32_t done = 0;
  std::uint32_t total = 0;
  // The measured cost of one photo on this machine, once enough photos have been done.
  std::optional<double> seconds_per_image;
  std::optional<time_ms> estimated_completion;
};

struct wizard_junk_review {
  int flagged_count = 0;
  int total_images = 0;
};

struct wizard_similar_running {
  std::uint32_t done = 0;
  std::uint32_t total = 0;
};

struct wizard_similar_review {
  int group_count = 0;
  int marked_count = 0;
};

struct wizard_video_running {
  std::uint32_t done = 0;
  std::uint32_t total = 0;
};

struct wizard_video_review {
  int flagged_count = 0;
  int total_videos = 0;
};

// The hub: pick a batch, run any passes on it in any order, and open their reviews.
struct wizard_batch_menu {
  std::vector<batch_summary> batches;
  // The batch whose passes show; nothing before one is chosen.
  std::optional<std::string> selected_key;
  // Photos marked for deletion by any pass or by the user.
  int marked_count = 0;
  int total_images = 0;
};

// The final review of everything that is marked for deletion, before the commit.
struct wizard_deletion_review {
  int marked_count = 0;
};

// The commit summary: what is kept, where it goes, and whether it fits.
struct wizard_commit_summary {
  int keep_count = 0;
  std::uint64_t keep_bytes = 0;
  // Photos marked for deletion by any step. They stay in the source folder.
  int left_behind_count = 0;
  std::string destination;
  // Size and free space for `destination`; nothing until the back end has answered for it.
  std::optional<EstimateCommitResponse> estimate;

  // True once the estimate is in and the destination has room.
  [[nodiscard]] auto space_confirmed() const -> bool { return estimate && estimate->fits(); }
};

// The copy is running.
struct wizard_committing {
  std::uint32_t done = 0;
  std::uint32_t total = 0;
  std::string current_name;
  std::uint64_t done_bytes = 0;
  std::uint64_t total_bytes = 0;
};

// The copy ended.
struct wizard_done {
  std::uint32_t copied_count = 0;
  // Names that collided with a file of different content.
  std::uint32_t skipped_count = 0;
  // Items that the destination already held.
  std::uint32_t already_present_count = 0;
  std::string destination;
  std::vector<std::string> errors;
  // Photos this session moved to the Trash before the copy.
  int trashed_count = 0;
};

// A call ended in an error. `step_index` is where the user was, for the step indicator.
struct wizard_failed {
  backend_error error;
  int step_index = 0;
};

using wizard_phase = std::variant<wizard_start, wizard_scanning, wizard_session_restore,
                                  wizard_confirm_folder, wizard_no_images, wizard_trips_running,
                                  wizard_trips_review, wizard_quality_running,
                                  wizard_quality_review, wizard_junk_prep, wizard_junk_running,
                                  wizard_junk_review, wizard_similar_running,
                                  wizard_similar_review, wizard_video_running,
                                  wizard_video_review, wizard_batch_menu, wizard_deletion_review,
                                  wizard_commit_summary, wizard_committing, wizard_done,
                                  wizard_failed>;

// The step that the back end saves for a resume.
[[nodiscard]] auto step_index_of(wizard_phase const &phase) -> int;

// The indicator position over `wizard_stage`; `wizard_stage_count` means every stage is done.
[[nodiscard]] auto stage_index_of(wizard_phase const &phase) -> int;

// The same mapping from a step index.
[[nodiscard]] constexpr auto stage_index_of_step(int step_index) -> int {
  if (step_index <= 0) {
    return static_cast<int>(wizard_stage::select);
  }
  if (step_index <= 4) {
    return static_cast<int>(wizard_stage::review);
  }
  if (step_index == 5) {
    return static_cast<int>(wizard_stage::organize);
  }
  if (step_index == 6) {
    return static_cast<int>(wizard_stage::copy);
  }
  return wizard_stage_count;
}

} // namespace kustavi::gui
