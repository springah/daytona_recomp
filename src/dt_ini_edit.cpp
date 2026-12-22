// Daytona USA -- one key of daytona.ini, in the file's text (dt_ini_edit.h).

#include "dt_ini_edit.h"

#include <cctype>
#include <cstddef>

namespace dt_ini {

namespace {

bool IsSpace(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

std::string_view Trim(std::string_view s) {
    while (!s.empty() && IsSpace(s.front())) s.remove_prefix(1);
    while (!s.empty() && IsSpace(s.back())) s.remove_suffix(1);
    return s;
}

bool SameName(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// Where things are in the text, by position.
struct Found {
    size_t value_at = std::string_view::npos;    // the last line that sets the key: its value ...
    size_t value_end = 0;                        // ... and where that ends (before spaces and a comment)
    size_t eq = 0;                               // ... and its '='
    size_t last_in_section = std::string_view::npos;   // the end (before the line end) of the section's last setting,
                                                       // or of its header while it has none
    size_t first_header = std::string_view::npos;      // the start of the first [Section] line
};

Found Look(std::string_view text, std::string_view section, std::string_view key) {
    Found f;
    bool in_section = section.empty();
    for (size_t at = 0; at < text.size();) {
        size_t next = text.find('\n', at);
        size_t end = next == std::string_view::npos ? text.size() : next;
        next = next == std::string_view::npos ? text.size() : next + 1;
        if (end > at && text[end - 1] == '\r') --end;
        const std::string_view line = text.substr(at, end - at);
        const size_t comment = line.find_first_of("#;");
        const std::string_view body = Trim(line.substr(0, comment));
        if (body.size() >= 2 && body.front() == '[' && body.back() == ']') {
            if (f.first_header == std::string_view::npos) f.first_header = at;
            in_section = !section.empty() && SameName(Trim(body.substr(1, body.size() - 2)), section);
            if (in_section) f.last_in_section = end;
        } else if (const size_t eq = line.find('='); in_section && !body.empty() && eq < comment && eq != line.npos) {
            f.last_in_section = end;
            if (SameName(Trim(line.substr(0, eq)), key)) {
                size_t from = eq + 1;
                size_t to = comment == std::string_view::npos ? line.size() : comment;
                while (from < to && IsSpace(line[from])) ++from;
                while (to > from && IsSpace(line[to - 1])) --to;
                f.eq = at + eq;
                f.value_at = at + from;
                f.value_end = at + to;
            }
        }
        at = next;
    }
    return f;
}

}  // namespace

std::optional<std::string> Get(std::string_view text, std::string_view section, std::string_view key) {
    const Found f = Look(text, section, key);
    if (f.value_at == std::string_view::npos) return std::nullopt;
    return std::string(text.substr(f.value_at, f.value_end - f.value_at));
}

void Set(std::string& text, std::string_view section, std::string_view key, std::string_view value) {
    const Found f = Look(text, section, key);
    if (f.value_at != std::string_view::npos) {
        if (f.value_at == f.value_end) {   // "key =", perhaps with a comment after it
            const bool comment_after = f.value_at < text.size() && (text[f.value_at] == '#' || text[f.value_at] == ';');
            text.replace(f.eq + 1, f.value_at - f.eq - 1, " " + std::string(value) + (comment_after ? "  " : ""));
        } else {
            text.replace(f.value_at, f.value_end - f.value_at, value);
        }
        return;
    }
    const std::string eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const std::string line = std::string(key) + " = " + std::string(value);
    if (f.last_in_section != std::string_view::npos) {
        text.insert(f.last_in_section, eol + line);
        return;
    }
    if (section.empty() && f.first_header != std::string_view::npos) {
        text.insert(f.first_header, std::string(kFlatMarker) + eol + line + eol + eol);
        return;
    }
    if (!text.empty() && text.back() != '\n') text += eol;
    if (section.empty()) {
        text += std::string(kFlatMarker) + eol + line + eol;
        return;
    }
    if (!text.empty()) text += eol;
    text += "[" + std::string(section) + "]" + eol + line + eol;
}

}  // namespace dt_ini
