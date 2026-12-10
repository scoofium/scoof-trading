# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Scoofium: C++23 trading infrastructure (market data, execution, risk, backtesting) for crypto
venues, currently Binance (its USDⓈ-M futures), Bybit and OKX (V5 APIs). Developed with GCC 15 / Clang 21 and CMake 4 on
Ubuntu 26.04; `.devcontainer/` has the toolchain. Windows builds with MSVC (`msvc-*` presets).

## Build and test

Everything goes through `CMakePresets.json` (Ninja, build tree in `build/<preset>/`). The plain
presets use the system's default compiler; `gcc-*` / `clang-*` pin one. On Windows, `msvc-debug`,
`msvc-release` and `msvc-relwithdebinfo` build with cl and Ninja from a Visual Studio developer
prompt (no sanitizer or coverage presets there). With MSVC, Arrow is built Debug for a Debug build,
as the debug CRT can't be mixed with the release one; BoringSSL uses NASM when it is installed.

```sh
cmake --workflow --preset release       # configure + build + test in one go (also debug, gcc-*, clang-*)

cmake --preset asan                     # build types: debug, release, relwithdebinfo, asan, usan, coverage
cmake --build --preset asan
ctest --preset asan                     # offline tests only

ctest --preset release -R bybit_symbology            # tests whose name matches
build/release/libadapter/tests/bybit/bybit_symbology_test --gtest_filter='BybitSymbologyTest.*'   # one gtest binary directly
ctest --preset network                  # only the tests against the real exchanges (release build)
ctest --preset display                  # only the tests that open a window (debug build)
cmake --workflow --preset coverage      # Clang's coverage of the offline tests: build/coverage/coverage/
```

- Test labels: `network` hits Bybit/OKX live servers and is excluded from every preset but
  `network`; `display` opens a real window, needing a display and OpenGL 3.3, which CI's
  machines lack, and is excluded from every preset but `display`; `bench` is a one-iteration smoke run of each benchmark, excluded from the
  unoptimized presets (debug, asan, usan, coverage).
- `Asan` / `Usan` / `Coverage` are custom build types (`cmake/BuildType.cmake`): Debug flags plus
  the sanitizer. UBSan is `-fno-sanitize-recover`, so UB fails the test.
- Coverage is Clang's source-based coverage alone (the `coverage` preset pins Clang; a
  Coverage build of another compiler stops at configure). Each test process writes a raw
  profile under `build/<preset>/profiles/`; `cmake/Coverage.cmake`'s `coverage-clean` removes
  them, and `coverage-report` (`cmake/CoverageReport.cmake`) merges them with
  `llvm-profdata` and writes, with `llvm-cov` of the compiler's version, `summary.txt` (each
  file), `libraries.md` (each library), `html/` and `lcov.info` under `build/<preset>/coverage/`,
  of the project's own code alone: not the tests, benchmarks, examples, or `_deps/`. It reads
  every test's binary, which `add_test_executable()` records. The `coverage` workflow preset
  does it all: build, clean, test, report.
- Release/RelWithDebInfo use LTO (`SCOOF_LTO`). Warnings are errors for the project's own targets
  (`SCOOF_WARNINGS_AS_ERRORS`, via `strict_build_mode()`); fetched dependencies are `SYSTEM`.
- Other options: `SCOOF_BUILD_BENCHMARKS`, `SCOOF_BUILD_EXAMPLES`, `SCOOF_EMBED_CA_BUNDLE`,
  `SCOOF_BUILD_UI` (libui and the viewer, with GLFW, Dear ImGui and ImPlot).
- Dependencies are fetched by FetchContent with pinned URL + SHA256 (`cmake/Boost.cmake`,
  `BoringSSL.cmake`, `SimdJson.cmake`, `Testing.cmake` for GoogleTest, `Benchmarks.cmake`). Their
  archives need a UTF-8 locale to extract (`LANG=C.UTF-8`). BoringSSL stands in for OpenSSL:
  `cmake/FindOpenSSL.cmake` answers `find_package(OpenSSL)` (Boost.Redis asks) with its targets,
  aliased `OpenSSL::SSL` and `OpenSSL::Crypto`, so the system's OpenSSL is never linked.
- The UI's (`cmake/Glfw.cmake`, `ImGui.cmake`, `ImPlot.cmake`), fetched the same way:
  GLFW 3.5.1, ImGui 1.93.0 of its docking branch, and ImPlot 1.1, the release that supports it.
  ImGui and ImPlot have no CMake build, so their targets are made there, built only when
  linked: `imgui::imgui`, `imgui::glfw_opengl3` (the backends of a window), `imgui::null` (no
  window, for tests, which run with no display), `implot::implot`; obsolete functions left
  out. GLFW and the OpenGL 3 backend load GL at run time, so no GL headers are needed
  (`GLFW_INCLUDE_NONE`); X11's are, on Linux, and Wayland's are built for when found
  (`libwayland-dev`, `libxkbcommon-dev`), else GLFW opens its windows through X11.
- Apache Arrow (`cmake/Arrow.cmake`) is the exception: FetchContent only downloads it, and
  `ExternalProject` builds it as a separate Release project (its build can't be an
  `add_subdirectory`), exposing `Parquet::parquet`/`Arrow::arrow` as imported targets. Its own
  bundled dependencies (Thrift, Boost, codecs) are downloaded at configure time, at the versions
  and SHA256s in Arrow's `versions.txt`, into `SCOOF_ARROW_THIRDPARTY_DIR` (point every build
  tree at one directory to share them), and handed to its build through `ARROW_<NAME>_URL`. Its
  build output goes to logs under `_deps/arrow_build-prefix`, shown only on failure.
- CI (`.github/workflows/ci.yml`) builds and tests `release`, `asan`, `usan` in an `ubuntu:26.04`
  container, and `msvc-release`, `msvc-debug` on `windows-latest`. Coverage is run by hand
  (`cmake --workflow --preset coverage`), not on CI.
- Compiler-specific attributes go through macros in `libtools/lib/tools/Config.h` (`SCOOF_FLATTEN`,
  `SCOOF_NOINLINE`, `SCOOF_NO_UNIQUE_ADDRESS`): MSVC warns of unknown ones, and warnings are errors.

## Architecture

Each `libX/` is one CMake library (some split per venue) with `lib/` (the include root, holding
a folder named for the library with its sources and headers), `tests/`, and optionally
`bench/` and `examples/`. Dependencies, bottom up:

- **libtools** (`tools`, header-only): shared utilities, e.g. `tools/str/CString.h`,
  `tools/Overloaded.h` (lambdas as one visitor, for a `std::visit` that handles every
  alternative, a lambda each, where a chain of `std::get_if` would pass a new one over;
  `tools/OneOf.h`, a concept, for one lambda of several named alternatives alike),
  `tools/net/HostPort.h` (a `HOST[:PORT]` option, which the robot and the collector take),
  `tools/time/DayText.h` (`parse_day()`, a day as 2026-10-01, for the programs' `--from` and
  `--to`, refusing one no month has, which `std::chrono::parse` into `sys_days` does not with
  MSVC), `tools/protocol/` (namespace `scoof::protocol`: `ParseError` of a `ParseErrc` and
  the field at fault, `NamedEnum`'s `parse()` and `to_string()` of the names a venue writes,
  and `protocol::Decimal`, what the venues' parsers share of reading text), and `tools/decimal/` (`Fixed<Raw, Tag>`, a raw value with the precision it carries,
  of which libmodel's `Price`, `Quantity`, `Money` and `Rate` are kinds, `SignedFixed` the
  untagged signed one, a precision always below `PRECISION_LIMIT`; whose values
  compare by value at any precisions, `identical()` telling 1.5 from 1.50, and whose
  `checked_add()` / `checked_sub()` work at the finer of two; `DecimalText.h`, which reads decimals from their text exactly:
  what strategies, programs and the venues' parsers read numbers with; `FixedScaled.h`'s
  `product_at()` (of two or three values) and `quotient_at()`, a value worked out at a
  precision, exact on the way in 256 bits and rounded once, what fees, funding, notionals
  (libmodel's `notional_at()`) and average prices are worked out with; `FixedCast.h`'s
  `fixed_cast<To>()` (of one raw type) and `checked_fixed_cast<To>()` (across signedness,
  nothing where it does not hold), a value as another kind, the same number at the same
  precision, which a value is never rebuilt of another's `raw()` for (libmodel's
  `as_money()`, a quantity of a coin as its money); `FixedDouble.h`'s
  `to_double()`, a value as the nearest double, for what is not exact anyway, indicators and
  charts, never to decide an order, a header of its own so that it is not offered at every
  `Fixed`).
- **libmodel** (`model`): the domain's values: prices, quantities, instruments, ticks, bars,
  order books and deltas, orders, fills, positions, funding rates and the payments they make,
  and the liquidations venues push (`Liquidation`: the side of the position, its bankruptcy
  price and size; a sample, as venues leave some out). Nothing runs here. A pair's `Position` holds its base currency (`Position::of()`): a fee
  charged in it comes out of the quantity, and what is finer than the size precision is kept
  as `dust()`. Contracts are perpetuals (`CryptoPerpetual`), linear only, settled in the
  quote currency and sized in the base currency: a venue that sizes them in contracts converts
  by the instrument's `contract_size()` (OKX's, in `adapter/okx/instrument/ContractSizing.h`).
  Inverse ones are not modelled, nor dated futures, as nothing would settle them at their
  delivery: the adapters skip both, and libstore refuses a file's instrument of kind "future". `schema/`: a type's `Schema<T>`, kept with the type (TradeTick, QuoteTick,
  Bar, OrderBookDeltas, FundingRate, OrderFilled, `Order`, its state after an event, and
  `MarkedPosition`, a position valued at a mark at its `ts_local`): its fields' names and getters (`Field`, `EnumField`) and, for types that can be built
  back, `make()` through the type's own checks, given first what an item needs besides its
  fields (a bar, its `BarType`), refusing with a `FieldError`. Lists are shown as spans and
  built of vectors (`ReadValue`). It writes nothing: each format (libstore's Parquet) walks the fields, so
  that the same type has the same fields everywhere. Mostly in headers; the larger methods of `Order`, `Position`,
  `OrderBook`, `OrderBookDeltas::from` and `Instruments::add` are compiled in their `.cpp`s.
- **libengine** (`engine`, mostly templated over the market-data types, in its headers; what
  is not, the `ExecutionEngine`, `RiskEngine`, bar aggregators, `ManualClock` and indicators,
  has its larger methods compiled in their `.cpp`s): message bus,
  `DataEngine` with its cache and `DataClient`s, bar aggregators, clocks (live and
  `ManualClock`), indicators bound to the bus (and order flow ones, such as `Absorption`, which a
  strategy feeds its trades and quotes as `FlowEvent`s, and `LiquidationFlow`, its liquidations by side within a window), `ExecutionEngine` (which also keeps each venue's
  `AccountBalance`s, from its client's `handle_balances()`: a pair's position is checked against,
  or seeded from, its base currency's balance, less the `set_reserve()` of coins that are not
  the strategies'), `RiskEngine` (pre-trade checks, trading state; of a pair, a sell no larger
  than what is held, a buy no larger than the free quote balance can pay for), the `Strategy` base (a strategy that must not act on top of an order
  of its own under way asks `waiting_for_orders()`, and is called back with `on_orders_done()`
  once they are done, after the position a closing fill moved), and `Node` (`engine/node/Node.h`): the engines, risk and
  strategies wired the one way, with `InternalBars` when bars are among its types, started in
  three steps (data, execution, strategies) by what runs it, each only once the clients of the
  step before are ready. `live::LiveNode` and
  `sim::Backtest` are both drivers of a `Node`, so wiring that should be the same live and in a
  backtest goes there, not in either. `Venue<Ts...>` (`engine/node/Venue.h`) is what connects a `Node`
  to a venue, real or simulated: `attach(node, instruments)` adds the venue's clients.
- **libconnect** (`connect`): `connect/io/` (namespace `scoof::io`), the event loop, timers and
  signals over Asio's `io_context`, behind types of its own (`IOContext`, `Timer`,
  `SignalWatch`; Asio only in `io/details/`), so that Asio does not leak into users' headers;
  and on it, TLS, WebSocket and HTTPS clients over Boost.Beast and BoringSSL (the HTTPS one
  also of plain HTTP, `HttpsOptions::tls` off, for a server beside the program). `ilp/`
  (namespace `scoof::ilp`) writes InfluxDB Line Protocol over HTTP, as QuestDB takes it, knowing nothing of the
  model: `IlpBuffer`, lines of a table, its symbols, its columns (doubles, and their arrays, in
  binary from protocol v2; `IlpDecimal`s, exact, from v3) and a designated timestamp, bytes
  alone, a line refused (`IlpError`) leaving nothing of it; and `IlpClient`, which sends
  buffers over HTTP to its `write_target` from any thread, never waiting: those waiting go together up
  to `max_request_bytes`, past `max_pending_bytes` dropped and counted (`IlpStats`), the
  server's `settings_target` asked first for the versions it takes (none asked if empty: `version` is
  taken as given), both QuestDB's by default (`/write?precision=n`, `/settings`), a batch it could not be reached
  for or was busy for sent again until `retry_timeout`, one it refused lost and told to
  `on_failure` (`IlpFailure`, with what QuestDB said); `ilp_authorization()`, the header
  of its credentials, for QuestDB's other endpoints too. Its tests run against
  `connect_test_support`'s `HttpTestServer`. `connect_redis` is its Redis client (`RedisClient`, over Boost.Redis, RESP3), a target
  of its own so that programs without one don't build Boost.Redis: pipelined requests with a
  timeout each, replies viewed in place (`RedisReplies`), and subscriptions sent again on each
  new connection. Its `stream/` reads Redis Streams: `RedisStreamEntry` and the parsers of
  `RedisStreams.h`, and `RedisStreamReader`, on a client of its own, which reads a stream's
  history in pages of XRANGE, then follows it with XREAD BLOCK, carrying on after the last entry
  it handed on when a read fails. Its `publish/` has `RedisPublishQueue`, what the collector's
  publisher sends through: it never waits, dropping and counting
  (`RedisPublishStats`) past `max_pending` unanswered, and tells liboutput's `Reporter` once of
  dropping and once of failing, until requests go and succeed again. `connect_test_support` provides a loopback WebSocket server, a loopback Redis
  server (`RedisTestServer`) and localhost certificate for tests of this and higher libraries.
- **libtsdb** (`tsdb`, `tsdb_questdb`, namespace `scoof::tsdb`, on libmodel and libconnect): the
  model's values as lines of libconnect's `IlpBuffer`, for a time-series database that takes
  ILP; lines only, `IlpClient` sends them. `tsdb` knows no database: what a database must do
  besides taking lines is its backend's (`backend/TsdbBackend`), each in a target of its own, as
  a venue's adapter is, so that a program links only the one it writes to and says which, and
  the robot and the collector know none. `table/`: `TsdbTable<T>` (of the model's types in
  `TsdbTables.h`), a type's table, its designated field (ts_venue; an order's ts_last_local, a
  position's ts_local), its keys (what tells one row from another), the text it keeps as symbols,
  and the fields it omits, named (a position's commissions, a list, as the fills hold them):
  `orders` is an order after each event, `positions` a position each time it is valued; and a
  table as data, `TableSchema` (its `TableColumn`s, each of a `ColumnType`, its designated time
  and keys), of a type by `table_schema<T>()` (`TableSchemas.h`, through the same field types as
  the lines), of BookRows' by `book_table_schema()`, which a backend makes as its DDL says.
  `row/RowWriter.h`'s `write_row()` walks the type's model `Schema`, so that a column is named
  as in Parquet: instrument ids, bar types and enums as symbols first, prices, sizes and money
  as decimals at their own precisions (protocol v3), text, whole numbers, flags and times, a
  field of no value left out, a count beyond a LONG refusing the line (`IlpBuffer::discard_line()`). `book/BookRows` keeps each instrument's `OrderBook` and writes
  it after every update, from its first snapshot on (a stale update, sent again or late, passed
  over; one it cannot take, of another precision, making it wait for the next snapshot): `bids`
  and `asks` as DOUBLE[2][n] of the top levels' prices then sizes, best first (doubles, for
  reading). These encodings (v3's
  decimals and timestamps, v2's arrays) are QuestDB's extensions of ILP: a backend of a database
  of v1 alone would choose them, in `write_row()`. `backend/`: `TsdbBackend` (`ilp_options()`,
  where its client sends; `table_maker()`) and `TableMaker`, which makes a `TableSchema` on the
  home loop, answering `TableError` (`TableErrc`: refused, unreachable).
  `sink/`: `TsdbSink`, made of a backend, where a program writes them, on a loop of its own, its home (the
  robot's node's, the collector's feed's): `make_tables()` of `TableSchema`s through the
  backend's maker (`TableSetup`, a table at a time, tried again every `setup_retry` until made),
  lines kept until they are, then handed every `flush_every` to an `IlpClient` on a loop and a thread of the
  sink's own (`details/SendingLoop`); what the client fails at comes back through
  `IlpFailures`, reported from home, once until lines are taken again; `close()` waits a little
  for what is left, and what is written after it is dropped and counted. `questdb/` (`tsdb_questdb`, namespace `scoof::tsdb::questdb`): `QuestDb`, the
  backend of QuestDB: lines to `/write`, after `/settings`, and `ExecTableMaker`, each table's
  `create_table()` (`CreateTable.h`: QuestDB's SQL, CREATE TABLE IF NOT EXISTS, made before the
  first line, as its own tables of lines would have decimals of 3 places: each decimal column of
  one scale, `QuestDbOptions`, 38 digits, 18 places, partitioned (`Partition`), WAL, its keys as
  DEDUP UPSERT KEYS) sent to `/exec`. Its tests, and those of what writes through it, run against
  `tsdb_test_support`'s `QuestDbTestServer`, which answers as QuestDB does; the sink's own, of
  its `FakeBackend`, whose tables are made or refused as a test says.
- **libadapter** (`adapter_common`, `adapter_binance`, `adapter_bybit`, `adapter_okx`): a venue's all, below the
  engine, in one directory, `adapter/<venue>/`. Its `protocol/` (namespace `scoof::<venue>`)
  is the venue's messages, parsers (simdjson) and request builders (HMAC signing), with no IO:
  bytes in, messages out, including nothing of libconnect nor of the model, so that it is
  tested on bytes alone; `common/protocol/` is what they share (`ParseBuffers`, and in
  `details/` the JSON readers and writers and `Hmac`). The rest turns the venue's libconnect
  streams and its protocol's messages into the model's data, orders and positions, handed on
  through callbacks. It handles reconnecting streams, instrument loading, history (`MarketFeed`, with
  perpetuals' funding rates: Bybit's from its tickers, OKX's from "funding-rate", Binance's
  from its mark prices, each passed on only when it changes; contracts' liquidations: Bybit's
  "allLiquidation", OKX's "liquidation-orders", one subscription of every instrument of a
  type, filtered to those subscribed to, Binance's "forceOrder" of each; and each stream's
  outages, as `FeedOutage`s of what it carried, from `on_disconnected` to `on_reconnected`).
  Each venue's `MarketFeed` derives from `common/details/MarketFeedBase.h`, what they all do
  alike (loading the instruments before the streams connect, the streams, the bar types, the
  history loader, starting, stopping and resetting), and its streams from `MarketStream`; what
  is a venue's own, its subscriptions and what its pushes say, stays in its feed. Books whose
  snapshots come on the stream (Bybit's, OKX's) go through `apply_pushed_book()`
  (`common/details/BookUpdates.h`), which asks for a new snapshot when an update is missing or
  does not fit. Binance's books are a REST snapshot and the stream's changes after it, put together by
  `common/details/DiffBookSync.h`, which a venue of such books shares; its streams are split
  in two routes (`MarketRoute`: the books on "public", the rest on "market"). Then execution
  tracking and the private feeds (`PrivateFeed`: login, then the account's orders,
  fills, positions and balances, the latter also as the model's `AccountBalance`s, which the
  trackers make at the precisions of `Currencies`, and, of Bybit, the funding its positions pay, which the
  `ExecutionEngine`'s positions keep apart from their profit; OKX and Binance push none, so
  their execution clients ask for it by REST). Binance's private stream has no login: it is
  addressed by a listen key its REST API hands out, which `StreamConnection`'s
  `EndpointSource` asks for before each connection, kept alive while connected; its order
  pushes carry their fills, and positions are of one-way mode alone. It does not depend on libengine. `adapter::Environment`
  (`adapter/common/Environment.h`) names mainnet, testnet or demo trading; Bybit has all three, OKX no
  testnet, Binance no demo (its testnet is what Binance calls demo trading, of keys and hosts of
  its own). One target per venue so an application links only what it
  trades.
- **liblive** (`live_common`, `live_binance`, `live_bybit`, `live_okx`, headers under `live/`, namespace
  `scoof::live`): the engine's clients, made of the adapters, above both libraries. `LoopClock`
  is the engine's `Clock` on the event loop; `FeedDataClient` its `DataClient` over a venue's
  `MarketFeed`; `BinanceExecutionClient`, `OkxExecutionClient` and `BybitExecutionClient` its `ExecutionClient`s, on the
  shared `RestExecutionClient`: orders placed, amended and canceled over signed REST, their
  events from the `PrivateFeed`; Bybit's syncs positions, open orders and, as its wallet topic
  pushes only changes, the wallet's balances by REST on each login,
  and looks up orders whose outcome was unknown; OKX's asks for the account's funding bills
  every `ExecutionClientConfig::funding_poll`, as OKX pushes no funding. Binance's does both:
  on each login it checks the account is in one-way mode and syncs positions, balances and open
  orders, looks orders up, and asks for the account's funding income every `funding_poll`. `LiveNode` is `sim::Backtest`'s live
  counterpart: data clients, then execution clients, then strategies, each once the step before
  is ready. `live::Venue<Ts...>` is the engine's `Venue` for a real venue, the same whatever
  the venue: `configure()` gives it the environment, API key and events
  (`VenueSettings`, with its `Reserve`s, which `attach()` sets on the execution engine under the
  venue's `id()`), then `attach()` adds its clients to the `LiveNode`'s `node()`. `BinanceVenue`, `BybitVenue` and `OkxVenue` make the HTTPS clients
  and both of the engine's clients for the instruments asked for.
- **libsim** (`sim`): backtesting, by folder under `lib/sim/`: `matching/` (`OrderMatcher`),
  `exchange/` (`SimulatedExchange`), `account/` (`SimAccount`), `data/` (the `DataSource`s
  replayed, `BacktestDataClient`, and `TrackedReader`, which writes down how far a file's reader
  got) and `backtest/` (`Backtest`, its config and result: the
  fills, the `RoundTrip`s they made, and each venue's equity curve, valued after every fill,
  at every funding charge and every `BacktestConfig::equity_every`, open positions at the price they would close at; what they
  come to, `TradeStats` and `EquityStats`, and `write_results()`, which writes them as
  `trades.csv` and `equity.csv`), which
  replays data through the engines on a `ManualClock`, reading its sources as it goes and
  keeping only the newest `BacktestConfig::history` items of each type and instrument, for the
  strategies' history requests. A simulated venue fills against quotes
  when it has them, else against the last trade: replaying a recorded book through
  `BookQuoteSource` is what makes orders pay the spread. Takers fill at the top of the book
  only. A pair trades as on a spot account: its fills are cash, moving both of its
  currencies' balances, a buy's fee is charged in the base currency it receives, an order the
  balance cannot pay for is refused, and a venue that trades pairs reports its balances, what
  is locked of them too, to the engine as a real one does; its equity values a pair's holding
  at the mark, and its drawdown takes it at cost, so that buying is no fall. A simulated
  venue charges funding to its open positions at each `FundingRate`'s
  funding time, kept apart from profit and fees in its account and `VenueResult::funding`.
  A resting limit order fills on a trade at its price as `MatchingOptions::touch` says
  (`TouchFill`: never, always, or by its place in the queue: behind what its price showed
  when it came to rest, which the matcher knows for every price once given the book). `SimVenue` is the engine's `Venue`
  for a simulated one, attached to a backtest's `node()` as a real venue is to a live one. Kept
  separate so live builds never link it.
- **liboutput** (`output`, on libtools alone): asynchronous writers on their own thread
  (`writer/`, `sink/`), and `report/`: the `Reporter` that the robot, its strategies, the
  collector and the downloader speak through, at three levels (`detail` for what happens all
  the time, such as each bar; `info`; `error`). Nothing in librobot, in a strategy or in the
  collector's and downloader's libraries prints: a program gives a `ConsoleReporter` (the
  collector and the downloader one whose lines are stamped, `stamped_line()`), a test a
  `RecordingReporter`, the live robot an `AsyncReporter`, which writes through `AsyncWriter`
  from a thread of its own, so that trading never waits for the console or a log file; it
  drops and counts what the writer has no room for, and writes errors to the standard error at
  once.
- **librobot** (`robot`, `robot_live`, `robot_tsdb`, `robot_backtest`, namespace
  `scoof::robot`): what runs strategies, knowing no strategy and no venue; a program gives it
  both. Separate libraries, so that a live program never links the simulation, nor a backtest
  the venues.
  - `robot/Robot.h`: the market data the robot's strategies take, quotes, trades, bars, order
    book updates, funding rates and liquidations (`on_liquidation()`), written once as `RobotTypes` (a `TypeList`, from
    `tools/TypePack.h`), of which every template of them is made with `RobotTypes::apply`:
    `Node`, `RobotStrategy`, `Venue` here, and those of `robot/live/RobotVenue.h`,
    `robot/backtest/BacktestTypes.h` and a program's venues.
  - `robot/strategy/`: the `StrategyRegistry` that offers strategies by name. A strategy is a
    `StrategyFactory`: its name, the parameters of its own (`StrategyParam`: a value, a true
    or false, or an instrument that falls back to the program's), `needs()`, which checks
    their values and says what running it takes (`StrategyNeeds`: its instruments, its risk
    limits, whether it wants the venue's bars), and `make()`. What a strategy trades, how
    much, and the limits it is held to are its own to say: nothing here assumes one instrument
    or one size.
  - `robot/setup/`: the strategy and its parameters come from a JSON file, never the command
    line: `--config FILE` names it, `StrategyFile.h` reads it (`{"strategy": ..., "params":
    {...}}`, values kept as text in `StrategyValues`, numbers as written) into
    `StrategyOptions`, the same file live and for a backtest. `Setup.h`: `plan_of()` makes the
    `TradingPlan` (the strategy, its resolved parameters, and its needs), `set_up()` attaches a
    `Venue` to a `Node` for the plan's instruments and adds the strategy. Both runners go
    through these, so what should be the same live and in a backtest goes there.
    `RobotAddon.h`: what a program adds to the node besides the venue and the strategy, made
    by its `RobotAddonFactory` once the node is set up, told what the run is (`RobotRun`: the
    plan, the venue, the environment, the start), and destroyed before the node.
  - `robot/live/` (`robot_live`): options (`--reserve COIN=AMOUNT` for the coins of the account
    that are not the strategy's, which it would otherwise hold as its position and close), API key, shutdown, on a `LiveNode` through a
    `live::Venue` the program gives (`RobotVenue`: its name and default instrument), and the
    program's addon, if it gives one (`--tsdb HOST[:PORT]`, `--tsdb-prefix`, `--tsdb-no-market`
    are the options of the program's time-series database addon).
  - `robot/tsdb/` (`robot_tsdb`): `tsdb_addon()`, the addon that writes to a time-series
    database, of the `TsdbBackend` the program gives, through a libtsdb `TsdbSink` at home on the node's loop: its `TsdbWriter`, on the node's thread,
    makes the tables and writes the market the strategies take (from the bus, after them; not
    with `TsdbWriterConfig::market` off, for robots sharing a server with a collector that records
    it once), each order after every event, each fill, and each position when it moves and every
    `positions_every`, valued at its closing price. On stopping, the positions once more, and
    the sink closed.
  - `robot/backtest/` (`robot_backtest`): `run_plan()` over any data sources on a `SimVenue`,
    which the tests use, `report()` for the summary, with libsim's statistics of it,
    `write_results()` for `--out DIR`, and `run_backtest()`, which reads
    Parquet files of one instrument's trades (`--trades`), order books (`--books`), funding
    rates (`--funding`) and liquidations (`--liquidations`, given to the strategies, moving no
    market), quotes (`--quotes`, without books), or, with `--data DIR` (and
    `--from`/`--to` days), a collector's directory: each kind's files read as one through
    `ChainedReader`, at libstore's own columns, the instrument the directory's, from its saved
    instruments if there are any. The program says what is its to know in
    `BacktestInputs`: its default instrument, how its files are laid out, and the venues whose
    saved instrument lists it can read (`BacktestVenue`). The instrument is the venue's own,
    from a saved instruments response (`--instruments`), or else made of the options.

  Its tests bring strategies of their own (`tests/support/test_strategies.h`).
- **scoof** (`scoof`, programs `scoof_robot` and `scoof_backtest`, namespace
  `scoof::strategies`): the robot this repository ships, on librobot. `scoof/strategy/` holds
  its strategies, each with its factory: `EmaCross` (bars) and `AbsorptionFollow` (trades and
  the quotes of the book's top, through `indicator::Absorption`; in and out with market
  orders; optionally following a level only where liquidations of the side it absorbed came, or
  none did, its "liquidations" parameter), both on `PositionHolder`,
  the base of a strategy that holds one size of one instrument, long, short or none (of a
  pair, long or none: a short asked for is held flat, and a long a fee in the base currency
  shrank is not bought up again); and
  `BuiltinStrategies.cpp`, the registry the programs offer: a new strategy is written there
  and added there, and nowhere else. `scoof/config/` has a strategy file of each, which a
  test keeps runnable. The
  programs are all that know the venues: `app/main.cpp` links `live_binance`, `live_bybit` and `live_okx` and
  gives each its name and default instrument, `--log FILE` for the report in a file, each
  line stamped, and `--tsdb` the time-series database addon, of QuestDB (`tsdb_questdb`), its credentials from `SCOOF_TSDB_TOKEN`
  or `SCOOF_TSDB_USER` and `SCOOF_TSDB_PASSWORD`; `app/backtest_main.cpp` links the adapters, reads
  saved instrument lists with the venues' `InstrumentLoader::read_saved()`, and knows the
  layout of the recordings in `data/`.
- **cli** (in `apps/common/`: `cli`, namespace `scoof::cli`, on libtools alone): what the
  programs under `apps/` share of being command line programs, so that they read their options
  and write their logs alike. `ArgScanner` walks a command line: options, the value an option
  takes from the argument after it (missing when that is another option, so that `--out
  --help` is no directory "--help"), operands, and `--`, after which all are operands.
  `OptionValues.h` reads the values (`non_empty()`, `whole()` within a range, `day()`,
  `list()` of comma separated parts, `add_once()` for an option given again), each error an
  `OptionError` (`OptionErrc`) naming the option: every program's parser fails with it, and its
  own error type is of what it does once running; what a run says goes through liboutput's
  `Reporter`. `Venue` names the venues the
  collector and the downloader can be told, each with its `default_instrument()`;
  `Environment.h` reads the environment through an `EnvLookup` a test can give. A program's
  options take --help over anything else they find amiss once read.
- **collector** (in `apps/collector/`: `collector`, `collector_redis`, `collector_tsdb`, program `scoof_collector`, namespace `scoof::collector`): records a
  venue's public market data, live, to Parquet files libstore reads back. `MarketCollector`
  owns libstore's `AsyncRecorder` of trades, quotes, books, funding rates and liquidations: `add()` an
  instrument's data before `start()`, each to files of its own under `<out>/<instrument id>/`,
  named `<symbol>_<trades|quotes|orderbook|funding|liquidations>_<period>.parquet`, at the instrument's
  scales, each saying in its metadata what instrument it is of; `record()` on the feed's loop; what was not added is counted, not written.
  `Recording.h`: `recording_callbacks<LoadError>()` makes a venue's `MarketFeedCallbacks` that
  record, and log outages; `run_recording()` runs any `RecordableFeed` (Bybit's and OKX's
  `MarketFeed`) into it: once the feed is ready, adds each instrument's data (funding of
  perpetuals only, liquidations of contracts only), starts the collector, subscribes, says the counts every `--stats`, and on
  SIGINT/SIGTERM or `--seconds` writes and closes every file, saying it all to liboutput's
  `Reporter`. `InstrumentPages` keeps the venue's
  instruments responses as the feed fetched them (through the `RestFetch` it wraps), and
  `run_recording()`'s `SaveInstruments` writes them beside each instrument's files as
  `instruments_<YYYYMMDD_HHMM>_<n>.json` (`save_instruments()`, each page through a `.part`,
  named once all are, so that a list under its name is whole), each run's list kept, so that a backtest of the
  recording reads the instrument as the venue listed it when its first period was recorded. `collector/redis/` (`collector_redis`, so that the collector alone builds no
  Boost.Redis): `CollectorPublisher` writes how the recording goes to Redis for a dashboard
  (`--redis HOST[:PORT]`, `--redis-prefix`), every `CollectorPublisherConfig::every`: a
  heartbeat hash that expires, with the counters (`CollectorCounters`, also a stream), and
  each instrument's and kind's `DataFreshness`, each written by its own `add_fields()`, from what `MarketCollector::each_seen()` says
  it was given (`DataSeen`); no market data, and it never waits, sending through libconnect's
  `RedisPublishQueue`. `recording_callbacks()` hand each item to a `MarketTap` too, if given,
  after the collector: `collector/tsdb/` (`collector_tsdb`) has `TsdbTap`, which writes them
  to a time-series database through a libtsdb `TsdbSink` (`--tsdb HOST[:PORT]`, `--tsdb-prefix`), the
  tables of the data recorded, named as the robot's. `CollectorOptions.h` parses the
  command line. `app/main.cpp` is all that knows the venues, and the database, QuestDB: Bybit's feed loads only the
  categories of the instruments asked for.
- **downloader** (in `apps/downloader/`: `downloader`, program `scoof_downloader`, namespace
  `scoof::downloader`): a venue's bars of the past, fetched over its REST API through the feeds'
  `request_bars()` and written to Parquet, a file for each UTC day of each instrument's bars, as
  libstore's `recording/BarHistoryLayout.h` names them, beside a recording of the instrument.
  `DownloaderOptions.h` parses the command line. `plan_download()` makes the `DownloadPlan`: the
  instruments asked for, which the program checks are its venue's, and the `DayDownload`s left: only days already over, and not those with their file, so that running
  it again goes on from where it stopped. `write_bars_file()` writes a day through a `.part`,
  renamed once complete, the instrument as the venue listed it and the bar type in its metadata (libstore's `bar_options()`), every bar of that type; its rows' ts_local is when they were fetched, so says nothing of their
  delay; no bars make a file of no rows, so that the day is not fetched again.
  `run_download()` (`Download.h`) fetches a plan from any `BarHistoryFeed`, a day at a time, as a
  feed gives its history only once it has all of it, trying again as `DownloadConfig` says,
  stopping once `give_up_after` days in a row have failed, passing over what the venue does not
  have, and saying what `bars_in_a_day()` finds short; it comes to a `DownloadResult`.
  `paced_fetch()` keeps a `RestFetch`'s requests apart, as a feed pages by itself. `app/main.cpp`
  is all that knows the venues. libstore's `BarReader` reads them back (`find_bar_history()`
  finds their days), and the visualizer shows them, but a backtest still refuses a strategy
  that asks for the venue's bars. A `network` test
  sees that two days' bars meet at their end on each venue, which offline tests only assume.
- **visualizer** (in `apps/visualizer/`: `visualizer`, program `scoof_visualizer`, namespace
  `scoof::visualizer`, with `SCOOF_BUILD_UI`): the downloader's bars as candles in a window of
  libui's, `scoof_visualizer --data DIR` listing every instrument's under it to choose from.
  It reads files only, so knows no venue: an instrument is its id. By folder:
  - `options/`: `VisualizerOptions.h` parses the command line, into `ViewerSettings`
    (`--data`, `--from`/`--to`) and `--instrument` with `--bars` to show one at once (`--bars`
    alone is a conflict); `LayoutFile.h`'s `default_layout_file()`, where the layout of the
    windows is kept between runs (`scoof/visualizer.ini` of the user's configuration
    directory) unless `--layout` names another, its directory made by the program.
  - `load/`: `BackgroundLoad<T>`, any load on a thread of its own, stopped and joined when
    destroyed, what it came to given once by `take()`, its `LoadProgress` counted as it goes
    and `notify` called every `LoadProgress::EVERY` and once done, which the viewer gives
    `ui::wake`: of bars now, of ticks and books as they are shown.
  - `bars/`: `load_candles()` (`BarCandles.h`) reads a `BarRequest`'s days through
    `find_bar_history()` and a chained `BarReader` into `LoadedCandles`, each bar a candle
    opening its interval before its ts_venue (`candle_of()`, prices as doubles by `to_double()`,
    for the chart only), counting the bars that are no candle after those before.
  - `view/`: `ChartSession`, one request's chart, or why there is none, its load taken by
    `update()` each frame, whether it is drawn or not; `Viewer`, a frame: the status bar, the
    dockspace, the "Instruments" panel (libstore's `find_available_bars()`, `listed()` as the
    filter passes the row of instrument and bars, rescanned on asking) docked along the left
    the first time (libui's `dock_side_by_side()`), and the chart of the bars chosen in it,
    which replace those before, a window of one id whatever it shows (`Viewer::CHART_ID`).

  Its tests draw the viewer headless, through `ui_test_support`, over days written as the
  downloader writes them, a row clicked as a user would.
- **inspector** (in `apps/inspector/`: `inspector`, program `scoof_inspector`, namespace
  `scoof::inspector`): what Parquet files hold, from their footers alone (libstore's
  `read_file_summary()`), none of their rows read, knowing no venue. A file (`inspect_file()`,
  `file_report()`) in full: rows, size, what wrote it, the instrument of its metadata key by
  key and whether the model takes it, of bars their type, its columns with their types and the times they span,
  and its other metadata (`--columns` what each costs, `--raw` Arrow's schema too). A
  directory: each one under it holding Parquet files (`parquet_directories()`), its files a
  line each in the order of their periods (`inspect_directory()`, `directory_report()`), and
  the `Finding`s of what does not hold together: a file unreadable, an instrument or a bar type
  refused (those exit 1), a `.part` left, files of no instrument, a file of another instrument
  than its directory's, bars not of their file's instrument or not those its name says, and each file whose instrument's keys differ from the one before, saying
  which. `InspectorOptions.h` parses the command line.
- **csv** (in `apps/csv/`: `csv`, program `scoof_csv`, namespace `scoof::csv`): the rows of
  Parquet files as CSV on the standard output, as they are stored, through libstore's
  `dump_csv()`, knowing no venue and no record. `CsvToolOptions.h` parses the command line
  (`--head N`, `--columns LIST`, `--no-header`, `--epoch`, then the files, read as one).
- **libstore** (`store`, optional): `reader/`'s `TradeReader`, `QuoteReader`, `BookReader`,
  `FundingReader`, `LiquidationReader` and `BarReader` read Parquet files into model ticks,
  order book updates, funding rates, liquidations and bars, with the columns described by
  `TradeColumns`, `QuoteColumns`, `BookColumns`, `FundingColumns`, `LiquidationColumns` and
  `BarColumns`. `BarReader` is given the `BarType` its bars refer to, the caller's, and takes
  the precisions it is not given from the scales of the file's DECIMAL columns. A book file has a level a row; `BookReader` gives the rows
  of one update together as `OrderBookDeltas`. `writer/ParquetWriter<T>` writes any type with
  a model `Schema`, a column a field: text, TIMESTAMP in milliseconds (UTC), INT64 whole
  numbers, and `DECIMAL(18)` at one scale a column, the finest of the first row group's unless
  `ParquetWriterOptions::scales` gives it (`instrument_scales<T>()` gives them from the
  instrument); a finer value later fails, never rounded; `ParquetWriterOptions::metadata` is
  the footer's key-value metadata, what holds of every row (`instrument_options<T>()`: an
  instrument's scales and its metadata both). Each is encoded as suits it (see
  `details/ParquetSink.h`): text by a dictionary, so that the instrument in every row costs
  next to nothing; times and whole numbers by their differences; decimals as INT64 split by
  byte; zstd over all. `scoof_inspector --columns` says what each column of a file costs. `RotatingWriter<T>` and
  `RotatingBookWriter` write a recording to a file each period of ts_local (`PeriodFiles`,
  as `RotationOptions` says, named like `data/`'s), each a `.part` until its footer is written,
  each file of books begun with a snapshot of the book kept, so that it replays alone.
  `AsyncRecorder<Ts...>` owns such writers (`RecordWriter<T>`) and writes from a thread of its
  own, so that a feed's loop never waits for Parquet: `record()` queues, dropping and counting
  when full; errors are kept for `take_errors()`; files of periods ended are closed once quiet. The trade,
  quote and funding columns default to their schemas' names (`columns/SchemaColumns.h`,
  checked by `field_name<T>()` when they compile), so what the writer writes reads back given
  only the precisions; files of other layouts, such as the recordings in `data/`, name their
  columns. Arrow is private to it (`details/ParquetRows`, and the `.cpp` of
  `details/ParquetSink`, which the writer's template hands its values to).
  `recording/` is the collector's layout, shared by what writes it and what reads it, and
  `BarHistoryLayout.h`, the downloader's, for what will read that
  (`RecordingLayout.h`: `<root>/<instrument id>/<symbol>_<kind>_<period>.parquet` and
  `instruments_<saved>_<n>.json`; `PeriodName.h`, the period files' names, which `PeriodFiles`
  gives), and `find_recording()`, a directory's files of each `RecordedData` in period order,
  within a `RecordingRange`, and the saved list the replay starts under. `reader/ChainedReader` reads a list of files as one, a file open at a time, passing each
  reader's `open()` what it takes besides its columns (a `BarReader`'s `BarType`, by
  `std::reference_wrapper`). `recording/BarHistoryFiles.h`'s `find_bar_history()` finds the
  downloader's files of one instrument's bars, a day each, in order, within a `RecordingRange`. `recording/AvailableBars.h`'s
  `find_available_bars()` lists every instrument's bars under a root by the files' names: of
  each, its specification and how many days, from which to which. `metadata/`: a file's
  key-value metadata, `read_file_metadata()` of its footer alone, and of it the instrument the
  file is of (`InstrumentMetadata.h`: a key each under `scoof.instrument.`, as any reader of
  Parquet shows them, decimals as their text at their precision; `instrument_metadata()`,
  and `instrument_from_metadata()` / `read_instrument()`, made back through the model's checks,
  nothing of a file written before), which the collector's and the downloader's files hold;
  of a file of bars, its `BarType` too (`BarTypeMetadata.h`: `scoof.bars.type`, written by
  `writer/BarOptions.h`'s `bar_options()`, read by `read_bar_type()`; `BarReader::open()`
  refuses a file whose bar type is not the caller's, one of no rows too);
  and `read_file_summary()` (`FileSummary.h`), of the footer too: its rows, row groups, and
  each column's type, scale, bytes, encodings, nulls and, of a TIMESTAMP column, the least and
  greatest of its row groups' statistics (`ColumnTimes`), with the key-value metadata.
  `csv/CsvDump.h`'s `dump_csv()` writes the rows of files, one after the other, to a stream
  as CSV (`CsvDumpOptions`: the columns, a head, the header, `CsvTimes` as ISO or epoch
  milliseconds), a row group at a time: text quoted only where it must be, decimals their
  exact digits (`details/ArrowDecimal.h`'s `plain_decimal()`, which the readers share), every
  file of the first's columns and types, else `StoreErrc::columns_differ`.
  `sim::ReaderSource` turns a reader into a backtest `DataSource`, and `sim::BookQuoteSource`
  a reader of books into one that also gives a `QuoteTick` each time the top of the book
  changes, so libsim doesn't depend on Arrow.

- **libui** (`ui`, namespace `scoof::ui`, with `SCOOF_BUILD_UI`): the viewer's primitives over
  Dear ImGui and ImPlot, both linked privately, with GLFW and OpenGL: its headers are of its own
  types (`geometry/` `Size`, `Rect`; `style/Colour`; `input/Key`; `layout/` `DockId`, `Side`),
  so that a program draws with libui alone, and cannot reach ImGui. It knows nothing of the
  model, its charts taking plain columns of numbers, a program turning its data into them.
  - `app/`: `UiContext` (ImGui's and ImPlot's contexts, current while it lives, one at a time;
    `ContextOptions`: the settings file, none by default, and docking), and `Window`, GLFW's
    with an OpenGL 3.3 context, one open at a time, whose `run()` calls a frame function
    between `NewFrame()` and `Render()` until it is closed, only after something changes, as
    `FramePacer` says (input or a resize, seen by callbacks set before ImGui's backend, which
    chains to them; a few frames to settle after each; one after
    `WindowOptions::idle_frame_after` without), a frame showing what moves by itself asking
    for the next with `request_frame()`, another thread waking it with `wake()` (`Wake.h`:
    `glfwPostEmptyEvent()`, under a lock the window takes as it closes, so that a wake after is
    nothing); it rescales its style to the display's content scale as it moves to another.
    GLFW and GL stay in its source and `details/`, the few GL functions it calls looked up
    through GLFW (`GlFunctions`).
  - `layout/`: `dockspace()` over the main viewport, `dock_side_by_side()` (`SideDock.h`: two
    windows docked side by side, only while nothing has been laid out, so that a saved layout
    is kept), and `status_bar()` (`begin_status_bar()` / `end_status_bar()`) along its bottom,
    drawn before it.
  - `widget/`: what a program draws in a frame, `Panel` (a window while it lives, "###" giving
    it an id of its own), `text()` and its kin, `small_button()`, `selectable()`, `tooltip()`,
    `IdScope`, `TextFilter` (`set()` as if typed), `Table` (`TableColumn`).
  - `plot/time/`: what every chart over time shares, `TimeAxis` (the range shown, which ImPlot
    pans and zooms through a link, and `seconds_per_pixel()` of the plot's width in the frame
    before) and `time_ticks()` (`TimeTicks.h`: steps of minutes to years, "21:30", "Nov 8",
    "Nov", "2027", as ImPlot's own time ticks cannot be told a format). Charts of trades and
    of books will be beside the candles', on the same axis.
  - `plot/candle/`: `Candle`s, in seconds since the epoch, UTC, as ImPlot's time axis takes
    them, kept as `CandleColumns` of one span (only candles that could be: in order, not
    overlapping, their high and low bounding them; `extremes()` of a range); `CandleLevels`,
    the same merged into each of `level_spans()` (the `SPANS` of minutes to four weeks that
    are whole multiples of theirs), at multiples of their span since the epoch, of weeks from
    a Monday, made once, so that a chart picks the level of its scale each frame and draws no
    more candles than it has room for; and `CandleChart` (`CandleChartStyle`): candles on a
    `TimeAxis`, the volumes on a second y axis of the same plot, prices following what is
    shown (`details/CandleLimits.h`), fitted to all by a double click or its style's
    `fit_key` (F) while its window is hovered or focused, the candle under the mouse in a
    tooltip.
  - `ui_test_support` gives tests of it and of the programs on it `support/HeadlessUi.h`:
    frames drawn by ImGui's null backends, for a display of any size, with no window, input
    given and windows looked at in libui's types, ImGui in its source alone. libui's own
    tests, which test it against ImGui and ImPlot, link them themselves.

Conventions visible across the code:

- Namespace `scoof`, with `scoof::<venue>`, `scoof::adapter::<venue>`, `scoof::live::<venue>`, `scoof::ws`, etc.
- Errors are returned as `std::expected`; exceptions only for a few low-level invariant failures.
  The error is a type of its own, an enum or a struct of an `errc` and a `detail` for people
  (`VenueError`, `StoreError`), never a bare `std::string`.
- Records carry two times: `ts_venue`, when it happened by the venue's clock, and `ts_local`, when
  it was made here, of types of their own (`VenueTime`, `LocalTime`, in `model/domain/Timestamp.h`):
  they do not compare, subtract or become each other, nor milliseconds, without `since_epoch()`,
  so a crossing shows. The engine's `Clock` gives `LocalTime`. Neither is ever filled in with the
  other: what the venue gave no time for (`OrderSubmitted`, `OrderAccepted`, `OrderRejected`,
  `PositionSnapshot`) has an empty `ts_venue`. A simulated venue's clock is the backtest's. A file
  with no local time column reads as `ts_local` = `ts_venue`. A difference of the two holds any skew.
  libstore's readers also take the old column names, `ts_event` and `ts_init`, of files written
  before the rename.
- Every library's headers are under a folder of its own name in its `lib/`, the include root,
  so an include says which library it is of: `"engine/data/DataEngine.h"`,
  `"model/order/Order.h"`, `"tools/str/CString.h"`, `"adapter/bybit/protocol/msg/Kline.h"`,
  `"adapter/bybit/feed/MarketFeed.h"`, `"connect/ws/WSClient.h"`, `"robot/setup/Setup.h"`,
  `"scoof/strategy/EmaCross.h"`; and
  `live/`, `sim/`, `store/`, `output/` likewise. A source includes its own header that
  way too. Namespaces are not the prefixes: a venue's protocol is `scoof::bybit`, its adapter
  `scoof::adapter::bybit`.
- Under that, sources are grouped in folders by what they are about:
  - model: `tick/`, `bar/`, `book/`, `order/` (its events in `order/event/`), `position/`,
    `funding/`, `liquidation/`, `instrument/`, `domain/`, `account/`, `schema/`.
  - connect: `io/`, `https/` (`message/`, `error/`), `ilp/` (`error/`), `ws/` (`error/`), `redis/` (`message/`, `error/`, `stream/`, `publish/`), `tls/`.
  - adapter: `common/` (`stream/`, `feed/`, `history/`, `instrument/`, `execution/`, `rest/`,
    `protocol/`), and per venue `protocol/` (`enums/`, `msg/`, `parser/`, `trade/`, the order
    requests), `feed/`, `instrument/`, `execution/`, `rest/`.
  - live: `node/`, `venue/`, `execution/`, `data/`, then the venues.
  - output: `writer/`, `sink/`, `report/`. store: `columns/`, `writer/`, `reader/`, `recording/`. tsdb: `table/`, `row/`, `book/`, `backend/`, `error/`, `sink/`, and `questdb/` of its backend. sim: see libsim above.
- Tests mirror the folders of what they test (`tests/feed/market_feed_test.cpp` for
  `lib/.../feed/MarketFeed.h`), with the helpers they share in `tests/support/`, included as
  `"support/<helper>.h"`. libadapter's are shared with liblive's tests through
  `adapter_test_support`, libconnect's through `connect_test_support`.
- One type a header, named after it, small ones too (`NodeStage.h`, `RateLimit.h`); a header
  that needs several includes them. Types nested in a class stay with it, and so does a
  specialization made for a type (its `DataTraits`, `std::hash` or `std::formatter`). Functions
  and aliases over several types keep a header of their own (`TradeRequests.h`, `DataCommands.h`).
- Tables keyed by names, ids or topics are `CStringMap` (`libtools/lib/tools/str/CStringMap.h`): looked up
  by `std::string_view` without building a key.
- `details/` directories are private to their library and filtered out of its exported header
  set (libconnect and libengine export theirs). `libadapter/lib/adapter/common/details/` is the exception: venue headers use it.
- A venue's library is one `add_venue_library()` call (`cmake/VenueLibrary.cmake`) in a
  `CMakeLists.txt` in the venue's own source directory (`libadapter/lib/adapter/<venue>/`,
  `liblive/lib/live/<venue>/`), and its tests and examples have one in theirs
  (`tests/<venue>/`, `examples/<venue>/`): a new venue adds directories and the
  `add_subdirectory()` lines that reach them.
- Headers are exported through `FILE_SET HEADERS` globbed with `CONFIGURE_DEPENDS`, but `.cpp`
  files are listed explicitly in each `CMakeLists.txt`. Tests are added with
  `add_test_executable(target path LIBS ... [LABEL network] [TIMEOUT s])`, benchmarks with
  `add_bench_executable`.
- Comments are full prose sentences explaining why; match that in CMake and C++ alike.
- Files are UTF-8 with LF line endings (`.editorconfig`, `.gitattributes`).

## Coding rules

- Every function whose result says whether it worked, or is all it does, is `[[nodiscard]]`:
  whatever returns a `std::expected`, a `std::optional`, a `bool` of success, or a value it
  computes without side effects. A `std::expected` or a `std::optional` is never dropped:
  what it says is acted on or passed on, checked by a test (`ASSERT_TRUE`), or, where it
  cannot fail by construction, `assert`ed (`[[maybe_unused]]`, for the builds without
  asserts). Only a clean-up with no one left to tell drops it, as below: a close in a
  destructor, or in giving up a file already failed, and the end of a subscription whose
  client may be gone with it. Another result of a `[[nodiscard]]` function, a `bool`
  or a count, dropped on purpose is dropped visibly, as
  `static_cast<void>(call()); // why it may be`, never `(void)`. A function that is not
  `[[nodiscard]]`, of this repository or of another library (`std::filesystem::remove()`,
  Asio's, GLFW's, ImGui's), is called bare, without the cast: there is nothing for it to
  silence, and the compiler says when that changes.
- A `std::expected` or a `std::optional` turned into another in one step goes through its own
  `transform()` (the value), `transform_error()` (the error, as one of this layer's type),
  `and_then()` (a step that may fail in turn, of the same error) or `or_else()` / `value_or()`
  (what stands in for it): `return parse(text).transform(to_price);`, not a test and a return of
  its error. What is made of several results, or must leave the function or the loop on the
  way (a `continue`, a count, a report), tests each and returns early, as nesting lambdas to
  carry the results before would hide what it is made of; there is no portable `?` to shorten it.
- Library code calls the `std::filesystem` functions that take a `std::error_code`, never those
  that throw: an error is a `std::expected` (see the conventions above), and an exception from
  deep in a reader is a crash, not something to tell. Tests may use the throwing ones.
- A file that something else finds by its name is written whole before it has the name: as
  `<name>.part`, renamed once complete, removed if it fails, so that a crash or a full disk
  midway never leaves a part of one under its name. The collector's Parquet files, the
  downloader's days and the saved lists of instruments are all written so.
- Every fix of a bug comes with a test that fails without it.
- Every class says which thread it is used on, in its comment: of one thread, the loop's, or of
  any, and which of its methods are of which, as `MarketCollector` and `AsyncRecorder` do. It is
  what a reader cannot tell from the code, and what decides whether a callback may touch it.
- The programs under `apps/` read their command line through `cli` (`ArgScanner`,
  `OptionValues.h`), --help given whatever else is amiss, and exit 0 once done, 1 for what
  failed as they ran, 2 for options they cannot take. A new program does as they do.
