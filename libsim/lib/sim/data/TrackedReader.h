#pragma once

#include <type_traits>
#include <utility>

#include "sim/data/ReadProgress.h"

namespace scoof::sim {
    // What a reader's error() holds, once it has failed.
    template<typename Reader>
    using ReaderError = std::remove_cvref_t<decltype(*std::declval<const Reader&>().error())>;

    // A reader of a file, as a ReaderSource or a BookQuoteSource takes one, that writes down in
    // `progress` how far it got: a backtest keeps its sources, and they are gone with it, so
    // what runs it asks `progress`, which must outlive the reader, whether each file was read
    // through. The reader counts what it gave with count(), says why it stopped with error(),
    // and, if it leaves rows out, how many with skipped().
    //
    // Of the thread that reads it, the backtest's; `progress` is read once the backtest is done.
    template<typename Reader>
    class TrackedReader final {
    public:
        TrackedReader(Reader reader, ReadProgress<ReaderError<Reader>>& progress):
            _reader(std::move(reader)),
            _progress(&progress) {}

        [[nodiscard]]
        auto next() {
            auto item = _reader.next();
            _progress->items = _reader.count();
            if constexpr (requires { _reader.skipped(); }) {
                _progress->skipped = _reader.skipped();
            }
            if (!item) {
                _progress->error = _reader.error();
            }
            return item;
        }

    private:
        Reader _reader;
        ReadProgress<ReaderError<Reader>>* _progress;
    };
}
