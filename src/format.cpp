#include "format.h"

#include <stdio.h>

static std::string quoted(const std::string &s) {
    std::string q = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            q += '\\';
            q += (char)c;
        } else if (c == '\n') {
            q += "\\n";
        } else if (c == '\t') {
            q += "\\t";
        } else if (c < 0x20 || c >= 0x7f) {
            char hex[8];
            snprintf(hex, sizeof(hex), "\\x%02x", c);
            q += hex;
        } else {
            q += (char)c;
        }
    }
    return q + "\"";
}

static void format_into(const Value &v, size_t indent, std::string &out) {
    char num[64];
    switch (v.tag) {
    case TAG_NIL:
        out += "(nil)\n";
        break;
    case TAG_ERR:
        out += "(error) " + v.str + "\n";
        break;
    case TAG_STR:
        out += quoted(v.str) + "\n";
        break;
    case TAG_INT:
        snprintf(num, sizeof(num), "(integer) %lld\n", (long long)v.num);
        out += num;
        break;
    case TAG_DBL:
        snprintf(num, sizeof(num), "(double) %.17g\n", v.dbl);
        out += num;
        break;
    case TAG_ARR:
        if (v.items.empty()) {
            out += "(empty array)\n";
        }
        for (size_t i = 0; i < v.items.size(); i++) {
            std::string label = std::to_string(i + 1) + ") ";
            if (i > 0) {
                out.append(indent, ' ');
            }
            out += label;
            format_into(v.items[i], indent + label.size(), out);
        }
        break;
    }
}

std::string format_value(const Value &v) {
    std::string out;
    format_into(v, 0, out);
    return out;
}
