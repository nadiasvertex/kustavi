#include "engine.h"

#include "pass/related_files.h"
#include "pass/trash.h"
#include "store/store.h"

#include <spdlog/spdlog.h>

#include <charconv>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace kustavi {
namespace fs = std::filesystem;

namespace {

auto size_of(const fs::path &path) -> std::uint64_t {
  std::error_code error;
  const auto size = fs::file_size(path, error);
  return error ? 0 : size;
}

} // namespace

auto engine::trash_images(const TrashImagesRequest *request,
                          TrashImagesResponse *response) -> status {
  if (const auto err = require_session()) {
    return *err;
  }
  if (const auto err = try_begin_pass()) {
    return *err;
  }
  pass_guard guard(pass_active_, true);

  std::unordered_map<std::string, store::image_record> records;
  try {
    for (auto &record : store::get_image_records(session_db_)) {
      auto id = record.id;
      records.emplace(std::move(id), std::move(record));
    }
  } catch (const std::exception &e) {
    return {status_code::internal,
            std::string("failed to read session: ") + e.what()};
  }

  const auto fail = [response](const std::string &id, std::string message) {
    auto *failure = response->add_failures();
    failure->set_image_id(id);
    failure->set_message(std::move(message));
  };
  std::vector<std::string> trashed;
  std::uint64_t bytes = 0;
  for (const auto &id : request->image_ids()) {
    const auto found = records.find(id);
    if (found == records.end()) {
      fail(id, "not found in session");
      continue;
    }
    const auto &primary = found->second.absolute_path;
    // Found before the photo moves, while its siblings still sit beside it.
    const auto companions = find_companions(primary);
    const auto primary_size = size_of(primary);
    if (const auto error = trash_(primary)) {
      fail(id, *error);
      continue;
    }
    bytes += primary_size;
    trashed.push_back(id);
    for (const auto &companion : companions) {
      const auto companion_size = size_of(companion);
      if (const auto error = trash_(companion)) {
        fail(id, companion.filename().string() + ": " + *error);
      } else {
        bytes += companion_size;
      }
    }
    // The working copy belongs to the app's cache, so it is deleted.
    std::error_code ignored;
    fs::remove(found->second.working_path, ignored);
  }

  try {
    store::remove_images(session_db_, trashed);
    unsigned int before = 0;
    if (auto const stored =
            store::get_session_value(session_db_, store::trashed_count_key)) {
      std::from_chars(stored->data(), stored->data() + stored->size(), before);
    }
    store::set_session_value(
        session_db_, store::trashed_count_key,
        std::to_string(before + static_cast<unsigned int>(trashed.size())));
  } catch (const std::exception &e) {
    // The files are in the Trash already; a resume would list them as gone.
    spdlog::error("failed to remove trashed images from the session: {}",
                  e.what());
  }
  spdlog::info("moved {} of {} photos to the Trash", trashed.size(),
               request->image_ids_size());
  for (auto &id : trashed) {
    response->add_trashed_ids(std::move(id));
  }
  response->set_trashed_bytes(bytes);
  return ok_status();
}

} // namespace kustavi
