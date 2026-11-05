#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <utility>

#include "model/schema/Schema.h"
#include "store/StoreError.h"
#include "store/writer/ParquetWriter.h"
#include "store/writer/ParquetWriterOptions.h"
#include "store/writer/PeriodFiles.h"
#include "store/writer/RotationOptions.h"

namespace scoof::store {
    // Writes items of `T` as ParquetWriter does, to a file each period of their ts_local, the
    // time they were received: what a recording of a feed, long running, is made of. See
    // PeriodFiles for the files' names, and how one is never left looking whole when it is not.
    //
    // Every file has the same `ParquetWriterOptions`: give the scales of the decimal columns
    // (instrument_scales()), or a file whose first row group has none of a price's finest
    // digits fails on the first that does.
    template<HasSchema T>
    class RotatingWriter final {
    public:
        // Fails for a period PeriodFiles does not take. No file is opened before the first item.
        [[nodiscard]]
        static std::expected<RotatingWriter, StoreError> create(RotationOptions rotation, ParquetWriterOptions options = {}) {
            auto files = PeriodFiles<ParquetWriter<T>>::create(std::move(rotation), [options = std::move(options)](const std::filesystem::path& path) {
                return ParquetWriter<T>::create(path, options);
            });
            if (!files) {
                return std::unexpected(std::move(files.error()));
            }
            return RotatingWriter(std::move(*files));
        }

        // Adds `item` to the file of its period, opening it, the one before closed, if it is a
        // new period. A write that fails gives its file up, kept as its .part, as ParquetWriter
        // says it is to be: the next item starts another file of the period.
        [[nodiscard]]
        std::expected<void, StoreError> write(const T& item) {
            auto file = _files.at(item.ts_local().since_epoch());
            if (!file) {
                return std::unexpected(std::move(file.error()));
            }
            if (auto written = file->writer.write(item); !written) {
                _files.abandon();
                return written;
            }
            ++_rows;
            return {};
        }

        // Closes the file being written and gives it its name: to be called before the program
        // ends, as a file left open is only closed by the destructor, which can tell no one
        // what went wrong.
        [[nodiscard]]
        std::expected<void, StoreError> close() {
            return _files.close();
        }

        // Closes the file being written if its period ended at `now`; see PeriodFiles::close_ended().
        [[nodiscard]]
        std::expected<void, StoreError> close_ended(const std::chrono::milliseconds now) {
            return _files.close_ended(now);
        }

        // Items written so far, to every file.
        [[nodiscard]]
        std::uint64_t rows() const noexcept {
            return _rows;
        }

        [[nodiscard]]
        const PeriodFiles<ParquetWriter<T>>& files() const noexcept {
            return _files;
        }

    private:
        explicit RotatingWriter(PeriodFiles<ParquetWriter<T>> files) noexcept:
            _files(std::move(files)) {}

        PeriodFiles<ParquetWriter<T>> _files;
        std::uint64_t _rows = 0;
    };
}
