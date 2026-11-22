#include "tsdb/sink/TableSetup.h"

#include <utility>

namespace scoof::tsdb {
    TableSetup::TableSetup(const io::IOContext& context, std::unique_ptr<TableMaker> maker, std::vector<TableSchema> tables, output::Reporter& reporter,
                           const std::chrono::milliseconds retry, std::move_only_function<void()> on_ready):
        _context(context),
        _maker(std::move(maker)),
        _tables(std::move(tables)),
        _reporter(reporter),
        _retry(retry),
        _on_ready(std::move(on_ready)) {
        make();
    }

    void TableSetup::make() {
        if (done()) {
            if (auto ready = std::exchange(_on_ready, nullptr)) {
                ready();
            }
            return;
        }
        // The maker is destroyed with the setup, calling nothing back then.
        _maker->make(_tables[_next], [this](const std::expected<void, TableError>& made) { on_answer(made); });
    }

    void TableSetup::on_answer(const std::expected<void, TableError>& made) {
        if (made) {
            ++_next;
            if (done() && _told) {
                _reporter.info("tsdb: tables made");
            }
            return make();
        }

        if (!_told) {
            _told = true;
            _reporter.error("tsdb: the tables could not be made, trying again every {}: {}", _retry, made.error().detail);
        }
        _timer = _context.after(_retry, [this] { make(); });
    }
}
