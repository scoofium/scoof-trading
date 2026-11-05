#include "downloader/BarsFile.h"

#include <format>
#include <string_view>
#include <system_error>
#include <utility>

#include "store/writer/InstrumentScales.h"
#include "store/writer/ParquetWriter.h"

namespace scoof::downloader {
    namespace {
        DownloaderError write_failed(const std::filesystem::path& file, const std::string_view why) {
            return DownloaderError{DownloaderErrc::write_failed, std::format("{}: {}", file.string(), why)};
        }

        // Writes the whole of the file at `part`, closed once this returns, whatever it returns.
        std::expected<void, DownloaderError> write_part(const std::filesystem::path& part, const std::span<const Bar> bars, const InstrumentSpec& instrument) {
            auto writer = store::ParquetWriter<Bar>::create(part, {.scales = store::instrument_scales<Bar>(instrument)});
            if (!writer) {
                return std::unexpected(write_failed(part, writer.error().detail));
            }
            for (const Bar& bar: bars) {
                const auto closed_bar = Bar::from(bar.bar_type(), bar.open(), bar.high(), bar.low(), bar.close(), bar.volume(), bar.ts_venue(), bar.ts_venue());
                if (!closed_bar) { // of the same prices as a bar made already: not to be
                    return std::unexpected(write_failed(part, "a bar that is none"));
                }
                if (const auto written = writer->write(*closed_bar); !written) {
                    return std::unexpected(write_failed(part, written.error().detail));
                }
            }
            if (const auto closed = writer->close(); !closed) {
                return std::unexpected(write_failed(part, closed.error().detail));
            }
            return {};
        }
    }

    std::expected<void, DownloaderError> write_bars_file(const std::filesystem::path& file, const std::span<const Bar> bars, const InstrumentSpec& instrument) {
        std::error_code error;
        if (const auto directory = file.parent_path(); !directory.empty()) {
            static_cast<void>(std::filesystem::create_directories(directory, error)); // false for one already there: `error` says what matters
            if (error) {
                return std::unexpected(write_failed(directory, error.message()));
            }
        }

        std::filesystem::path part = file;
        part += ".part";
        auto written = write_part(part, bars, instrument);
        if (written) {
            std::filesystem::rename(part, file, error);
            if (error) {
                written = std::unexpected(write_failed(file, std::format("renaming {} to it: {}", part.string(), error.message())));
            }
        }
        if (!written) {
            // What it failed for is told already; a .part left is only replaced next time.
            std::error_code ignored;
            static_cast<void>(std::filesystem::remove(part, ignored));
        }
        return written;
    }
}
