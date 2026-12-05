#pragma once

#include "store/database.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace kustavi::store {

/** One row of the session's image index. */
struct image_record {
  std::string id;
  std::filesystem::path absolute_path;
  std::filesystem::path working_path;
  std::optional<std::int64_t> taken_unix_ms;
  std::optional<double> latitude;
  std::optional<double> longitude;
  std::string kind = "photo"; //! "photo" or "video"
  std::string file_name;
  std::int64_t original_width = 0;
  std::int64_t original_height = 0;
  std::int64_t size_bytes = 0;
  std::string camera; //! EXIF make/model; may be empty.
  std::optional<std::int64_t>
      taken_exif_ms; //! Capture time as read from the file.
  std::string
      date_source; //! "exif", "filename", "modified", "exif+offset" or empty.
  std::string gps_source; //! "exif", "inferred" or empty.
};

/** Repaired date and position for one image, as written back to the index. */
struct metadata_update {
  std::string id;
  std::optional<std::int64_t> taken_unix_ms;
  std::optional<double> latitude;
  std::optional<double> longitude;
  std::string date_source;
  std::string gps_source;
};

/** One persisted keep/delete choice. */
struct user_decision_row {
  std::string image_id;
  bool remove = false; //! true = EXPLICIT_DELETE, false = EXPLICIT_KEEP
};

/** Get the cached image paths from the database */
auto get_cached_image_paths(database &db) -> std::vector<std::filesystem::path>;

/** Get the original image paths from the database */
auto get_original_image_paths(database &db)
    -> std::vector<std::filesystem::path>;

/** Get every image row (id, paths, EXIF metadata) from the session index. */
auto get_image_records(database &db) -> std::vector<image_record>;

/** Write repaired dates and positions back to `images` (one transaction).
 * Leaves the original EXIF capture time (`taken_exif_ms`) untouched. */
auto update_image_metadata(database &db,
                           const std::vector<metadata_update> &updates) -> void;

/** Get Laplacian sharpness per image id from the quality pass results. */
auto get_quality_scores(database &db)
    -> std::unordered_map<std::string, double>;

/** The session value that counts the photos moved to the Trash. */
inline constexpr std::string_view trashed_count_key = "trashed_count";

/** Takes images out of the session, with every pass result and decision
 * about them (one transaction). */
auto remove_images(database &db, const std::vector<std::string> &ids) -> void;

/** Clear all of the data from the database. */
auto reset_session(database &db) -> void;

/** True when the session already holds a scanned image index. */
auto session_has_index(database &db) -> bool;

/** Read one `session_state` value, or nullopt when the key is absent. */
auto get_session_value(database &db, std::string_view key)
    -> std::optional<std::string>;

/** Keys in `session_state` that start with `prefix`, in key order. */
auto list_session_keys(database &db, std::string_view prefix)
    -> std::vector<std::string>;

/** Upsert one `session_state` key/value pair. */
auto set_session_value(database &db, std::string_view key,
                       std::string_view value) -> void;

/**
 * Record the wizard's current step (a `WizardStep` index) plus a wall-clock
 * timestamp, so a later launch can offer to resume at that step.
 */
auto set_wizard_step(database &db, int step) -> void;

/** The saved wizard step, or 0 when none was recorded. */
auto get_wizard_step(database &db) -> int;

/** Every persisted keep/delete choice. */
auto get_user_decisions(database &db) -> std::vector<user_decision_row>;

/** Replace the whole `user_decisions` table with `rows` (one transaction). */
auto replace_user_decisions(database &db,
                            const std::vector<user_decision_row> &rows) -> void;

} // namespace kustavi::store
