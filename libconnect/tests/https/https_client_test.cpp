// Tests for HttpsClient against a real server, so they need internet access; `ctest -LE network`
// skips them. They check the system CA store (or the built-in bundle) trusts a public certificate.

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

#include <gtest/gtest.h>

#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"

using scoof::https::HttpsClient;
using scoof::https::HttpsConnection;
using scoof::https::HttpsResult;
using scoof::io::IOContext;

TEST(HttpsClientTest, GetsAPublicPage) {
    const IOContext context;
    auto created = HttpsClient::create(context, {.host = "www.example.com"});
    ASSERT_TRUE(created) << created.error().message();
    const auto& client = *created;

    std::optional<HttpsResult> result;
    client.request({.target = "/"}, [&](HttpsResult r, HttpsConnection) {
        result = std::move(r);
        context.stop();
    });

    std::jthread watchdog([&context](const std::stop_token& stop) {
        std::mutex mutex;
        std::condition_variable_any cv;
        std::unique_lock lock(mutex);
        if (!cv.wait_for(lock, stop, std::chrono::seconds(30), [&stop] { return stop.stop_requested(); })) {
            context.stop();
        }
    });
    context.run();

    ASSERT_TRUE(result) << "timed out";
    ASSERT_TRUE(*result) << (*result).error().error.message() << " (" << (*result).error().cause.message() << ")";
    EXPECT_EQ((*result)->status, 200u);
    EXPECT_NE((*result)->body.find("Example Domain"), std::string::npos);
}
