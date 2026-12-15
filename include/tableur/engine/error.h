#pragma once

#include <string>
#include <string_view>

namespace tableur {

// Error values a formula cell can hold (PRD FR-M03).
enum class ErrorValue { Div0, Value, Ref, Name, NA, Num, Null, Circ };

// Returns the display form of an error value, for example "#DIV/0!".
std::string_view errorValueText(ErrorValue error) noexcept;

// Reason a public engine call failed.
struct EngineError {
    enum class Code {
        OutOfRange,
        InvalidFormula,
        NoSuchSheet,
        NameInUse,
        InvalidName,
        LastSheet,
        NothingToUndo,
        NothingToRedo,
        IoFailed,
        CorruptFile,
        UnsupportedVersion,
        ReadOnly  // the workbook was opened read-only, so it cannot change or be saved (FR-F13)
    };

    Code code;
    std::string message;  // English, for logs and tests. The UI maps codes to its own strings.

    friend bool operator==(const EngineError&, const EngineError&) = default;
};

}  // namespace tableur
