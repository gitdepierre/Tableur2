#include "date.h"

#include <cmath>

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
