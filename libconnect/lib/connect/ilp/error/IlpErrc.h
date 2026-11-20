#pragma once

#include <cstdint>
#include <system_error>
#include <type_traits>

namespace scoof::ilp {
    // Why a line could not be written to an IlpBuffer, why an IlpClient did not take a buffer,
    // or why a batch it sent was lost.
    enum class errc: std::uint8_t {
        // A line refused by IlpBuffer, which keeps none of it.
        invalid_table_name = 1, // empty, or with a character QuestDB does not take in a table's name
        invalid_column_name,    // empty, or with a character QuestDB does not take in a column's name
        name_too_long,          // longer than the buffer's longest name, in UTF-8 bytes
        invalid_utf8,           // a name, symbol or string that is not UTF-8
        no_line,                // a column or a timestamp before table()
        line_unfinished,        // table() before the line before it was ended with at()
        symbol_after_column,    // a symbol after a column that is not one, which ILP does not allow
        empty_line,             // at() of a line of no symbol and no column
        negative_timestamp,     // a time before 1970, which ILP does not take
        needs_newer_version,    // a column the buffer's protocol version cannot write: v2 for arrays, v3 for decimals
        invalid_decimal,        // a scale above QuestDB's 76
        invalid_array,          // no dimension or more than 32, a dimension too long, or not as many values as the shape holds

        // A buffer IlpClient::send() did not take.
        queue_full,    // what is waiting to go is already IlpOptions::max_pending_bytes
        closed,        // the client was closed
        wrong_version, // the buffer is not of the client's protocol version

        // A batch lost: the server did not take it, after any retries.
        unreachable,         // the server could not be reached, or did not answer in time
        unauthorized,        // the server refused the credentials (401 or 403)
        not_ilp,             // the server has no ILP over HTTP (404): not QuestDB, or it is turned off
        rejected,            // the server refused the lines (another 4xx), as of a type its columns are not
        server_error,        // the server failed (5xx)
        version_unsupported, // the server does not take the client's protocol version
        protocol_error,      // the server's answer could not be read
    };

    const std::error_category& ilp_category() noexcept;

    inline std::error_code make_error_code(const errc e) noexcept {
        return {static_cast<int>(e), ilp_category()};
    }
}

template<>
struct std::is_error_code_enum<scoof::ilp::errc>: std::true_type {};
