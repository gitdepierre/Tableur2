#pragma once

#include <vector>

#include "tableur/engine/cell_style.h"
#include "tableur/engine/style_id.h"

namespace tableur {

// Stores each distinct cell style once (ADR-0016). Cells hold a StyleId into this pool. The pool only
// grows, so an id stays valid after undo or redo. Id 0 is the default style.
class StylePool {
public:
    StylePool() : styles_{CellStyle{}} {}

    StyleId intern(const CellStyle& style) {
        for (std::size_t i = 0; i < styles_.size(); ++i) {
            if (styles_[i] == style) return StyleId{static_cast<std::uint32_t>(i)};
        }
        styles_.push_back(style);
        return StyleId{static_cast<std::uint32_t>(styles_.size() - 1)};
    }

    const CellStyle& get(StyleId id) const {
        return id.value < styles_.size() ? styles_[id.value] : styles_.front();
    }

    const std::vector<CellStyle>& all() const { return styles_; }

private:
    std::vector<CellStyle> styles_;
};

}  // namespace tableur
