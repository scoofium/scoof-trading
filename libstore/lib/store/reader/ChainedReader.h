#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "store/StoreErrc.h"
#include "store/StoreError.h"

namespace scoof::store {
    // A reader of `Reader`'s files one after the other, as one: the files of a recording, a
    // period each, read in the order given, which must be the order of their items. Only one
    // is open at a time, so that a month of files costs no more than one. `Reader` is one of
    // libstore's, opened by its `open(path, columns, context...)`: `Context` is what a reader
    // needs besides its columns, the same for every file, kept by value, as BarReader's
    // BarType, held by a std::reference_wrapper, as its bars refer to it.
    //
    // The first file is opened by open(), so that what is wrong with the files' layout is known
    // at once; each after it when the one before is read through. What stops it, a file that
    // cannot be opened or read, is error()'s to say, naming the file when there are several,
    // and path() is that file.
    template<typename Reader, typename Columns, typename... Context>
    class ChainedReader final {
    public:
        using Item = std::remove_cvref_t<decltype(*std::declval<Reader&>().next())>;

        // Fails as the first file fails to open, or when there is none.
        [[nodiscard]]
        static std::expected<ChainedReader, StoreError> open(std::vector<std::filesystem::path> paths, Columns columns, Context... context) {
            if (paths.empty()) {
                return std::unexpected(StoreError{StoreErrc::open_failed, "no file to read"});
            }
            auto first = Reader::open(paths.front(), columns, context...);
            if (!first) {
                return std::unexpected(std::move(first.error()));
            }
            return ChainedReader(std::move(paths), std::move(columns), std::tuple<Context...>(std::move(context)...), std::move(*first));
        }

        // The next item, of the file being read or of those after it; nothing once there is
        // none, or once a file could not be opened or read, when error() says why. A reader
        // that has failed stays so.
        [[nodiscard]]
        std::optional<Item> next() {
            while (_reader) {
                auto item = _reader->next();
                if (item) {
                    ++_count;
                    return item;
                }
                if (_reader->error()) {
                    fail(*_reader->error());
                    _reader.reset();
                    return std::nullopt;
                }
                _skipped_before += skipped_of(*_reader);
                _reader.reset();
                if (_file + 1 == _paths.size()) {
                    return std::nullopt;
                }
                ++_file;
                auto opened = std::apply([this](const Context&... context) { return Reader::open(_paths[_file], _columns, context...); }, _context);
                if (!opened) {
                    fail(opened.error());
                    return std::nullopt;
                }
                _reader.emplace(std::move(*opened));
            }
            return std::nullopt;
        }

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Items read so far, of all the files.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count;
        }

        // Rows left out so far, of all the files, by readers that leave some out.
        [[nodiscard]]
        std::uint64_t skipped() const noexcept {
            return _skipped_before + (_reader ? skipped_of(*_reader) : 0);
        }

        // The file being read, or the last one read: the one that failed, once one has.
        [[nodiscard]]
        const std::filesystem::path& path() const noexcept {
            return _paths[_file];
        }

        // The files there are to read.
        [[nodiscard]]
        std::size_t files() const noexcept {
            return _paths.size();
        }

    private:
        ChainedReader(std::vector<std::filesystem::path> paths, Columns columns, std::tuple<Context...> context, Reader first):
            _paths(std::move(paths)),
            _columns(std::move(columns)),
            _context(std::move(context)),
            _reader(std::move(first)) {}

        // Stops for `error`, of the file being read.
        void fail(const StoreError& error) {
            _error = _paths.size() == 1 ? error : StoreError{error.errc, std::format("{}: {}", _paths[_file].string(), error.detail)};
        }

        static std::uint64_t skipped_of(const Reader& reader) noexcept {
            if constexpr (requires { reader.skipped(); }) {
                return reader.skipped();
            } else {
                return 0;
            }
        }

        std::vector<std::filesystem::path> _paths;
        Columns _columns;
        std::tuple<Context...> _context;
        std::optional<Reader> _reader;
        std::size_t _file = 0;
        std::optional<StoreError> _error{};
        std::uint64_t _count = 0;
        std::uint64_t _skipped_before = 0;
    };
}
