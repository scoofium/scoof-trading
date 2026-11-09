#include "visualizer/BarSource.h"

#include <utility>

#include "visualizer/BarCandles.h"

namespace scoof::visualizer {
    BarSource::BarSource(BarRequest request):
        _request(std::move(request)),
        _thread([this](const std::stop_token stop) {
            auto result = load_candles(_request, stop, _bars_read);
            const std::scoped_lock lock(_mutex);
            _result = std::move(result);
        }) {}

    BarSource::~BarSource() = default;

    std::optional<BarSource::Result> BarSource::take() {
        const std::scoped_lock lock(_mutex);
        return std::exchange(_result, std::nullopt);
    }
}
