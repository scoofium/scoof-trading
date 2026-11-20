#include "downloader/PacedFetch.h"

#include <deque>
#include <memory>
#include <string>
#include <utility>

#include "connect/io/Timer.h"

namespace scoof::downloader {
    namespace {
        // The requests waiting for their turn, and when the next may go.
        class Pacing final: public std::enable_shared_from_this<Pacing> {
        public:
            Pacing(const io::IOContext& context, adapter::RestFetch fetch, const std::chrono::milliseconds gap):
                _context(context),
                _fetch(std::move(fetch)),
                _gap(gap) {}

            void ask(std::string target, adapter::FetchHandler handler) {
                _waiting.push_back(Request{.target = std::move(target), .handler = std::move(handler)});
                if (!_timer.pending()) {
                    send();
                }
            }

        private:
            struct Request final {
                std::string target;
                adapter::FetchHandler handler;
            };

            // Sends the first request waiting if its time has come, and waits for the time of
            // the one that is next then.
            void send() {
                if (_waiting.empty()) {
                    return;
                }
                const auto now = std::chrono::steady_clock::now();
                if (now >= _next) {
                    Request request = std::move(_waiting.front());
                    _waiting.pop_front();
                    _next = now + _gap;
                    // It may answer at once, and the answer ask for more: nothing is held across it.
                    _fetch(std::move(request.target), std::move(request.handler));
                }
                if (!_waiting.empty()) {
                    // By a weak reference, as the timer is the object's own.
                    _timer = _context.after(_next - std::chrono::steady_clock::now(), [weak = weak_from_this()] {
                        if (const auto alive = weak.lock()) {
                            alive->send();
                        }
                    });
                }
            }

            const io::IOContext& _context;
            adapter::RestFetch _fetch;
            std::chrono::milliseconds _gap;
            std::deque<Request> _waiting;
            std::chrono::steady_clock::time_point _next{};
            io::Timer _timer;
        };
    }

    adapter::RestFetch paced_fetch(const io::IOContext& context, adapter::RestFetch fetch, const std::chrono::milliseconds gap) {
        if (gap <= std::chrono::milliseconds::zero()) {
            return fetch;
        }
        return [pacing = std::make_shared<Pacing>(context, std::move(fetch), gap)](std::string target, adapter::FetchHandler handler) {
            pacing->ask(std::move(target), std::move(handler));
        };
    }
}
