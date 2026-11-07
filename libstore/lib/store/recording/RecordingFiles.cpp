#include "store/recording/RecordingFiles.h"

#include <algorithm>
#include <array>
#include <chrono>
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
        constexpr std::array KINDS{RecordedData::Trades, RecordedData::Quotes, RecordedData::Book, RecordedData::Funding, RecordedData::Liquidations};

        bool in_range(const PeriodName& period, const RecordingRange& range) {
            return (!range.from || period.begin >= *range.from) && (!range.until || period.begin < *range.until);
        }
    }

    const std::vector<std::filesystem::path>& RecordingFiles::of(const RecordedData data) const noexcept {
        switch (data) {
            case RecordedData::Trades:       return trades;
            case RecordedData::Quotes:       return quotes;
            case RecordedData::Book:         return books;
            case RecordedData::Funding:      return funding;
            case RecordedData::Liquidations: return liquidations;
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
        std::vector<std::pair<InstrumentsPage, std::filesystem::path>> pages;
        RecordingFiles files;
        for (const std::filesystem::directory_entry& entry: entries) {
            if (!entry.is_regular_file(error)) {
                continue;
            }
            const std::string file = entry.path().filename().string();
            if (const auto page = parse_instruments_file_name(file)) {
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
        const std::array<std::vector<std::filesystem::path>*, KINDS.size()> into{&files.trades, &files.quotes, &files.books, &files.funding, &files.liquidations};
        for (std::size_t i = 0; i < KINDS.size(); ++i) {
            std::ranges::sort(found[i], {}, &std::pair<PeriodName, std::filesystem::path>::first);
            for (auto& [period, path]: found[i]) {
                into[i]->push_back(std::move(path));
            }
        }
        // The list the replay starts under: the newest saved before the first period ended,
        // which the next period's start tells, so that one a run saved as it began recording
        // that period counts; else, of a recording older than its lists, the oldest; the
        // newest when there is no period. Undated lists, of before, only when no list is dated.
        std::vector<PeriodName> periods;
        for (const auto& kind: found) {
            for (const auto& [period, path]: kind) {
                periods.push_back(period);
            }
        }
        std::ranges::sort(periods);
        // Of a range of one period, an hour's, as files are by default.
        std::optional<SavedAt> first_end;
        if (!periods.empty()) {
            first_end = periods.front().begin + std::chrono::hours(1);
            for (const PeriodName& period: periods) {
                if (period.begin > periods.front().begin) {
                    first_end = period.begin;
                    break;
                }
            }
        }
        std::vector<std::optional<SavedAt>> lists;
        for (const auto& [page, path]: pages) {
            if (!std::ranges::contains(lists, page.saved)) {
                lists.push_back(page.saved);
            }
        }
        std::ranges::sort(lists); // the undated first
        std::optional<std::optional<SavedAt>> chosen;
        const bool dated = !lists.empty() && lists.back().has_value();
        for (const auto& saved: lists) {
            if (dated && !saved) {
                continue;
            }
            if (!chosen) {
                chosen = saved; // the oldest, unless a later one is before the end
            } else if (!first_end || *saved < *first_end) {
                chosen = saved;
            }
        }
        if (chosen) {
            std::ranges::sort(pages, {}, [](const auto& page) { return page.first.page; });
            for (auto& [page, path]: pages) {
                if (page.saved == *chosen) {
                    files.instruments.push_back(std::move(path));
                }
            }
            files.instruments_saved = *chosen;
        }
        std::ranges::sort(files.incomplete);
        return files;
    }
}
