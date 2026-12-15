#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tableur::dates {

// Serial day numbers count days from 1899-12-30, as Calc does. Dates from 1900-03-01 on match Excel.

// Days from 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm).
std::int64_t daysFromCivil(std::int64_t year, unsigned month, unsigned day);

// Inverse of daysFromCivil.
void civilFromDays(std::int64_t days, std::int64_t& year, unsigned& month, unsigned& day);

// Serial number of a date. Months and days outside their usual range roll over. Years 0 to 1899
// are read as 1900 to 3799, as in spreadsheets.
double serialFromDate(std::int64_t year, std::int64_t month, std::int64_t day);

// Calendar date of a serial number. The fraction of the day is ignored.
void dateFromSerial(double serial, std::int64_t& year, unsigned& month, unsigned& day);

// Reads a strict yyyy-mm-dd date from 1900 to 9999 that exists in the calendar (FR-E01). Returns its serial, or
// nullopt for anything else. Dates before 1900 are not read, because their serials would not round-trip.
std::optional<double> parseIsoDate(std::string_view text);

// The yyyy-mm-dd day a serial falls on, for serials from 1900-01-01 to 9999-12-31. Returns an empty string otherwise.
std::string formatIsoDate(double serial);

}  // namespace tableur::dates
