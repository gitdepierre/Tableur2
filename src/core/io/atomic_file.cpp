#include "atomic_file.h"

#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <string>

namespace tableur::io {

Result<void> replaceFileAtomically(const std::filesystem::path& file,
                                   const std::function<Result<void>(const std::filesystem::path&)>& write) {
    static std::atomic<unsigned> counter{0};
    const std::filesystem::path folder = file.has_parent_path() ? file.parent_path() : std::filesystem::path(".");
    const std::filesystem::path temporary =
        folder / ("." + file.filename().string() + ".tmp-" + std::to_string(::getpid()) + "-" +
                  std::to_string(counter++));

    if (auto written = write(temporary); !written) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return written.error();
    }

    // Make sure the bytes are on disk before the rename, so a crash cannot leave a short file.
    const int fd = ::open(temporary.c_str(), O_RDONLY);
    if (fd < 0 || ::fsync(fd) != 0) {
        if (fd >= 0) ::close(fd);
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return EngineError{EngineError::Code::IoFailed, "cannot sync the file to disk"};
    }
    ::close(fd);

    std::error_code ec;
    std::filesystem::rename(temporary, file, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return EngineError{EngineError::Code::IoFailed, "cannot replace the file"};
    }
    return {};
}

}  // namespace tableur::io
