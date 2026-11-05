#include "recorder/InstrumentPages.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <fstream>
#include <system_error>

#include "connect/https/message/HttpsResult.h"
#include "recorder/RecorderErrc.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::recorder {
    adapter::RestFetch InstrumentPages::keeping(adapter::RestFetch fetch, std::string path) {
        return [this, fetch = std::move(fetch), path = std::move(path)](std::string target, adapter::FetchHandler handler) {
            if (!target.starts_with(path)) {
                fetch(std::move(target), std::move(handler));
                return;
            }
            // The target is the page's name: kept with the handler, as the request takes its own.
            fetch(target, [this, target, handler = std::move(handler)](https::HttpsResult result) mutable {
                if (result && result->status == 200) {
                    const auto page = std::ranges::find(_pages, target, &std::pair<std::string, std::string>::first);
                    if (page == _pages.end()) {
                        _pages.emplace_back(std::move(target), result->body);
                    } else {
                        page->second = result->body;
                    }
                }
                handler(std::move(result));
            });
        };
    }

    std::vector<std::string_view> InstrumentPages::of(const std::string_view prefix) const {
        std::vector<std::string_view> bodies;
        for (const auto& [target, body]: _pages) {
            if (target.starts_with(prefix)) {
                bodies.emplace_back(body);
            }
        }
        return bodies;
    }

    std::expected<void, RecorderError> save_instruments(const std::filesystem::path& directory, const std::span<const std::string_view> pages, const store::SavedAt saved) {
        if (pages.empty()) {
            return std::unexpected(RecorderError{RecorderErrc::not_recordable, std::format("{}: no instruments to save, as the venue's were not fetched", directory.string())});
        }
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) {
            return std::unexpected(RecorderError{RecorderErrc::write_failed, std::format("{}: {}", directory.string(), error.message())});
        }
        for (std::size_t i = 0; i < pages.size(); ++i) {
            const std::filesystem::path path = directory / store::instruments_file_name(saved, i + 1);
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file.write(pages[i].data(), static_cast<std::streamsize>(pages[i].size()));
            file.close();
            if (!file) {
                return std::unexpected(RecorderError{RecorderErrc::write_failed, std::format("{}: cannot be written", path.string())});
            }
        }
        // Pages past the last, of a list that was longer when saved before that minute, are no
        // longer its.
        for (std::size_t page = pages.size() + 1;; ++page) {
            const std::filesystem::path stale = directory / store::instruments_file_name(saved, page);
            if (!std::filesystem::remove(stale, error)) {
                break;
            }
        }
        return {};
    }
}
