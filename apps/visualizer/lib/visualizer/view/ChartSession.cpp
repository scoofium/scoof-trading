#include "visualizer/view/ChartSession.h"

#include <format>
#include <stop_token>
#include <string_view>
#include <utility>

#include "ui/style/Colour.h"
#include "ui/widget/Text.h"
#include "visualizer/bars/BarCandles.h"
#include "visualizer/bars/LoadedCandles.h"

namespace scoof::visualizer {
    namespace {
        // A span of seconds as people say it: 1m, 4h, 2d, 1w.
        std::string span_text(const double seconds) {
            const auto whole = static_cast<long long>(seconds);
            if (whole % 604800 == 0) {
                return std::format("{}w", whole / 604800);
            }
            if (whole % 86400 == 0) {
                return std::format("{}d", whole / 86400);
            }
            if (whole % 3600 == 0) {
                return std::format("{}h", whole / 3600);
            }
            if (whole % 60 == 0) {
                return std::format("{}m", whole / 60);
            }
            return std::format("{}s", whole);
        }

        constexpr ui::Colour ERROR_COLOUR{0.95f, 0.45f, 0.40f, 1.0f}; // as the viewer's own errors
    }

    ChartSession::ChartSession(BarRequest request, std::function<void()> notify):
        _request(std::move(request)),
        _title(std::format("{} {}", _request.instrument.value(), _request.bars.to_string())),
        // Of its own copy of the request, which outlives nothing it is given.
        _load([request = _request](const std::stop_token stop, LoadProgress& progress) { return load_candles(request, stop, progress); }, std::move(notify)) {}

    void ChartSession::update() {
        if (_chart || _error) {
            return;
        }
        auto result = _load.take();
        if (!result) {
            return;
        }
        if (!*result) {
            _error = std::move(result->error());
            return;
        }
        LoadedCandles& loaded = **result;
        _days = loaded.days;
        _refused = loaded.refused;
        _incomplete = loaded.incomplete.size();
        _chart.emplace(_title, std::move(loaded.candles));
    }

    std::string ChartSession::status() const {
        if (_error) {
            return std::format("{}: {}", _title, _error->detail);
        }
        if (!_chart) {
            return std::format("{}: loading, {} bars read", _title, _load.count());
        }
        const auto& shown = _chart->shown();
        std::string text = std::format("{}: {} bars of {} days, candles of {} shown, {} of them", _title, _chart->levels().candles().size(), _days,
                                       span_text(shown.candle_span), shown.candles);
        if (_refused > 0) {
            text += std::format(", {} bars left out, of times shown already", _refused);
        }
        if (_incomplete > 0) {
            text += std::format(", {} days still being written left out", _incomplete);
        }
        text += ". F shows all";
        return text;
    }

    void ChartSession::draw() {
        update(); // the viewer's, if it was not called already this frame
        if (_chart) {
            _chart->draw();
        } else if (_error) {
            ui::text(ERROR_COLOUR, to_string(_error->errc));
            ui::text_wrapped(_error->detail);
        } else {
            // Its count, of when it was last woken: by the load, as it goes and once it is done.
            ui::text(std::format("Loading {}: {} bars read", _title, _load.count()));
        }
    }
}
