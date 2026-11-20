#include "connect/ilp/error/IlpErrc.h"

#include <string>
#include <utility>

namespace scoof::ilp {
    namespace {
        class Category final: public std::error_category {
        public:
            [[nodiscard]]
            const char* name() const noexcept override {
                return "scoof.ilp";
            }

            [[nodiscard]]
            std::string message(const int value) const override {
                switch (static_cast<errc>(value)) {
                    case errc::invalid_table_name:  return "invalid table name";
                    case errc::invalid_column_name: return "invalid column name";
                    case errc::name_too_long:       return "name too long";
                    case errc::invalid_utf8:        return "text is not UTF-8";
                    case errc::no_line:             return "no line begun with table()";
                    case errc::line_unfinished:     return "the line before was not ended with at()";
                    case errc::symbol_after_column: return "a symbol after a column that is not one";
                    case errc::empty_line:          return "a line of no symbol and no column";
                    case errc::negative_timestamp:  return "a timestamp before 1970";
                    case errc::needs_newer_version: return "a column the protocol version cannot write";
                    case errc::invalid_decimal:     return "a decimal's scale above 76";
                    case errc::invalid_array:       return "an array of an invalid shape";
                    case errc::queue_full:          return "too much waiting to be sent";
                    case errc::closed:              return "the client is closed";
                    case errc::wrong_version:       return "a buffer of another protocol version than the client's";
                    case errc::unreachable:         return "the server could not be reached";
                    case errc::unauthorized:        return "the server refused the credentials";
                    case errc::not_ilp:             return "the server has no ILP over HTTP";
                    case errc::rejected:            return "the server refused the lines";
                    case errc::server_error:        return "the server failed";
                    case errc::version_unsupported: return "the server does not take the protocol version";
                    case errc::protocol_error:      return "the server's answer could not be read";
                    default: std::unreachable();
                }
            }
        };
    }

    const std::error_category& ilp_category() noexcept {
        static const Category category;
        return category;
    }
}
