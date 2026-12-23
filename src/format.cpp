#include "format.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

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

// The shortest decimal text that reads back as exactly d, so 1.1 prints
// as 1.1 and not 1.1000000000000001. 17 significant digits always suffice
// for a double.
static std::string shortest_double(double d) {
    char buf[64];
    int precision = 1;
    for (; precision < 17; precision++) {
        snprintf(buf, sizeof(buf), "%.*g", precision, d);
        if (strtod(buf, nullptr) == d) {
            break;
        }
    }
    // %g turns to exponent form once the integer part has more digits than
    // the precision, so 100 would print as 1e+02. Below 1e17 use at least
    // as many digits as the integer part has.
    if (fabs(d) < 1e17) {
        int int_digits = snprintf(buf, sizeof(buf), "%.0f", fabs(d));
        if (int_digits > precision) {
            precision = int_digits;
        }
    }
    snprintf(buf, sizeof(buf), "%.*g", precision, d);
    return buf;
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
        out += "(double) " + shortest_double(v.dbl) + "\n";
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
