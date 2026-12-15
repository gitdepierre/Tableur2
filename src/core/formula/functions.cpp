#include "functions.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "../cell_input.h"
#include "../display.h"

namespace tableur::formula {
namespace {

using Args = std::vector<Operand>;

CellValue num(double v) { return CellValue::number(v); }
CellValue err(ErrorValue e) { return CellValue::error(e); }

// ---- Argument helpers ------------------------------------------------------------------------

// Scalar value of an argument. Ranges give #VALUE! here.
CellValue scalarArg(const Operand& arg, Evaluator& ev) { return ev.valueOf(arg); }

// Number of a scalar, or an error value to return instead.
std::optional<double> numberArg(const CellValue& v, CellValue& error) {
    if (v.kind() == CellKind::Error) {
        error = v;
        return std::nullopt;
    }
    if (v.kind() == CellKind::Number) return *v.asNumber();
    if (v.kind() == CellKind::Boolean) return *v.asBoolean() ? 1.0 : 0.0;
    if (v.kind() == CellKind::Empty) return 0.0;
    if (const auto text = v.asText()) {
        if (const auto n = parseNumber(*text)) return *n;
    }
    error = err(ErrorValue::Value);
    return std::nullopt;
}

// Visits every value in the arguments: each cell of a range, or each scalar.
// Stops and returns an error value as soon as one is found.
std::optional<CellValue> visitValues(const Args& args, Evaluator& ev,
                                     const std::function<void(const CellValue&)>& fn) {
    for (const Operand& arg : args) {
        if (const auto* range = std::get_if<RangeValue>(&arg)) {
            std::optional<CellValue> failure;
            ev.forEachCell(*range, [&](const CellValue& v) {
                if (v.kind() == CellKind::Error && !failure) failure = v;
                if (!failure) fn(v);
            });
            if (failure) return failure;
        } else {
            const CellValue v = scalarArg(arg, ev);
            if (v.kind() == CellKind::Error) return v;
            fn(v);
        }
    }
    return std::nullopt;
}

// Numbers in the arguments. Text and booleans inside ranges are skipped, as in Calc.
std::optional<CellValue> sumNumbers(const Args& args, Evaluator& ev, double& total, std::uint64_t& count) {
    total = 0.0;
    count = 0;
    return visitValues(args, ev, [&](const CellValue& v) {
        if (v.kind() == CellKind::Number) {
            total += *v.asNumber();
            ++count;
        }
    });
}

// Number from an argument that is a scalar, with the range case treated as a scalar error.
std::optional<double> scalarNumber(const Args& args, std::size_t index, Evaluator& ev, CellValue& error) {
    return numberArg(scalarArg(args[index], ev), error);
}

// Integer value of a number argument, truncated toward zero.
std::optional<std::int64_t> integerArg(const Args& args, std::size_t index, Evaluator& ev, CellValue& error) {
    const auto n = scalarNumber(args, index, ev, error);
    if (!n) return std::nullopt;
    return static_cast<std::int64_t>(std::trunc(*n));
}

// Text of a scalar, numbers included. Errors are returned through `error`.
std::optional<std::string> textArg(const Operand& arg, Evaluator& ev, CellValue& error) {
    const CellValue v = scalarArg(arg, ev);
    if (v.kind() == CellKind::Error) {
        error = v;
        return std::nullopt;
    }
    return displayText(v);
}

// ---- UTF-8 character helpers (text functions count characters, not bytes) --------------------

std::size_t charCount(const std::string& s) {
    std::size_t n = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) ++n;
    }
    return n;
}

// Byte offset of the character with index `chars` (0-based), or the size when past the end.
std::size_t byteOffset(const std::string& s, std::size_t chars) {
    std::size_t seen = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (seen == chars) return i;
            ++seen;
        }
    }
    return s.size();
}

std::string substrChars(const std::string& s, std::size_t start, std::size_t count) {
    const std::size_t from = byteOffset(s, start);
    const std::size_t to = byteOffset(s, start + count);
    return s.substr(from, to - from);
}

// ---- Date helpers (serial numbers count days from 1899-12-30, as in Calc) --------------------

std::int64_t daysFromCivil(std::int64_t y, unsigned m, unsigned d) {
    y -= m <= 2 ? 1 : 0;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civilFromDays(std::int64_t z, std::int64_t& y, unsigned& m, unsigned& d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t year = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = year + (m <= 2 ? 1 : 0);
}

constexpr std::int64_t kSerialEpoch = -25569;  // daysFromCivil(1970,1,1) - daysFromCivil(1899,12,30)

// Serial day number of a date given by its parts. Months and days outside their usual range roll over.
double serialFromDate(std::int64_t year, std::int64_t month, std::int64_t day) {
    if (year >= 0 && year < 1900) year += 1900;
    std::int64_t monthIndex = month - 1;
    year += monthIndex >= 0 ? monthIndex / 12 : -((11 - monthIndex) / 12);
    monthIndex = ((monthIndex % 12) + 12) % 12;
    const std::int64_t days = daysFromCivil(year, static_cast<unsigned>(monthIndex + 1), 1) + (day - 1);
    return static_cast<double>(days - (daysFromCivil(1970, 1, 1) + kSerialEpoch));
}

// Calendar parts of a serial day number (the time of day is ignored).
void dateFromSerial(double serial, std::int64_t& year, unsigned& month, unsigned& day) {
    const std::int64_t days = static_cast<std::int64_t>(std::floor(serial));
    civilFromDays(days + daysFromCivil(1970, 1, 1) + kSerialEpoch, year, month, day);
}

// ---- Functions -------------------------------------------------------------------------------

CellValue fnSum(const Args& args, Evaluator& ev) {
    double total;
    std::uint64_t count;
    if (auto failure = sumNumbers(args, ev, total, count)) return *failure;
    return num(total);
}

CellValue fnAverage(const Args& args, Evaluator& ev) {
    double total;
    std::uint64_t count;
    if (auto failure = sumNumbers(args, ev, total, count)) return *failure;
    if (count == 0) return err(ErrorValue::Div0);
    return num(total / static_cast<double>(count));
}

// Shared by MIN and MAX. Returns 0 when there are no numbers, as Calc does.
CellValue extreme(const Args& args, Evaluator& ev, bool wantMax) {
    std::optional<double> best;
    if (auto failure = visitValues(args, ev, [&](const CellValue& v) {
            if (v.kind() != CellKind::Number) return;
            const double x = *v.asNumber();
            if (!best || (wantMax ? x > *best : x < *best)) best = x;
        })) {
        return *failure;
    }
    return num(best.value_or(0.0));
}

CellValue fnMin(const Args& args, Evaluator& ev) { return extreme(args, ev, false); }
CellValue fnMax(const Args& args, Evaluator& ev) { return extreme(args, ev, true); }

CellValue fnCount(const Args& args, Evaluator& ev) {
    std::uint64_t count = 0;
    if (auto failure = visitValues(args, ev, [&](const CellValue& v) {
            if (v.kind() == CellKind::Number) ++count;
        })) {
        return *failure;
    }
    return num(static_cast<double>(count));
}

CellValue fnCounta(const Args& args, Evaluator& ev) {
    std::uint64_t count = 0;
    for (const Operand& arg : args) {
        if (const auto* range = std::get_if<RangeValue>(&arg)) {
            ev.forEachCell(*range, [&](const CellValue& v) {
                if (v.kind() != CellKind::Empty) ++count;
            });
        } else if (ev.valueOf(arg).kind() != CellKind::Empty) {
            ++count;
        }
    }
    return num(static_cast<double>(count));
}

// Logical value of a scalar for AND, OR and NOT. Text that is not TRUE or FALSE gives #VALUE!.
std::optional<bool> logicalArg(const CellValue& v, CellValue& error) {
    switch (v.kind()) {
        case CellKind::Boolean: return *v.asBoolean();
        case CellKind::Number: return *v.asNumber() != 0.0;
        case CellKind::Error: error = v; return std::nullopt;
        case CellKind::Text: {
            std::string upperText = *v.asText();
            for (char& c : upperText) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (upperText == "TRUE") return true;
            if (upperText == "FALSE") return false;
            error = err(ErrorValue::Value);
            return std::nullopt;
        }
        default: error = err(ErrorValue::Value); return std::nullopt;
    }
}

// Collects logical values for AND and OR. Ranges skip text and blanks, as in Calc.
std::optional<CellValue> logicalValues(const Args& args, Evaluator& ev, std::vector<bool>& values) {
    for (const Operand& arg : args) {
        if (const auto* range = std::get_if<RangeValue>(&arg)) {
            std::optional<CellValue> failure;
            ev.forEachCell(*range, [&](const CellValue& v) {
                if (failure) return;
                if (v.kind() == CellKind::Error) { failure = v; return; }
                if (v.kind() == CellKind::Boolean || v.kind() == CellKind::Number) {
                    values.push_back(v.kind() == CellKind::Boolean ? *v.asBoolean() : *v.asNumber() != 0.0);
                }
            });
            if (failure) return failure;
        } else {
            CellValue error;
            const auto value = logicalArg(ev.valueOf(arg), error);
            if (!value) return error;
            values.push_back(*value);
        }
    }
    return std::nullopt;
}

CellValue fnAnd(const Args& args, Evaluator& ev) {
    std::vector<bool> values;
    if (auto failure = logicalValues(args, ev, values)) return *failure;
    if (values.empty()) return err(ErrorValue::Value);
    return CellValue::boolean(std::all_of(values.begin(), values.end(), [](bool b) { return b; }));
}

CellValue fnOr(const Args& args, Evaluator& ev) {
    std::vector<bool> values;
    if (auto failure = logicalValues(args, ev, values)) return *failure;
    if (values.empty()) return err(ErrorValue::Value);
    return CellValue::boolean(std::any_of(values.begin(), values.end(), [](bool b) { return b; }));
}

CellValue fnNot(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto value = logicalArg(scalarArg(args[0], ev), error);
    if (!value) return error;
    return CellValue::boolean(!*value);
}

// Rounds to `digits` decimal places using `round` on the scaled value.
template <typename RoundFn>
CellValue roundWith(const Args& args, Evaluator& ev, RoundFn round) {
    if (args.empty() || args.size() > 2) return err(ErrorValue::Value);
    CellValue error;
    const auto x = scalarNumber(args, 0, ev, error);
    if (!x) return error;
    std::int64_t digits = 0;
    if (args.size() == 2) {
        const auto d = integerArg(args, 1, ev, error);
        if (!d) return error;
        digits = *d;
    }
    const double factor = std::pow(10.0, static_cast<double>(digits));
    const double scaled = *x * factor;
    if (!std::isfinite(scaled)) return *x == 0.0 ? num(0.0) : err(ErrorValue::Num);
    return num(round(scaled) / factor);
}

CellValue fnRound(const Args& args, Evaluator& ev) {
    // Round half away from zero, as spreadsheets do.
    return roundWith(args, ev, [](double v) { return std::copysign(std::floor(std::fabs(v) + 0.5), v); });
}
CellValue fnRoundUp(const Args& args, Evaluator& ev) {
    return roundWith(args, ev, [](double v) { return std::copysign(std::ceil(std::fabs(v)), v); });
}
CellValue fnRoundDown(const Args& args, Evaluator& ev) {
    return roundWith(args, ev, [](double v) { return std::trunc(v); });
}

CellValue fnAbs(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto x = scalarNumber(args, 0, ev, error);
    return x ? num(std::fabs(*x)) : error;
}

CellValue fnInt(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto x = scalarNumber(args, 0, ev, error);
    return x ? num(std::floor(*x)) : error;
}

CellValue fnMod(const Args& args, Evaluator& ev) {
    if (args.size() != 2) return err(ErrorValue::Value);
    CellValue error;
    const auto n = scalarNumber(args, 0, ev, error);
    if (!n) return error;
    const auto d = scalarNumber(args, 1, ev, error);
    if (!d) return error;
    if (*d == 0.0) return err(ErrorValue::Div0);
    return num(*n - *d * std::floor(*n / *d));
}

CellValue fnPower(const Args& args, Evaluator& ev) {
    if (args.size() != 2) return err(ErrorValue::Value);
    CellValue error;
    const auto x = scalarNumber(args, 0, ev, error);
    if (!x) return error;
    const auto y = scalarNumber(args, 1, ev, error);
    if (!y) return error;
    if (*x == 0.0 && *y < 0.0) return err(ErrorValue::Div0);
    if (*x < 0.0 && std::floor(*y) != *y) return err(ErrorValue::Num);
    const double result = std::pow(*x, *y);
    return std::isfinite(result) ? num(result) : err(ErrorValue::Num);
}

CellValue fnSqrt(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto x = scalarNumber(args, 0, ev, error);
    if (!x) return error;
    if (*x < 0.0) return err(ErrorValue::Num);
    return num(std::sqrt(*x));
}

CellValue fnLen(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto text = textArg(args[0], ev, error);
    if (!text) return error;
    return num(static_cast<double>(charCount(*text)));
}

// LEFT, RIGHT and MID share one shape: text, start, count.
CellValue fnLeft(const Args& args, Evaluator& ev) {
    if (args.empty() || args.size() > 2) return err(ErrorValue::Value);
    CellValue error;
    const auto text = textArg(args[0], ev, error);
    if (!text) return error;
    std::int64_t count = 1;
    if (args.size() == 2) {
        const auto n = integerArg(args, 1, ev, error);
        if (!n) return error;
        count = *n;
    }
    if (count < 0) return err(ErrorValue::Value);
    return CellValue::text(substrChars(*text, 0, static_cast<std::size_t>(count)));
}

CellValue fnRight(const Args& args, Evaluator& ev) {
    if (args.empty() || args.size() > 2) return err(ErrorValue::Value);
    CellValue error;
    const auto text = textArg(args[0], ev, error);
    if (!text) return error;
    std::int64_t count = 1;
    if (args.size() == 2) {
        const auto n = integerArg(args, 1, ev, error);
        if (!n) return error;
        count = *n;
    }
    if (count < 0) return err(ErrorValue::Value);
    const std::size_t total = charCount(*text);
    const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(count), total);
    return CellValue::text(substrChars(*text, total - take, take));
}

CellValue fnMid(const Args& args, Evaluator& ev) {
    if (args.size() != 3) return err(ErrorValue::Value);
    CellValue error;
    const auto text = textArg(args[0], ev, error);
    if (!text) return error;
    const auto start = integerArg(args, 1, ev, error);
    if (!start) return error;
    const auto count = integerArg(args, 2, ev, error);
    if (!count) return error;
    if (*start < 1 || *count < 0) return err(ErrorValue::Value);
    return CellValue::text(substrChars(*text, static_cast<std::size_t>(*start - 1), static_cast<std::size_t>(*count)));
}

// ASCII case change. Non-ASCII letters are left as they are.
CellValue changeCase(const Args& args, Evaluator& ev, bool toUpper) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    auto text = textArg(args[0], ev, error);
    if (!text) return error;
    for (char& c : *text) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc < 0x80) c = static_cast<char>(toUpper ? std::toupper(uc) : std::tolower(uc));
    }
    return CellValue::text(*text);
}

CellValue fnUpper(const Args& args, Evaluator& ev) { return changeCase(args, ev, true); }
CellValue fnLower(const Args& args, Evaluator& ev) { return changeCase(args, ev, false); }

// Removes leading and trailing spaces and collapses inner runs of spaces to one.
CellValue fnTrim(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto text = textArg(args[0], ev, error);
    if (!text) return error;
    std::string out;
    bool pendingSpace = false;
    for (char c : *text) {
        if (c == ' ') {
            pendingSpace = !out.empty();
        } else {
            if (pendingSpace) out.push_back(' ');
            pendingSpace = false;
            out.push_back(c);
        }
    }
    return CellValue::text(out);
}

CellValue fnConcatenate(const Args& args, Evaluator& ev) {
    std::string out;
    for (const Operand& arg : args) {
        if (const auto* range = std::get_if<RangeValue>(&arg)) {
            std::optional<CellValue> failure;
            ev.forEachCell(*range, [&](const CellValue& v) {
                if (v.kind() == CellKind::Error && !failure) failure = v;
                if (!failure) out += displayText(v);
            });
            if (failure) return *failure;
        } else {
            CellValue error;
            const auto text = textArg(arg, ev, error);
            if (!text) return error;
            out += *text;
        }
    }
    return CellValue::text(out);
}

double currentSerial(bool withTime) {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    const double day = serialFromDate(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    if (!withTime) return day;
    return day + (local.tm_hour * 3600.0 + local.tm_min * 60.0 + local.tm_sec) / 86400.0;
}

CellValue fnToday(const Args& args, Evaluator&) {
    if (!args.empty()) return err(ErrorValue::Value);
    return num(currentSerial(false));
}

CellValue fnNow(const Args& args, Evaluator&) {
    if (!args.empty()) return err(ErrorValue::Value);
    return num(currentSerial(true));
}

CellValue fnDate(const Args& args, Evaluator& ev) {
    if (args.size() != 3) return err(ErrorValue::Value);
    CellValue error;
    const auto y = integerArg(args, 0, ev, error);
    if (!y) return error;
    const auto m = integerArg(args, 1, ev, error);
    if (!m) return error;
    const auto d = integerArg(args, 2, ev, error);
    if (!d) return error;
    return num(serialFromDate(*y, *m, *d));
}

// YEAR, MONTH and DAY take a serial number and return one part of its date.
CellValue datePart(const Args& args, Evaluator& ev, int part) {
    if (args.size() != 1) return err(ErrorValue::Value);
    CellValue error;
    const auto serial = scalarNumber(args, 0, ev, error);
    if (!serial) return error;
    if (*serial < 0.0) return err(ErrorValue::Num);
    std::int64_t year;
    unsigned month, day;
    dateFromSerial(*serial, year, month, day);
    return num(part == 0 ? static_cast<double>(year) : part == 1 ? month : day);
}

CellValue fnYear(const Args& args, Evaluator& ev) { return datePart(args, ev, 0); }
CellValue fnMonth(const Args& args, Evaluator& ev) { return datePart(args, ev, 1); }
CellValue fnDay(const Args& args, Evaluator& ev) { return datePart(args, ev, 2); }

// Lookup along the first column (vertical) or the first row of a range. Returns the value at
// `resultIndex` (1-based) on the row or column where the key is found, or #N/A.
CellValue lookup(const CellValue& key, Evaluator& ev, const RangeValue& range, bool vertical,
                 std::int64_t resultIndex, bool exact) {
    const std::uint32_t lineCount = vertical ? ev.rowCount(range) : ev.columnCount(range);
    const std::uint32_t resultLimit = vertical ? ev.columnCount(range) : ev.rowCount(range);
    if (resultIndex < 1 || static_cast<std::uint64_t>(resultIndex) > resultLimit) return err(ErrorValue::Ref);
    const auto at = [&](std::uint32_t i) {
        return vertical ? ev.cellAt(range, i, 0) : ev.cellAt(range, 0, i);
    };
    const auto resultAt = [&](std::uint32_t i) {
        const std::uint32_t c = static_cast<std::uint32_t>(resultIndex - 1);
        return vertical ? ev.cellAt(range, i, c) : ev.cellAt(range, c, i);
    };

    std::optional<std::uint32_t> found;
    if (exact) {
        for (std::uint32_t i = 0; i < lineCount && !found; ++i) {
            const CellValue candidate = at(i);
            if (candidate.kind() != CellKind::Empty && key.kind() != CellKind::Empty &&
                compareValues(candidate, key) == 0) {
                found = i;
            }
        }
    } else {
        // Approximate: the last entry that is not greater than the key. The line is assumed sorted.
        for (std::uint32_t i = 0; i < lineCount; ++i) {
            const CellValue candidate = at(i);
            if (candidate.kind() == CellKind::Empty) continue;
            if (compareValues(candidate, key) > 0) break;
            found = i;
        }
    }
    if (!found) return err(ErrorValue::NA);
    return resultAt(*found);
}

// Shared argument handling for VLOOKUP and HLOOKUP.
CellValue lookupFunction(const Args& args, Evaluator& ev, bool vertical) {
    if (args.size() < 3 || args.size() > 4) return err(ErrorValue::Value);
    const CellValue key = scalarArg(args[0], ev);
    if (key.kind() == CellKind::Error) return key;
    const auto* range = std::get_if<RangeValue>(&args[1]);
    if (!range) return err(ErrorValue::Value);
    CellValue error;
    const auto index = integerArg(args, 2, ev, error);
    if (!index) return error;
    bool exact = false;
    if (args.size() == 4) {
        const CellValue mode = scalarArg(args[3], ev);
        CellValue modeError;
        const auto flag = logicalArg(mode, modeError);
        if (!flag) return modeError;
        exact = !*flag;
    }
    return lookup(key, ev, *range, vertical, *index, exact);
}

CellValue fnVlookup(const Args& args, Evaluator& ev) { return lookupFunction(args, ev, true); }
CellValue fnHlookup(const Args& args, Evaluator& ev) { return lookupFunction(args, ev, false); }

CellValue fnIndex(const Args& args, Evaluator& ev) {
    if (args.size() < 2 || args.size() > 3) return err(ErrorValue::Value);
    const auto* range = std::get_if<RangeValue>(&args[0]);
    if (!range) return err(ErrorValue::Value);
    CellValue error;
    const auto rowArg = integerArg(args, 1, ev, error);
    if (!rowArg) return error;
    std::int64_t row = *rowArg;
    std::int64_t column = 0;
    if (args.size() == 3) {
        const auto c = integerArg(args, 2, ev, error);
        if (!c) return error;
        column = *c;
    }
    const std::uint32_t rows = ev.rowCount(*range);
    const std::uint32_t columns = ev.columnCount(*range);
    // A single row or column with one index picks along that line.
    if (args.size() == 2 && rows == 1 && columns > 1) {
        column = row;
        row = 1;
    }
    if (args.size() == 2 && columns == 1) column = 1;
    if (row < 1 || column < 1 || row > rows || column > columns) return err(ErrorValue::Ref);
    return ev.cellAt(*range, static_cast<std::uint32_t>(row - 1), static_cast<std::uint32_t>(column - 1));
}

// MATCH with type 1 (largest not above the key, ascending), 0 (exact) or -1 (smallest not below, descending).
CellValue fnMatch(const Args& args, Evaluator& ev) {
    if (args.size() < 2 || args.size() > 3) return err(ErrorValue::Value);
    const CellValue key = scalarArg(args[0], ev);
    if (key.kind() == CellKind::Error) return key;
    const auto* range = std::get_if<RangeValue>(&args[1]);
    if (!range) return err(ErrorValue::Value);
    CellValue error;
    std::int64_t type = 1;
    if (args.size() == 3) {
        const auto t = integerArg(args, 2, ev, error);
        if (!t) return error;
        type = *t;
    }
    // Searches the cells of the range in row-major order, as a single line.
    std::vector<CellValue> line;
    ev.forEachCell(*range, [&](const CellValue& v) { line.push_back(v); });

    std::optional<std::size_t> found;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i].kind() == CellKind::Empty) continue;
        const int c = compareValues(line[i], key);
        if (type == 0 && c == 0) { found = i; break; }
        if (type > 0 && c <= 0) found = i;
        if (type < 0 && c >= 0) found = i;
        if (type > 0 && c > 0) break;
        if (type < 0 && c < 0) break;
    }
    if (!found) return err(ErrorValue::NA);
    return num(static_cast<double>(*found + 1));
}

// IS-functions. ISERROR is true for every error value, including #N/A.
CellValue fnIsError(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    return CellValue::boolean(scalarArg(args[0], ev).kind() == CellKind::Error);
}

CellValue fnIsBlank(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    return CellValue::boolean(scalarArg(args[0], ev).kind() == CellKind::Empty);
}

CellValue fnIsNumber(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    return CellValue::boolean(scalarArg(args[0], ev).kind() == CellKind::Number);
}

CellValue fnIsText(const Args& args, Evaluator& ev) {
    if (args.size() != 1) return err(ErrorValue::Value);
    return CellValue::boolean(scalarArg(args[0], ev).kind() == CellKind::Text);
}

// IF and IFERROR are handled by the evaluator (they lazily evaluate a branch). They are listed here
// so that their names are known to the function table.
CellValue fnLazyPlaceholder(const Args&, Evaluator&) { return err(ErrorValue::Value); }

using Table = std::map<std::string_view, FunctionImpl>;

const Table& table() {
    static const Table functions = {
        {"SUM", fnSum},         {"AVERAGE", fnAverage}, {"MIN", fnMin},         {"MAX", fnMax},
        {"COUNT", fnCount},     {"COUNTA", fnCounta},   {"AND", fnAnd},         {"OR", fnOr},
        {"NOT", fnNot},         {"ROUND", fnRound},     {"ROUNDUP", fnRoundUp}, {"ROUNDDOWN", fnRoundDown},
        {"ABS", fnAbs},         {"INT", fnInt},         {"MOD", fnMod},         {"POWER", fnPower},
        {"SQRT", fnSqrt},       {"LEN", fnLen},         {"LEFT", fnLeft},       {"RIGHT", fnRight},
        {"MID", fnMid},         {"UPPER", fnUpper},     {"LOWER", fnLower},     {"TRIM", fnTrim},
        {"CONCATENATE", fnConcatenate},                 {"TODAY", fnToday},     {"NOW", fnNow},
        {"DATE", fnDate},       {"YEAR", fnYear},       {"MONTH", fnMonth},     {"DAY", fnDay},
        {"VLOOKUP", fnVlookup}, {"HLOOKUP", fnHlookup}, {"INDEX", fnIndex},     {"MATCH", fnMatch},
        {"IF", fnLazyPlaceholder},                      {"IFERROR", fnLazyPlaceholder},
        {"ISERROR", fnIsError}, {"ISBLANK", fnIsBlank}, {"ISNUMBER", fnIsNumber}, {"ISTEXT", fnIsText},
    };
    return functions;
}

}  // namespace

FunctionImpl findFunction(std::string_view upperName) {
    const auto& functions = table();
    const auto it = functions.find(upperName);
    return it == functions.end() ? nullptr : it->second;
}

}  // namespace tableur::formula
