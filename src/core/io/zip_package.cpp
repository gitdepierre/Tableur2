#include "zip_package.h"

#include <zip.h>

#include <cstring>
#include <system_error>

namespace tableur::io {
namespace {

EngineError ioError(const char* message) {
    return EngineError{EngineError::Code::IoFailed, message};
}

EngineError corruptError(const char* message) {
    return EngineError{EngineError::Code::CorruptFile, message};
}

}  // namespace

Result<void> writeZip(const std::filesystem::path& file, const std::vector<ZipEntry>& entries) {
    int error = 0;
    zip_t* archive = zip_open(file.c_str(), ZIP_CREATE | ZIP_TRUNCATE, &error);
    if (!archive) return ioError("cannot create the package file");

    // The entry data must stay valid until zip_close, so `entries` outlives the archive.
    for (const ZipEntry& entry : entries) {
        zip_source_t* source = zip_source_buffer(archive, entry.data.data(), entry.data.size(), 0);
        if (!source) {
            zip_discard(archive);
            return ioError("cannot add an entry to the package");
        }
        const zip_int64_t index = zip_file_add(archive, entry.name.c_str(), source, ZIP_FL_ENC_UTF_8);
        if (index < 0) {
            zip_source_free(source);
            zip_discard(archive);
            return ioError("cannot add an entry to the package");
        }
        if (entry.stored) {
            zip_set_file_compression(archive, static_cast<zip_uint64_t>(index), ZIP_CM_STORE, 0);
        }
    }
    if (zip_close(archive) != 0) {
        zip_discard(archive);
        return ioError("cannot write the package file");
    }
    return {};
}

Result<std::vector<ZipEntry>> readZip(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return ioError("the file does not exist");

    int error = 0;
    zip_t* archive = zip_open(file.c_str(), ZIP_RDONLY, &error);
    if (!archive) return corruptError("the file is not a valid package");

    std::vector<ZipEntry> entries;
    const zip_int64_t count = zip_get_num_entries(archive, 0);
    for (zip_int64_t i = 0; i < count; ++i) {
        zip_stat_t stat;
        zip_stat_init(&stat);
        if (zip_stat_index(archive, static_cast<zip_uint64_t>(i), 0, &stat) != 0 ||
            !(stat.valid & ZIP_STAT_NAME) || !(stat.valid & ZIP_STAT_SIZE)) {
            zip_close(archive);
            return corruptError("the package directory is damaged");
        }
        const std::string name = stat.name;
        if (!name.empty() && name.back() == '/') continue;  // directory entry

        zip_file_t* handle = zip_fopen_index(archive, static_cast<zip_uint64_t>(i), 0);
        if (!handle) {
            zip_close(archive);
            return corruptError("an entry of the package cannot be read");
        }
        ZipEntry entry;
        entry.name = name;
        entry.data.resize(stat.size);
        const zip_int64_t got = zip_fread(handle, entry.data.data(), stat.size);
        zip_fclose(handle);
        if (got < 0 || static_cast<zip_uint64_t>(got) != stat.size) {
            zip_close(archive);
            return corruptError("an entry of the package is truncated");
        }
        entries.push_back(std::move(entry));
    }
    zip_close(archive);
    return entries;
}

}  // namespace tableur::io
