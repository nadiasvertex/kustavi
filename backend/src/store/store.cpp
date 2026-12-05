#pragma once

#include "store/store.h"
#include "store/database.h"

#include <ctime>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kustavi::store {

/** Get the cached image paths from the database */
auto get_cached_image_paths(database &db)
    -> std::vector<std::filesystem::path> {
  std::vector<std::filesystem::path> paths;

  // Use the public prepare API from your database wrapper
  sqlite_statement stmt = db.prepare("SELECT working_image_path FROM images;");

  // Step through the rows using your wrapper's step() function
  while (stmt.step() == SQLITE_ROW) {
    // Extract text from column index 0 via the raw sqlite3_stmt pointer
    const auto *raw_text =
        reinterpret_cast<const char *>(sqlite3_column_text(stmt.raw(), 0));

    if (raw_text != nullptr) {
      paths.emplace_back(raw_text);
    }
  }

  return paths;
}

/** Get the original image paths from the database */
auto get_original_image_paths(database &db)
    -> std::vector<std::filesystem::path> {
  std::vector<std::filesystem::path> paths;

  // Use the public prepare API from your database wrapper
  sqlite_statement stmt = db.prepare("SELECT absolute_path FROM images;");

  // Step through the rows using your wrapper's step() function
  while (stmt.step() == SQLITE_ROW) {
    // Extract text from column index 0 via the raw sqlite3_stmt pointer
    const auto *raw_text =
        reinterpret_cast<const char *>(sqlite3_column_text(stmt.raw(), 0));

    if (raw_text != nullptr) {
      paths.emplace_back(raw_text);
    }
  }

  return paths;
}

/** Get every image row (id, paths, EXIF metadata) from the session index. */
auto get_image_records(database &db) -> std::vector<image_record> {
  std::vector<image_record> records;

  sqlite_statement stmt = db.prepare(
      "SELECT id, absolute_path, working_image_path, taken_unix_ms, latitude, "
      "longitude, kind, file_name, original_width, original_height, "
      "size_bytes, "
      "camera, taken_exif_ms, date_source, gps_source "
      "FROM images;");

  while (stmt.step() == SQLITE_ROW) {
    image_record record;
    sqlite3_stmt *raw = stmt.raw();

    const auto *id =
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 0));
    if (id != nullptr) {
      record.id = id;
    }
    const auto *absolute =
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 1));
    if (absolute != nullptr) {
      record.absolute_path = absolute;
    }
    const auto *working =
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 2));
    if (working != nullptr) {
      record.working_path = working;
    }
    if (sqlite3_column_type(raw, 3) == SQLITE_INTEGER) {
      record.taken_unix_ms = sqlite3_column_int64(raw, 3);
    }
    if (sqlite3_column_type(raw, 4) == SQLITE_FLOAT) {
      record.latitude = sqlite3_column_double(raw, 4);
    }
    if (sqlite3_column_type(raw, 5) == SQLITE_FLOAT) {
      record.longitude = sqlite3_column_double(raw, 5);
    }
    const auto *kind =
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 6));
    if (kind != nullptr) {
      record.kind = kind;
    }
    const auto *file_name =
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 7));
    if (file_name != nullptr) {
      record.file_name = file_name;
    }
    record.original_width = sqlite3_column_int64(raw, 8);
    record.original_height = sqlite3_column_int64(raw, 9);
    record.size_bytes = sqlite3_column_int64(raw, 10);
    const auto text_at = [&](int column) -> std::string {
      const auto *text =
          reinterpret_cast<const char *>(sqlite3_column_text(raw, column));
      return text != nullptr ? std::string(text) : std::string{};
    };
    record.camera = text_at(11);
    if (sqlite3_column_type(raw, 12) == SQLITE_INTEGER) {
      record.taken_exif_ms = sqlite3_column_int64(raw, 12);
    }
    record.date_source = text_at(13);
    record.gps_source = text_at(14);

    records.push_back(std::move(record));
  }

  return records;
}

auto update_image_metadata(database &db,
                           const std::vector<metadata_update> &updates)
    -> void {
  db.begin_transaction();
  try {
    auto stmt = db.prepare(
        "UPDATE images SET taken_unix_ms = ?, latitude = ?, longitude = ?, "
        "date_source = ?, gps_source = ? WHERE id = ?;");
    for (const auto &update : updates) {
      if (update.taken_unix_ms.has_value()) {
        stmt.bind_int64(1, *update.taken_unix_ms);
      } else {
        stmt.bind_null(1);
      }
      if (update.latitude.has_value() && update.longitude.has_value()) {
        stmt.bind_double(2, *update.latitude);
        stmt.bind_double(3, *update.longitude);
      } else {
        stmt.bind_null(2);
        stmt.bind_null(3);
      }
      if (update.date_source.empty()) {
        stmt.bind_null(4);
      } else {
        stmt.bind_text(4, update.date_source);
      }
      if (update.gps_source.empty()) {
        stmt.bind_null(5);
      } else {
        stmt.bind_text(5, update.gps_source);
      }
      stmt.bind_text(6, update.id);
      stmt.step();
      stmt.reset();
    }
    db.commit_transaction();
  } catch (...) {
    db.rollback_transaction();
    throw;
  }
}

/** Get Laplacian sharpness per image id from the quality pass results. */
auto get_quality_scores(database &db)
    -> std::unordered_map<std::string, double> {
  std::unordered_map<std::string, double> scores;

  sqlite_statement stmt = db.prepare("SELECT image_id, laplacian FROM "
                                     "quality_flags;");

  while (stmt.step() == SQLITE_ROW) {
    sqlite3_stmt *raw = stmt.raw();
    const auto *id =
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 0));
    if (id == nullptr) {
      continue;
    }
    scores.emplace(id, sqlite3_column_double(raw, 1));
  }

  return scores;
}

auto reset_session(database &db) -> void {
  db.execute("DELETE FROM images; DELETE FROM junk_flags; DELETE FROM "
             "quality_flags; DELETE FROM similar_groups; DELETE FROM "
             "video_flags; DELETE FROM user_decisions; DELETE FROM "
             "session_state;");
}

auto session_has_index(database &db) -> bool {
  auto stmt = db.prepare("SELECT 1 FROM images LIMIT 1;");
  return stmt.step() == SQLITE_ROW;
}

auto get_session_value(database &db, std::string_view key)
    -> std::optional<std::string> {
  auto stmt = db.prepare("SELECT value FROM session_state WHERE key = ?;");
  stmt.bind_text(1, std::string(key));
  if (stmt.step() != SQLITE_ROW) {
    return std::nullopt;
  }
  const auto *value =
      reinterpret_cast<const char *>(sqlite3_column_text(stmt.raw(), 0));
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string(value);
}

auto list_session_keys(database &db, std::string_view prefix)
    -> std::vector<std::string> {
  std::vector<std::string> keys;
  auto stmt =
      db.prepare("SELECT key FROM session_state WHERE substr(key, 1, ?) = ? "
                 "ORDER BY key;");
  stmt.bind_int(1, static_cast<int>(prefix.size()));
  stmt.bind_text(2, std::string(prefix));
  while (stmt.step() == SQLITE_ROW) {
    const auto *key =
        reinterpret_cast<const char *>(sqlite3_column_text(stmt.raw(), 0));
    if (key != nullptr) {
      keys.emplace_back(key);
    }
  }
  return keys;
}

auto set_session_value(database &db, std::string_view key,
                       std::string_view value) -> void {
  auto stmt = db.prepare(
      "INSERT OR REPLACE INTO session_state (key, value) VALUES (?, ?);");
  stmt.bind_text(1, std::string(key));
  stmt.bind_text(2, std::string(value));
  stmt.step();
}

auto set_wizard_step(database &db, int step) -> void {
  set_session_value(db, "wizard_step", std::to_string(step));
  set_session_value(db, "wizard_step_updated_at",
                    std::to_string(std::time(nullptr)));
}

auto get_wizard_step(database &db) -> int {
  const auto raw = get_session_value(db, "wizard_step");
  if (!raw) {
    return 0;
  }
  try {
    return std::stoi(*raw);
  } catch (const std::exception &) {
    return 0;
  }
}

auto get_user_decisions(database &db) -> std::vector<user_decision_row> {
  std::vector<user_decision_row> rows;
  auto stmt = db.prepare("SELECT image_id, decision FROM user_decisions;");
  while (stmt.step() == SQLITE_ROW) {
    const auto *id =
        reinterpret_cast<const char *>(sqlite3_column_text(stmt.raw(), 0));
    const auto *decision =
        reinterpret_cast<const char *>(sqlite3_column_text(stmt.raw(), 1));
    if (id == nullptr || decision == nullptr) {
      continue;
    }
    rows.push_back({.image_id = id,
                    .remove = std::string_view(decision) == "EXPLICIT_DELETE"});
  }
  return rows;
}

auto remove_images(database &db, const std::vector<std::string> &ids) -> void {
  db.begin_transaction();
  try {
    // The flag, group and decision rows go with their image (ON DELETE
    // CASCADE).
    auto stmt = db.prepare("DELETE FROM images WHERE id = ?;");
    for (const auto &id : ids) {
      stmt.bind_text(1, id);
      stmt.step();
      stmt.reset();
    }
    db.commit_transaction();
  } catch (...) {
    db.rollback_transaction();
    throw;
  }
}

auto replace_user_decisions(database &db,
                            const std::vector<user_decision_row> &rows)
    -> void {
  db.begin_transaction();
  try {
    db.execute("DELETE FROM user_decisions;");
    auto stmt = db.prepare("INSERT OR REPLACE INTO user_decisions (image_id, "
                           "decision, updated_at) "
                           "VALUES (?, ?, strftime('%s','now'));");
    for (const auto &row : rows) {
      stmt.bind_text(1, row.image_id);
      stmt.bind_text(2, row.remove ? "EXPLICIT_DELETE" : "EXPLICIT_KEEP");
      stmt.step();
      stmt.reset();
    }
    db.commit_transaction();
  } catch (...) {
    db.rollback_transaction();
    throw;
  }
}
} // namespace kustavi::store
