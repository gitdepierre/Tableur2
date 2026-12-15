#include "csv.h"

#include <cstdint>

namespace tableur::io {
namespace {

// Windows-1252 bytes 0x80 to 0x9F. Zero marks the five bytes the code page leaves undefined.
constexpr char32_t kCp1252High[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
};

void appendUtf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// Reads the next code point of a UTF-8 string. Invalid bytes are returned as-is.
char32_t nextCodePoint(std::string_view s, std::size_t& i) {
    const auto c = static_cast<unsigned char>(s[i++]);
    int extra = 0;
    char32_t cp = c;
    if (c >= 0xF0) { extra = 3; cp = c & 0x07; }
    else if (c >= 0xE0) { extra = 2; cp = c & 0x0F; }
    else if (c >= 0xC0) { extra = 1; cp = c & 0x1F; }
    else return c;
    for (int k = 0; k < extra && i < s.size(); ++k) {
        cp = (cp << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
    }
    return cp;
}

bool isValidUtf8(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        std::size_t extra;
        if (c < 0x80) extra = 0;
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) extra = 2;
        else if (c >= 0xF0 && c <= 0xF4) extra = 3;
        else return false;
        if (extra > 0 && i + extra >= s.size()) return false;
        for (std::size_t k = 1; k <= extra; ++k) {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += extra + 1;
    }
    return true;
}

std::string fromWindows1252(std::string_view bytes) {
    std::string out;
    for (const char raw : bytes) {
        const auto b = static_cast<unsigned char>(raw);
        if (b >= 0x80 && b <= 0x9F) {
            const char32_t mapped = kCp1252High[b - 0x80];
            appendUtf8(out, mapped != 0 ? mapped : static_cast<char32_t>(b));
        } else {
            appendUtf8(out, b);
        }
    }
    return out;
}

}  // namespace

std::string decodeText(std::string_view bytes, TextEncoding encoding) {
    if (encoding == TextEncoding::Windows1252) return fromWindows1252(bytes);
    if (encoding == TextEncoding::Automatic && !isValidUtf8(bytes)) return fromWindows1252(bytes);
    // UTF-8: drop a byte order mark if there is one.
    if (bytes.size() >= 3 && bytes.substr(0, 3) == "\xEF\xBB\xBF") bytes.remove_prefix(3);
    return std::string(bytes);
}

std::string encodeText(std::string_view utf8, TextEncoding encoding) {
    if (encoding != TextEncoding::Windows1252) return std::string(utf8);
    std::string out;
    std::size_t i = 0;
    while (i < utf8.size()) {
        const char32_t cp = nextCodePoint(utf8, i);
        if (cp < 0x80 || (cp >= 0xA0 && cp <= 0xFF)) {
            out.push_back(static_cast<char>(cp));
            continue;
        }
        bool found = false;
        for (std::size_t k = 0; k < 32 && !found; ++k) {
            if (kCp1252High[k] == cp && cp != 0) {
                out.push_back(static_cast<char>(0x80 + k));
                found = true;
            }
        }
        if (!found) out.push_back('?');
    }
    return out;
}

Result<std::vector<CsvRecord>> parseCsv(std::string_view text, const CsvOptions& options) {
    std::vector<CsvRecord> records;
    CsvRecord record;
    std::string field;
    bool inQuotes = false;
    bool fieldWasQuoted = false;
    const char quote = options.textDelimiter;

    const auto endField = [&] {
        record.push_back(std::move(field));
        field.clear();
        fieldWasQuoted = false;
    };
    const auto endRecord = [&] {
        endField();
        records.push_back(std::move(record));
        record.clear();
    };

    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (inQuotes) {
            if (c == quote) {
                if (i + 1 < text.size() && text[i + 1] == quote) {
                    field.push_back(quote);
                    i += 2;
                } else {
                    inQuotes = false;
                    ++i;
                }
            } else {
                field.push_back(c);
                ++i;
            }
        } else if (c == quote && field.empty() && !fieldWasQuoted) {
            inQuotes = true;
            fieldWasQuoted = true;
            ++i;
        } else if (c == options.separator) {
            endField();
            ++i;
        } else if (c == '\r' || c == '\n') {
            endRecord();
            i += (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ? 2 : 1;
        } else {
            field.push_back(c);
            ++i;
        }
    }
    if (inQuotes) {
        return EngineError{EngineError::Code::CorruptFile, "a quoted field is not closed"};
    }
    if (!field.empty() || fieldWasQuoted || !record.empty()) {
        endRecord();
    }
    return records;
}

std::string formatCsv(const std::vector<CsvRecord>& records, const CsvOptions& options) {
    std::string out;
    for (const CsvRecord& record : records) {
        for (std::size_t c = 0; c < record.size(); ++c) {
            if (c > 0) out.push_back(options.separator);
            const std::string& value = record[c];
            const bool needsQuotes = value.find_first_of(std::string{options.separator, options.textDelimiter, '\r', '\n'}) !=
                                     std::string::npos;
            if (!needsQuotes) {
                out += value;
                continue;
            }
            out.push_back(options.textDelimiter);
            for (char ch : value) {
                if (ch == options.textDelimiter) out.push_back(options.textDelimiter);
                out.push_back(ch);
            }
            out.push_back(options.textDelimiter);
        }
        out.push_back('\n');
    }
    return out;
}

}  // namespace tableur::io
