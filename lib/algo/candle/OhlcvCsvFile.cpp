#include "OhlcvCsvFile.h"

#include <ostream>
#include <ranges>
#include <utility>

#include "utils/Timestamp.h"

namespace core::algo {
    static constexpr std::string_view CSV_HEADER = "timestamp,open_price,high_price,low_price,close_price,volume";

    std::string_view OhlcvCsvFileError::what() const noexcept {
        switch (m_type) {
            case Type::INVALID_HEADER: return "invalid header";
            case Type::INVALID_TIMESTAMP: return "invalid timestamp";
            case Type::INVALID_OHCLV: return "invalid ohclv data";
            default: std::unreachable();
        }
    }

    void OhlcvCsvFile::save(const Candles& candles, std::ostream& os) {
        os << CSV_HEADER;
        if (!candles.timestamps().empty()) {
            os << std::endl;
        }

        for (const auto idx: std::ranges::iota_view{0LU, candles.size()}) {
            const auto sec = std::chrono::duration_cast<std::chrono::seconds>(candles.timestamp(idx));
            const auto str = timestamp::timestamp_to_string(sec);
            os << str << ",";
            os << candles.open(idx) << ",";
            os << candles.high(idx) << ",";
            os << candles.low(idx) << ",";
            os << candles.close(idx) << ",";
            os << candles.volume(idx) << ",";
            os << std::endl;
        }
    }

    std::expected<Candles, OhlcvCsvFileError> OhlcvCsvFile::load(std::istream &is) {
        Candles res;
        std::string line;
        if (!std::getline(is, line)) {
            return res;
        }
        if (line != CSV_HEADER) {
            return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_HEADER));
        }

        while (std::getline(is, line)) {
            if (line.empty()) {
                continue;
            }

            const auto idx = line.find(',');
            if (idx == std::string::npos) {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_TIMESTAMP));
            }
            const auto ts = timestamp::string_to_timestamp(std::string_view(line.c_str(), idx));
            if (!ts.has_value()) {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_TIMESTAMP));
            }

            char* end_ptr{};
            const auto open = std::strtod(line.c_str()+idx+1, &end_ptr);
            if (*end_ptr != ',') {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_OHCLV));
            }
            end_ptr+=1;

            const auto high = std::strtod(end_ptr, &end_ptr);
            if (*end_ptr != ',') {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_OHCLV));
            }
            end_ptr+=1;

            const auto low = std::strtod(end_ptr, &end_ptr);
            if (*end_ptr != ',') {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_OHCLV));
            }
            end_ptr+=1;

            const auto close = std::strtod(end_ptr, &end_ptr);
            if (*end_ptr != ',') {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_OHCLV));
            }
            end_ptr+=1;

            const auto volume = std::strtod(end_ptr, &end_ptr);
            if (*end_ptr != ',') {
                return std::unexpected(OhlcvCsvFileError(OhlcvCsvFileError::Type::INVALID_OHCLV));
            }
            end_ptr+=1;

            res.add_candle(ts.value(), open, high, low, close, volume);
        }

        return res;
    }
}
