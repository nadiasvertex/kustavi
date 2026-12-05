#include "pass/trash.h"

#import <Foundation/Foundation.h>

namespace kustavi {

auto move_to_trash(const std::filesystem::path &path)
    -> std::optional<std::string> {
  @autoreleasepool {
    NSString *text = [NSString stringWithUTF8String:path.string().c_str()];
    if (text == nil) {
      return "the file name cannot be read";
    }
    NSURL *url = [NSURL fileURLWithPath:text];
    NSError *error = nil;
    // Fails, and leaves the file, on a volume without a Trash.
    if ([[NSFileManager defaultManager] trashItemAtURL:url
                                      resultingItemURL:nil
                                                 error:&error]) {
      return std::nullopt;
    }
    if (error != nil) {
      return std::string([[error localizedDescription] UTF8String]);
    }
    return "the file was not moved to the Trash";
  }
}

} // namespace kustavi
