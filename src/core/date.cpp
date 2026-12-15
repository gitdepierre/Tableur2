#include "date.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace tableur::dates {
std::int64_t daysFromCivil(std::int64_t year, unsigned month, unsigned day) {
    year -= month <= 2 ? 1 : 0;
    const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civilFromDays(std::int64_t days, std::int64_t& year, unsigned& month, unsigned& day) {
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    day = doy - (153 * mp + 2) / 5 + 1;
    month = mp < 10 ? mp + 3 : mp - 9;
    year = y + (month <= 2 ? 1 : 0);
}

double serialFromDate(std::int64_t year, std::int64_t month, std::int64_t day) {
    if (year >= 0 && year < 1900) year += 1900;
    std::int64_t monthIndex = month - 1;
    year += monthIndex >= 0 ? monthIndex / 12 : -((-monthIndex + 11) / 12);
    monthIndex = ((monthIndex % 12) + 12) % 12;
    const std::int64_t days = daysFromCivil(year, static_cast<unsigned>(monthIndex + 1), 1) + (day - 1);
    return static_cast<double>(days - daysFromCivil(1899, 12, 30));
}

void dateFromSerial(double serial, std::int64_t& year, unsigned& month, unsigned& day) {
    const auto days = static_cast<std::int64_t>(std::floor(serial));
    civilFromDays(days + daysFromCivil(1899, 12, 30), year, month, day);
}

}  // namespace tableur::dates

namespace tableur::dates {

std::optional<double> parseIsoDate(std::string_view text) {
    // Exactly yyyy-mm-dd: four, two and two digits.
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return std::nullopt;
    const auto digits = [&](std::size_t from, std::size_t count) -> std::optional<std::int64_t> {
        std::int64_t value = 0;
        for (std::size_t i = from; i < from + count; ++i) {
            if (text[i] < '0' || text[i] > '9') return std::nullopt;
            value = value * 10 + (text[i] - '0');
        }
        return value;
    };
    const auto year = digits(0, 4);
    const auto month = digits(5, 2);
    const auto day = digits(8, 2);
    if (!year || !month || !day || *year < 1900 || *month < 1 || *month > 12 || *day < 1 || *day > 31) {
        return std::nullopt;
    }
    // A day that does not exist (such as 2026-02-30) rolls over to another month, so it is rejected by comparing
    // the date that the serial reads back as.
    const double serial = serialFromDate(*year, *month, *day);
    std::int64_t readYear = 0;
    unsigned readMonth = 0;
    unsigned readDay = 0;
    dateFromSerial(serial, readYear, readMonth, readDay);
    if (readYear != *year || readMonth != static_cast<unsigned>(*month) || readDay != static_cast<unsigned>(*day)) {
        return std::nullopt;
    }
    return serial;
}

std::string formatIsoDate(double serial) {
    // The earliest and latest serials of the supported range: 1900-01-01 and 9999-12-31.
    if (!(serial >= 1.0 && serial < 2958466.0)) return {};
    std::int64_t year = 0;
    unsigned month = 0;
    unsigned day = 0;
    dateFromSerial(serial, year, month, day);
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%04lld-%02u-%02u", static_cast<long long>(year), month, day);
    return buffer;
}

}  // namespace tableur::dates
