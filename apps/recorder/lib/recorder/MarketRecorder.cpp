#include "recorder/MarketRecorder.h"

#include <cstddef>
#include <format>
#include <utility>

#include "store/recording/RecordedData.h"
#include "store/recording/RecordingLayout.h"
#include "model/instrument/InstrumentSpec.h"
#include "store/metadata/InstrumentMetadata.h"
#include "store/writer/InstrumentOptions.h"
#include "store/writer/RotatingBookWriter.h"
#include "store/writer/RotatingWriter.h"
#include "store/writer/RotationOptions.h"
#include "tools/str/CString.h"

namespace scoof::recorder {
    namespace {
        // What the recording keeps of `data`; bars are none of it, refused before.
        store::RecordedData recorded(const adapter::FeedData data) noexcept {
            switch (data) {
                case adapter::FeedData::Trades:       return store::RecordedData::Trades;
                case adapter::FeedData::Quotes:       return store::RecordedData::Quotes;
                case adapter::FeedData::Book:         return store::RecordedData::Book;
                case adapter::FeedData::Funding:      return store::RecordedData::Funding;
                case adapter::FeedData::Liquidations: return store::RecordedData::Liquidations;
                case adapter::FeedData::Bars:         break;
            }
            return store::RecordedData::Trades;
        }

        RecorderError not_made(const InstrumentSpec& instrument, const adapter::FeedData data, const store::StoreError& error) {
            return RecorderError{RecorderErrc::invalid_value, std::format("{} of {}: {}", data, instrument.id().value(), error.detail)};
        }

        // A RotatingWriter of `T` for `rotation`, its decimal columns at `instrument`'s scales.
        template<typename T>
        // Each file of the instrument's scales, and saying what it is of in its metadata.
        std::expected<store::RotatingWriter<T>, store::StoreError> rotating(store::RotationOptions rotation, const Instrument& instrument) {
            return store::RotatingWriter<T>::create(std::move(rotation), store::instrument_options<T>(instrument));
        }
    }

    MarketRecorder::MarketRecorder(MarketRecorderConfig config):
        _config(std::move(config)),
        _recorder(_config.async) {}

    std::filesystem::path MarketRecorder::directory_of(const InstrumentId& instrument) const {
        return store::recording_directory(_config.directory, instrument);
    }

    std::expected<void, RecorderError> MarketRecorder::add(const Instrument& instrument, const adapter::FeedData data) {
        const InstrumentSpec& spec = spec_of(instrument);
        const auto& id = spec.id();
        if (_started) {
            return std::unexpected(RecorderError{RecorderErrc::conflict, std::format("{} of {}: the recording has started", data, id.value())});
        }
        if (data == adapter::FeedData::Bars) {
            return std::unexpected(RecorderError{RecorderErrc::not_recordable, std::format("bars of {}: not recorded, as they are made of the trades", id.value())});
        }
        Sinks& sinks = _sinks[CString<>(id.value())];
        const bool added = data == adapter::FeedData::Trades  ? sinks.trades.has_value()
                         : data == adapter::FeedData::Quotes  ? sinks.quotes.has_value()
                         : data == adapter::FeedData::Book    ? sinks.books.has_value()
                         : data == adapter::FeedData::Funding ? sinks.funding.has_value()
                                                              : sinks.liquidations.has_value();
        if (added) {
            return std::unexpected(RecorderError{RecorderErrc::conflict, std::format("{} of {}: recorded already", data, id.value())});
        }

        store::RotationOptions rotation{
            .directory = directory_of(id),
            .name = store::recording_name(id, recorded(data)),
            .period = _config.period,
        };
        // A writer the recorder takes is never refused but once started, which add() is not.
        switch (data) {
            case adapter::FeedData::Trades: {
                auto writer = rotating<TradeTick>(std::move(rotation), instrument);
                if (!writer) {
                    return std::unexpected(not_made(spec, data, writer.error()));
                }
                sinks.trades = _recorder.add<TradeTick>(std::move(*writer));
                break;
            }
            case adapter::FeedData::Quotes: {
                auto writer = rotating<QuoteTick>(std::move(rotation), instrument);
                if (!writer) {
                    return std::unexpected(not_made(spec, data, writer.error()));
                }
                sinks.quotes = _recorder.add<QuoteTick>(std::move(*writer));
                break;
            }
            case adapter::FeedData::Book: {
                auto writer = store::RotatingBookWriter::create(std::move(rotation), spec, {.metadata = store::instrument_metadata(instrument)});
                if (!writer) {
                    return std::unexpected(not_made(spec, data, writer.error()));
                }
                sinks.books = _recorder.add<OrderBookDeltas>(std::move(*writer));
                break;
            }
            case adapter::FeedData::Funding: {
                auto writer = rotating<FundingRate>(std::move(rotation), instrument);
                if (!writer) {
                    return std::unexpected(not_made(spec, data, writer.error()));
                }
                sinks.funding = _recorder.add<FundingRate>(std::move(*writer));
                break;
            }
            case adapter::FeedData::Liquidations: {
                auto writer = rotating<Liquidation>(std::move(rotation), instrument);
                if (!writer) {
                    return std::unexpected(not_made(spec, data, writer.error()));
                }
                sinks.liquidations = _recorder.add<Liquidation>(std::move(*writer));
                break;
            }
            case adapter::FeedData::Bars:
                break; // refused above
        }
        return {};
    }

    void MarketRecorder::start() {
        _started = true;
        _recorder.start();
    }

    template<typename T>
    void MarketRecorder::record(const T& item, std::optional<Recorder::Sink<T>> Sinks::* sink, const store::RecordedData data) {
        const auto it = _sinks.find(item.instrument_id().value());
        if (it == _sinks.end() || !(it->second.*sink)) {
            ++_unrecorded;
            return;
        }
        // Seen, whether or not the writer has room for it: the feed is what is watched here.
        DataSeen& seen = it->second.seen[static_cast<std::size_t>(data)];
        ++seen.items;
        seen.last = item.ts_local().since_epoch();
        // A full queue drops the item, which the recorder counts: dropped() says how many.
        if (_recorder.record(*(it->second.*sink), item)) {
            ++_recorded;
        }
    }

    void MarketRecorder::record(const TradeTick& trade) {
        record(trade, &Sinks::trades, store::RecordedData::Trades);
    }

    void MarketRecorder::record(const QuoteTick& quote) {
        record(quote, &Sinks::quotes, store::RecordedData::Quotes);
    }

    void MarketRecorder::record(const OrderBookDeltas& book) {
        record(book, &Sinks::books, store::RecordedData::Book);
    }

    void MarketRecorder::record(const FundingRate& funding) {
        record(funding, &Sinks::funding, store::RecordedData::Funding);
    }

    void MarketRecorder::record(const Liquidation& liquidation) {
        record(liquidation, &Sinks::liquidations, store::RecordedData::Liquidations);
    }

    MarketRecorderStats MarketRecorder::stats() const noexcept {
        return MarketRecorderStats{
            .recorded = _recorded,
            .unrecorded = _unrecorded,
            .dropped = _recorder.dropped(),
            .written = _recorder.written(),
            .failed = _recorder.failed(),
        };
    }
}
