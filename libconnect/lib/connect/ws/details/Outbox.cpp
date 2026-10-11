#include "connect/ws/details/Outbox.h"

namespace scoof::ws::detail {
    std::optional<std::string_view> Outbox::front() {
        if (_index == _writing.count()) {
            _writing.clear();
            _index = 0;
            _offset = 0;
            _writing.swap(_pending);
        }

        if (_index == _writing.count()) {
            return std::nullopt;
        }

        return _writing.frame(_index, _offset);
    }

    void Outbox::pop() {
        _offset += _writing.frame(_index, _offset).size();
        ++_index;
    }

    void Outbox::clear() noexcept {
        _pending.clear();
        _writing.clear();
        _index = 0;
        _offset = 0;
    }
}
