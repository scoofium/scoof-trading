#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "store/StoreErrc.h"
#include "store/StoreError.h"
#include "store/recording/PeriodName.h"
#include "store/writer/RotationOptions.h"

namespace scoof::store {
    // The files of a writer that starts a new one each period, as RotationOptions says: what
    // RotatingWriter and RotatingBookWriter write through. `Writer` is a ParquetWriter or a
    // BookWriter: what `open` makes of a path, with a close() that writes its footer.
    //
    // A file is written as "<name>.parquet.part", and renamed to "<name>.parquet" once closed,
    // its footer written: a file without one cannot be read, so the name of a complete file is
    // never seen on one that is not, as after a crash. A period's file that is already there,
    // or its .part, from an earlier run, is kept: the new one is "<name>-1.parquet", and so on.
    //
    // A period starts with the first item of it; one with none has no file. A time before the
    // current period, as when the clock steps back, is still written to the current file:
    // periods only move on.
    template<typename Writer>
    class PeriodFiles final {
    public:
        using Open = std::function<std::expected<Writer, StoreError>(const std::filesystem::path&)>;

        // The file `at()` gives, and whether that call opened it, a new period begun.
        struct File final {
            Writer& writer;
            bool opened;
        };

        // Fails for a period that is not a whole number of minutes dividing a day.
        [[nodiscard]]
        static std::expected<PeriodFiles, StoreError> create(RotationOptions options, Open open) {
            constexpr auto DAY = std::chrono::minutes(std::chrono::days(1));
            if (options.period <= std::chrono::minutes::zero() || DAY % options.period != std::chrono::minutes::zero()) {
                return std::unexpected(StoreError{StoreErrc::invalid_value, std::format("a period of {} does not divide a day", options.period)});
            }
            return PeriodFiles(std::move(options), std::move(open));
        }

        // The file being written goes with it: the one moved from has none, so closes none.
        PeriodFiles(PeriodFiles&& other) noexcept:
            _options(std::move(other._options)),
            _open(std::move(other._open)),
            _writer(std::exchange(other._writer, std::nullopt)),
            _path(std::move(other._path)),
            _part(std::move(other._part)),
            _end(other._end),
            _files(other._files) {}
        PeriodFiles& operator=(PeriodFiles&&) = delete;
        PeriodFiles(const PeriodFiles&) = delete;
        PeriodFiles& operator=(const PeriodFiles&) = delete;

        // Closes the file being written, as close() does; what goes wrong then is lost.
        ~PeriodFiles() {
            if (_writer) {
                // clang-tidy sees no cast in a class template's call of its own member: NOLINTNEXTLINE(bugprone-unused-return-value)
                static_cast<void>(close()); // no one to tell: call close() to know
            }
        }

        // The file of the period `time` falls in, the one before closed first, as close() does;
        // or the current one, for a time before its period. Fails when closing the one before
        // fails, which is not opened again, or opening the new one does.
        [[nodiscard]]
        std::expected<File, StoreError> at(const std::chrono::milliseconds time) {
            if (_writer && time < _end) {
                return File{.writer = *_writer, .opened = false};
            }
            if (_writer) {
                if (auto closed = close(); !closed) {
                    return std::unexpected(std::move(closed.error()));
                }
            }
            const auto start = std::chrono::floor<std::chrono::minutes>(time);
            const auto begin = start - start % _options.period;
            if (auto opened = open(begin); !opened) {
                return std::unexpected(std::move(opened.error()));
            }
            _end = begin + _options.period;
            return File{.writer = *_writer, .opened = true};
        }

        // Gives up the file being written, after a write to it failed: it is closed as far as it
        // can be, and kept as its .part. The next item opens another file of its period.
        void abandon() noexcept {
            if (_writer) {
                static_cast<void>(_writer->close()); // given up already: its .part says so
                _writer.reset();
            }
        }

        // Closes the file being written, footer and all, and gives it its name. Nothing to do
        // when none is.
        [[nodiscard]]
        std::expected<void, StoreError> close() {
            if (!_writer) {
                return {};
            }
            auto closed = _writer->close();
            _writer.reset();
            if (!closed) {
                return closed;
            }
            std::error_code error;
            std::filesystem::rename(_part, _path, error);
            if (error) {
                return std::unexpected(StoreError{StoreErrc::write_failed, std::format("{}: renaming it to {}: {}", _part.string(), _path.string(), error.message())});
            }
            ++_files;
            return {};
        }

        // Closes the file being written, as close() does, if its period ended at `now` or
        // before: so that the file of an instrument quiet since is not left a .part until its
        // next item. Nothing to do otherwise.
        [[nodiscard]]
        std::expected<void, StoreError> close_ended(const std::chrono::milliseconds now) {
            if (_writer && now >= _end) {
                return close();
            }
            return {};
        }

        // The file being written, as it is to be named once closed; empty if none is.
        [[nodiscard]]
        const std::filesystem::path& path() const noexcept {
            return _writer ? _path : EMPTY;
        }

        // Files closed and named so far.
        [[nodiscard]]
        std::uint64_t files() const noexcept {
            return _files;
        }

    private:
        PeriodFiles(RotationOptions options, Open open) noexcept:
            _options(std::move(options)),
            _open(std::move(open)) {}

        // Opens the file of the period starting at `begin`, under the first name no file has.
        [[nodiscard]]
        std::expected<void, StoreError> open(const std::chrono::minutes begin) {
            std::error_code error;
            std::filesystem::create_directories(_options.directory, error);
            if (error) {
                return std::unexpected(StoreError{StoreErrc::open_failed, std::format("{}: {}", _options.directory.string(), error.message())});
            }
            const std::chrono::sys_time<std::chrono::minutes> at(begin);
            const bool hours = _options.period % std::chrono::hours(1) == std::chrono::minutes::zero();
            for (unsigned again = 0;; ++again) {
                _path = _options.directory / period_file_name(_options.name, {.begin = at, .again = again}, hours);
                _part = _path;
                _part += ".part";
                if (!std::filesystem::exists(_path, error) && !std::filesystem::exists(_part, error)) {
                    break;
                }
            }
            auto writer = _open(_part);
            if (!writer) {
                return std::unexpected(std::move(writer.error()));
            }
            _writer.emplace(std::move(*writer));
            return {};
        }

        static inline const std::filesystem::path EMPTY{};

        RotationOptions _options;
        Open _open;
        std::optional<Writer> _writer;
        std::filesystem::path _path; // the file being written, as it is to be named
        std::filesystem::path _part; // and as it is named until then
        std::chrono::milliseconds _end{};
        std::uint64_t _files = 0;
    };
}
