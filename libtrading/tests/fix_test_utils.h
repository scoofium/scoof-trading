#pragma once

#include <cstdio>
#include <string>
#include <string_view>

#include "fix/Wire.h"

// Tests spell SOH as '|' for readability; these helpers convert between the two.
namespace fix_test {
    inline std::string soh(std::string text) {
        for (char& c : text) {
            if (c == '|') {
                c = scoof::fix::SOH;
            }
        }

        return text;
    }

    inline std::string pipes(const std::string_view text) {
        std::string result(text);
        for (char& c : result) {
            if (c == scoof::fix::SOH) {
                c = '|';
            }
        }

        return result;
    }

    // Wraps a body in a correct header and trailer, computed independently of the library.
    inline std::string frame(const std::string_view body_with_pipes, const std::string_view begin_string = "FIX.4.4") {
        const std::string body = soh(std::string(body_with_pipes));
        std::string message = "8=" + std::string(begin_string) + scoof::fix::SOH + "9=" + std::to_string(body.size()) + scoof::fix::SOH + body;

        unsigned sum = 0;
        for (const char c : message) {
            sum += static_cast<unsigned char>(c);
        }

        char checksum[4];
        std::snprintf(checksum, sizeof(checksum), "%03u", sum % 256);
        return message + "10=" + checksum + scoof::fix::SOH;
    }

    // The classic Logon example; its body length and checksum were verified by hand.
    inline const std::string LOGON = soh("8=FIX.4.2|9=65|35=A|49=SERVER|56=CLIENT|34=177|52=20090107-18:15:16|98=0|108=30|10=062|");
}
