#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace kustavi {

/** Moves a file to the system Trash (the Recycle Bin on Windows).
 *
 * Never deletes the file outright: when its volume has no Trash, or the
 * system refuses, the file stays where it is.
 * @return nothing when the file moved, else why it did not.
 */
auto move_to_trash(const std::filesystem::path &path)
    -> std::optional<std::string>;

/** How the engine moves a file to the Trash: `move_to_trash`, or a stand-in
 * that a test gives it. */
using trash_function =
    std::function<std::optional<std::string>(const std::filesystem::path &)>;

} // namespace kustavi
