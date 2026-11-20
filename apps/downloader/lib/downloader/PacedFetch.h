#pragma once

#include <chrono>

#include "adapter/common/rest/RestFetch.h"
#include "connect/io/IOContext.h"

namespace scoof::downloader {
    // `fetch`, with at least `gap` between the requests it sends, in the order they were asked
    // for: what keeps a long download within what a venue allows. A venue's history pages by
    // itself, sending its next request as soon as the last is answered, and knows nothing of
    // this; nor does it need to know any venue's limits. A gap of zero leaves `fetch` as it is.
    //
    // `context` must outlive what it returns, whose copies share their waiting requests. Use
    // them on the context's thread.
    [[nodiscard]]
    adapter::RestFetch paced_fetch(const io::IOContext& context, adapter::RestFetch fetch, std::chrono::milliseconds gap);
}
