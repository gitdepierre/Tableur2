#pragma once

#include <filesystem>
#include <functional>

#include "tableur/engine/result.h"

namespace tableur::io {

// Creates the file by writing a temporary file next to it, syncing it, and renaming it over the target.
// An interrupted save leaves the previous file intact (FR-F03). `write` receives the temporary path.
Result<void> replaceFileAtomically(const std::filesystem::path& file,
                                   const std::function<Result<void>(const std::filesystem::path&)>& write);

}  // namespace tableur::io
