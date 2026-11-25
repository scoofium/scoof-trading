#include "inspector/DirectoryInspection.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>

#include "model/bar/BarType.h"
#include "model/domain/InstrumentId.h"
#include "store/metadata/InstrumentMetadata.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/recording/PeriodName.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::inspector {
    namespace {
        constexpr std::string_view PARQUET = ".parquet";
        constexpr std::string_view PART = ".part";

        bool is_parquet(const std::string_view name) {
            return name.ends_with(PARQUET);
        }

        bool is_part(const std::string_view name) {
            return name.ends_with(PART) && name.substr(0, name.size() - PART.size()).ends_with(PARQUET);
        }

        // The period a file's name says, of whatever name it is of: what comes before its
        // "_<YYYYMMDD>_<HH[MM]>", so that a recording's files and the downloader's are both
        // read by the one parser of their names.
        [[nodiscard]]
        std::optional<store::PeriodName> period_of(const std::string_view file) {
            std::string_view stem = file.substr(0, file.size() - PARQUET.size());
            if (const std::size_t dash = stem.rfind('-'); dash != std::string_view::npos && stem.find('_', dash) == std::string_view::npos) {
                stem = stem.substr(0, dash); // a file after the first of its period
            }
            const std::size_t time = stem.rfind('_');
            const std::size_t date = time == std::string_view::npos || time == 0 ? std::string_view::npos : stem.rfind('_', time - 1);
            if (date == std::string_view::npos) {
                return std::nullopt;
            }
            return store::parse_period_file_name(file, stem.substr(0, date));
        }

        // The instrument's keys of a file's metadata, without their prefix, as they are written.
        using InstrumentKeys = std::map<std::string, std::string, std::less<>>;

        InstrumentKeys instrument_keys(const store::FileMetadata& metadata) {
            InstrumentKeys keys;
            for (const auto& [key, value]: metadata) {
                if (key.starts_with(store::INSTRUMENT_METADATA_PREFIX)) {
                    keys.emplace(key.substr(store::INSTRUMENT_METADATA_PREFIX.size()), value);
                }
            }
            return keys;
        }

        // What differs from `before` to `after`, a key at a time, as "price_increment 0.10 -> 0.01".
        std::string changes(const InstrumentKeys& before, const InstrumentKeys& after) {
            std::set<std::string_view> keys;
            for (const auto& [key, value]: before) {
                keys.insert(key);
            }
            for (const auto& [key, value]: after) {
                keys.insert(key);
            }
            const auto value_in = [](const InstrumentKeys& of, const std::string_view key) -> std::string_view {
                const auto found = of.find(key);
                return found == of.end() ? "none" : std::string_view(found->second);
            };
            std::string out;
            for (const std::string_view key: keys) {
                const std::string_view was = value_in(before, key);
                const std::string_view is = value_in(after, key);
                if (was != is) {
                    out += std::format("{}{} {} -> {}", out.empty() ? "" : ", ", key, was, is);
                }
            }
            return out;
        }

        std::string name_of(const InspectedFile& file) {
            return file.path.filename().string();
        }
    }

    DirectoryInspection inspect_directory(const std::filesystem::path& directory) {
        DirectoryInspection inspection{.directory = directory};
        std::error_code error;
        for (const auto& entry: std::filesystem::directory_iterator(directory, error)) {
            std::error_code type_error;
            if (!entry.is_regular_file(type_error)) {
                continue;
            }
            const std::string name = entry.path().filename().string();
            if (is_part(name)) {
                inspection.unfinished.push_back(entry.path());
            } else if (is_parquet(name)) {
                inspection.files.push_back(inspect_file(entry.path()));
            }
        }
        if (error) {
            inspection.findings.push_back(Finding{.kind = FindingKind::unreadable, .detail = std::format("{}: {}", directory.string(), error.message())});
        }

        // By period, then by name; those of no period last.
        const auto order = [](const InspectedFile& file) {
            const std::string name = name_of(file);
            const auto period = period_of(name);
            return std::tuple(!period.has_value(), period.value_or(store::PeriodName{}), name);
        };
        std::ranges::sort(inspection.files, {}, order);
        std::ranges::sort(inspection.unfinished);

        for (const auto& part: inspection.unfinished) {
            inspection.findings.push_back(Finding{.kind = FindingKind::unfinished, .file = part.filename().string(), .detail = "not closed: no footer, so not read"});
        }

        const std::optional<InstrumentId> named = store::recording_instrument(directory);
        std::size_t without = 0;
        std::string first_without;
        std::optional<InstrumentKeys> last{};
        std::string last_file;
        for (const InspectedFile& file: inspection.files) {
            const std::string name = name_of(file);
            if (!file.summary) {
                inspection.findings.push_back(Finding{.kind = FindingKind::unreadable, .file = name, .detail = file.summary.error().detail});
                continue;
            }
            if (!file.instrument) {
                inspection.findings.push_back(Finding{.kind = FindingKind::refused_instrument, .file = name, .detail = file.instrument.error().detail});
            } else if (!*file.instrument) {
                if (without++ == 0) {
                    first_without = name;
                }
            } else if (const InstrumentId& id = spec_of(**file.instrument).id(); named && id != *named) {
                inspection.findings.push_back(Finding{.kind = FindingKind::other_instrument, .file = name,
                                                      .detail = std::format("of {}, in the directory of {}", id.value(), named->value())});
            }
            if (!file.bar_type) {
                inspection.findings.push_back(Finding{.kind = FindingKind::refused_bars, .file = name, .detail = file.bar_type.error().detail});
            } else if (*file.bar_type) {
                const BarType& bars = **file.bar_type;
                if (file.instrument && *file.instrument && spec_of(**file.instrument).id() != bars.instrument_id()) {
                    inspection.findings.push_back(Finding{.kind = FindingKind::other_bars, .file = name,
                                                          .detail = std::format("of {}, bars of {}", spec_of(**file.instrument).id().value(), bars.to_string())});
                } else if (const std::string named_for = store::bar_history_name(bars.instrument_id(), bars.spec()) + "_"; !name.starts_with(named_for)) {
                    inspection.findings.push_back(Finding{.kind = FindingKind::other_bars, .file = name,
                                                          .detail = std::format("of {} bars, named as if of others", bars.to_string())});
                }
            }
            // Of every file with keys of an instrument, refused ones too: what changed may be
            // why it is refused.
            InstrumentKeys keys = instrument_keys(file.summary->metadata);
            if (keys.empty()) {
                continue;
            }
            if (last && *last != keys) {
                inspection.findings.push_back(Finding{.kind = FindingKind::instrument_changed, .file = name,
                                                      .detail = std::format("since {}: {}", last_file, changes(*last, keys))});
            }
            last = std::move(keys);
            last_file = name;
        }
        if (without > 0) {
            inspection.findings.push_back(Finding{.kind = FindingKind::no_instrument, .file = first_without,
                                                  .detail = std::format("{} of {} files, written before files held their instrument", without, inspection.files.size())});
        }
        return inspection;
    }

    std::vector<std::filesystem::path> parquet_directories(const std::filesystem::path& given) {
        // As written plainly, so that the directories under it are named without its "..".
        const std::filesystem::path root = given.lexically_normal();
        std::set<std::filesystem::path> directories;
        const auto look_in = [&directories](const std::filesystem::path& directory) {
            std::error_code error;
            for (const auto& entry: std::filesystem::directory_iterator(directory, error)) {
                const std::string name = entry.path().filename().string();
                std::error_code type_error;
                if ((is_parquet(name) || is_part(name)) && entry.is_regular_file(type_error)) {
                    directories.insert(directory);
                    return;
                }
            }
        };
        look_in(root);
        std::error_code error;
        for (auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, error);
             !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
            std::error_code type_error;
            if (it->is_directory(type_error)) {
                look_in(it->path());
            }
        }
        return {directories.begin(), directories.end()};
    }
}
