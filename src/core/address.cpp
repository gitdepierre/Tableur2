#include "tableur/engine/address.h"

#include <cctype>
#include <cstdint>
#include <string>

namespace tableur {

std::string toA1(CellAddress address) {
    // Column letters are bijective base-26: 0 -> A, 25 -> Z, 26 -> AA.
    std::string letters;
    std::uint32_t n = static_cast<std::uint32_t>(address.column) + 1;  // 1-based column number
    while (n > 0) {
        letters.insert(letters.begin(), static_cast<char>('A' + (n - 1) % 26));
        n = (n - 1) / 26;
    }
    return letters + std::to_string(address.row + 1);
}

Result<CellAddress> parseA1(std::string_view text) {
    std::size_t pos = 0;
    std::uint32_t column = 0;
    std::size_t letterCount = 0;
    while (pos < text.size() && std::isalpha(static_cast<unsigned char>(text[pos]))) {
        const auto upper = static_cast<char>(std::toupper(static_cast<unsigned char>(text[pos])));
        column = column * 26 + static_cast<std::uint32_t>(upper - 'A' + 1);
        if (column > kMaxColumns) {
            return EngineError{EngineError::Code::OutOfRange, "column is beyond the sheet limit"};
        }
        ++pos;
        ++letterCount;
    }
    if (letterCount == 0 || pos >= text.size()) {
        return EngineError{EngineError::Code::InvalidFormula, "expected a column letter and a row number"};
    }

    std::uint64_t row = 0;
    const std::size_t digitsStart = pos;
    while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
        row = row * 10 + static_cast<std::uint64_t>(text[pos] - '0');
        if (row > kMaxRows) {
            return EngineError{EngineError::Code::OutOfRange, "row is beyond the sheet limit"};
        }
        ++pos;
    }
    if (pos == digitsStart || pos != text.size() || row == 0) {
        return EngineError{EngineError::Code::InvalidFormula, "expected a row number from 1"};
    }

    CellAddress address;
    address.column = static_cast<std::uint16_t>(column - 1);
    address.row = static_cast<std::uint32_t>(row - 1);
    return address;
}

}  // namespace tableur
