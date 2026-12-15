#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "tableur/engine/result.h"

namespace tableur::io {

struct ZipEntry {
    std::string name;
    std::string data;
    bool stored = false;  // written without compression (the ODS "mimetype" entry)
};

// Writes a zip archive with the entries in the given order.
Result<void> writeZip(const std::filesystem::path& file, const std::vector<ZipEntry>& entries);

// Reads every file entry of a zip archive (directories are skipped).
Result<std::vector<ZipEntry>> readZip(const std::filesystem::path& file);

}  // namespace tableur::io
