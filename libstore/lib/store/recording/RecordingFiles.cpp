#include "store/recording/RecordingFiles.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "store/StoreErrc.h"
#include "store/recording/PeriodName.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::store {
    namespace {
        constexpr std::array KINDS{RecordedData::Trades, RecordedData::Quotes, RecordedData::Book, RecordedData::Funding};

        bool in_range(const PeriodName& period, const RecordingRange& range) {
            return (!range.from || period.begin >= *range.from) && (!range.until || period.begin < *range.until);
        }

        // The page `file` is of the saved instruments, "instruments_<page>.json"; nothing if it
        // is none of them.
        std::optional<std::size_t> instruments_page(std::string_view file) {
            const std::string prefix = std::format("{}_", INSTRUMENTS_FILE);
            constexpr std::string_view EXTENSION = ".json";
            if (!file.starts_with(prefix) || !file.ends_with(EXTENSION)) {
                return std::nullopt;
            }
            file.remove_prefix(prefix.size());
            file.remove_suffix(EXTENSION.size());
            std::size_t page = 0;
            const auto [end, errc] = std::from_chars(file.data(), file.data() + file.size(), page);
            if (errc != std::errc{} || end != file.data() + file.size() || page == 0) {
                return std::nullopt;
            }
            return page;
        }
    }

    const std::vector<std::filesystem::path>& RecordingFiles::of(const RecordedData data) const noexcept {
        switch (data) {
            case RecordedData::Trades:  return trades;
            case RecordedData::Quotes:  return quotes;
            case RecordedData::Book:    return books;
            case RecordedData::Funding: return funding;
        }
        return trades;
    }

    std::expected<RecordingFiles, StoreError> find_recording(const std::filesystem::path& directory, const InstrumentId& instrument, const RecordingRange& range) {
        std::error_code error;
        std::filesystem::directory_iterator entries(directory, error);
        if (error) {
            return std::unexpected(StoreError{StoreErrc::open_failed, std::format("{}: {}", directory.string(), error.message())});
        }
        std::array<std::string, KINDS.size()> names;
        for (std::size_t i = 0; i < KINDS.size(); ++i) {
            names[i] = recording_name(instrument, KINDS[i]);
        }
        // Each kind's files with the periods their names give, to be put in order.
        std::array<std::vector<std::pair<PeriodName, std::filesystem::path>>, KINDS.size()> found;
        std::vector<std::pair<std::size_t, std::filesystem::path>> pages;
        RecordingFiles files;
        for (const std::filesystem::directory_entry& entry: entries) {
            if (!entry.is_regular_file(error)) {
                continue;
            }
            const std::string file = entry.path().filename().string();
            if (const auto page = instruments_page(file)) {
                pages.emplace_back(*page, entry.path());
                continue;
            }
            // A .part is told as its file would be named once complete.
            constexpr std::string_view PART = ".part";
            const bool part = std::string_view(file).ends_with(PART);
            const std::string_view complete = part ? std::string_view(file).substr(0, file.size() - PART.size()) : std::string_view(file);
            for (std::size_t i = 0; i < KINDS.size(); ++i) {
                const auto period = parse_period_file_name(complete, names[i]);
                if (!period || !in_range(*period, range)) {
                    continue;
                }
                if (part) {
                    files.incomplete.push_back(entry.path());
                } else {
                    found[i].emplace_back(*period, entry.path());
                }
                break;
            }
        }
        const std::array<std::vector<std::filesystem::path>*, KINDS.size()> into{&files.trades, &files.quotes, &files.books, &files.funding};
        for (std::size_t i = 0; i < KINDS.size(); ++i) {
            std::ranges::sort(found[i], {}, &std::pair<PeriodName, std::filesystem::path>::first);
            for (auto& [period, path]: found[i]) {
                into[i]->push_back(std::move(path));
            }
        }
        std::ranges::sort(pages, {}, &std::pair<std::size_t, std::filesystem::path>::first);
        for (auto& [page, path]: pages) {
            files.instruments.push_back(std::move(path));
        }
        std::ranges::sort(files.incomplete);
        return files;
    }
}
