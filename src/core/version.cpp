#include "tableur/engine/version.h"

namespace tableur {

std::string_view engineVersion() noexcept {
    return kEngineVersion;
}

}  // namespace tableur
