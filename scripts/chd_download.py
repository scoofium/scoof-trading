#!/usr/bin/env python3
"""Downloads recorded market data from CryptoHFTData into data/.

The provider keeps one Parquet file per exchange, symbol, kind of data and hour (UTC). This
fetches the hours asked for and merges them, in time order, into one file of each symbol and
kind, named by what it holds and the days it runs from and to:

    data/SOLUSDT_trades_20260901_20260930.parquet
    data/SOLUSDT_orderbook_20260901_20260930.parquet
    data/SOLUSDT_ticker_20260901_20260930.parquet

    scripts/chd_download.py --symbols SOLUSDT --start 2026-09-01 --end 2026-09-30
    scripts/chd_download.py --kinds trades orderbook --start 2026-10-07T00 --end 2026-10-07T05
    scripts/chd_download.py --exchanges
    scripts/chd_download.py --list --exchange okx_futures

The hours wait in a .parts directory beside the files until all of a file's are there, so a run
that was interrupted goes on where it stopped; they are deleted once merged.

Merging needs pyarrow (pip install pyarrow), the rest only Python's standard library. Without
an API key the provider allows 60 requests a minute, which this keeps to; a key lifts that, and
is read from the environment (CRYPTOHFTDATA_API_KEY), never from the command line, where it
would stay in the shell's history.
"""

import argparse
import datetime as dt
import json
import os
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

API = "https://api.cryptohftdata.com/v1"
KEY_VARIABLE = "CRYPTOHFTDATA_API_KEY"
# What the provider calls its files; "ticker" is its ticks, the 24-hour statistics as they change.
KINDS = ("trades", "orderbook", "ticker")
# Seconds between requests without a key: its 60 a minute, with a little to spare.
UNKEYED_SPACING = 1.1
ATTEMPTS = 5


class NoRedirect(urllib.request.HTTPRedirectHandler):
    """Leaves a redirect to the caller.

    A download is answered with a redirect to a signed address at the storage, and the API key
    is the API's to see, not the storage's: the second request is made without it.
    """

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


class Pace:
    """Keeps the requests of every thread at least `spacing` seconds apart."""

    def __init__(self, spacing):
        self._spacing = spacing
        self._lock = threading.Lock()
        self._next = 0.0

    def wait(self):
        with self._lock:
            now = time.monotonic()
            start = max(now, self._next)
            self._next = start + self._spacing
        if start > now:
            time.sleep(start - now)

    def hold(self, seconds):
        """Nothing is asked for the next `seconds`: the provider said it had enough."""
        with self._lock:
            self._next = max(self._next, time.monotonic() + seconds)


class Provider:
    def __init__(self, key, pace):
        self._headers = {"User-Agent": "scoof-trading/chd_download"}
        if key:
            self._headers["X-API-Key"] = key
        self._pace = pace
        self._api = urllib.request.build_opener(NoRedirect)

    def _ask(self, path, query):
        """The API's answer: (status, headers, body). Asked again while it says to slow down."""
        url = f"{API}/{path}?{urllib.parse.urlencode(query)}"
        for attempt in range(ATTEMPTS):
            self._pace.wait()
            try:
                with self._api.open(urllib.request.Request(url, headers=self._headers), timeout=60) as answer:
                    return answer.status, answer.headers, answer.read()
            except urllib.error.HTTPError as error:
                if error.code == 429 or error.code >= 500:
                    wait = float(error.headers.get("Retry-After") or error.headers.get("ratelimit-reset") or 2 ** attempt)
                    self._pace.hold(wait)
                    continue
                return error.code, error.headers, error.read()
            except (urllib.error.URLError, TimeoutError):
                self._pace.hold(2 ** attempt)
        return None, None, b""

    def exchanges(self):
        """The provider's exchanges, each with the kinds of data it has, or None."""
        status, _, body = self._ask("status", {})
        if status != 200:
            return None
        return {entry["exchange"]: [kind["key"] for kind in entry.get("data_types", [])] for entry in json.loads(body).get("exchanges", [])}

    def symbols(self, exchange, kind):
        status, _, body = self._ask("symbols", {"exchange": exchange, "data_type": kind})
        if status != 200:
            return None
        return json.loads(body).get("symbols", [])

    def fetch(self, remote, target):
        """Writes the file `remote` to `target`. Says "ok", "missing", or what went wrong."""
        status, headers, body = self._ask("download", {"file": remote})
        if status == 404:
            return "missing"
        if status in (301, 302, 303, 307, 308):
            part = target.with_name(target.name + ".part")
            try:
                with urllib.request.urlopen(headers["Location"], timeout=300) as stored, open(part, "wb") as out:
                    while chunk := stored.read(1 << 20):
                        out.write(chunk)
            except (urllib.error.URLError, TimeoutError, OSError) as error:
                part.unlink(missing_ok=True)
                return f"not downloaded: {error}"
            # Only a whole file takes the name: one cut short would be skipped the next time.
            part.replace(target)
            return "ok"
        if status == 200:
            target.write_bytes(body)
            return "ok"
        if status is None:
            return "no answer from the provider"
        detail = body.decode("utf-8", "replace").strip()[:200]
        return f"HTTP {status}: {detail}"


def hour_of(text, last):
    """A UTC hour of "YYYY-MM-DD" or "YYYY-MM-DDTHH"; of a date alone, its first hour or its last."""
    try:
        if "T" in text:
            return dt.datetime.strptime(text, "%Y-%m-%dT%H")
        return dt.datetime.strptime(text, "%Y-%m-%d") + dt.timedelta(hours=23 if last else 0)
    except ValueError:
        raise argparse.ArgumentTypeError(f"{text} is neither YYYY-MM-DD nor YYYY-MM-DDTHH")


def options():
    parser = argparse.ArgumentParser(description="Downloads trades, order books and tickers from CryptoHFTData.",
                                     epilog=f"The API key, if there is one, is read from {KEY_VARIABLE}.")
    parser.add_argument("--exchange", default="binance_futures", help="the provider's name of the exchange (binance_futures)")
    parser.add_argument("--symbols", nargs="+", default=["SOLUSDT"], metavar="SYMBOL", help="the exchange's symbols (SOLUSDT)")
    parser.add_argument("--kinds", nargs="+", default=list(KINDS), choices=KINDS, help="what to download (all three)")
    parser.add_argument("--start", type=lambda text: hour_of(text, False), help="the first day or hour, UTC: 2026-10-07 or 2026-10-07T05")
    parser.add_argument("--end", type=lambda text: hour_of(text, True), help="the last day or hour, itself included (the start's day)")
    parser.add_argument("--dest", type=Path, default=Path(__file__).resolve().parent.parent / "data", help="where the files go (the repository's data/)")
    parser.add_argument("--jobs", type=int, default=4, help="downloads at once (4)")
    parser.add_argument("--force", action="store_true", help="download and merge again what is there already")
    parser.add_argument("--keep-parts", action="store_true", help="leave the hours' files in .parts once they are merged")
    parser.add_argument("--dry-run", action="store_true", help="say what would be downloaded, and download nothing")
    parser.add_argument("--list", action="store_true", help="list the exchange's symbols that have the kinds, and stop")
    parser.add_argument("--exchanges", action="store_true", help="list the provider's exchanges and what each has, and stop")
    return parser, parser.parse_args()


def main():
    parser, args = options()
    key = os.environ.get(KEY_VARIABLE, "")
    provider = Provider(key, Pace(0.0 if key else UNKEYED_SPACING))

    if args.exchanges:
        exchanges = provider.exchanges()
        if exchanges is None:
            print("could not list the provider's exchanges", file=sys.stderr)
            return 1
        for name, kinds in exchanges.items():
            print(f"{name}: {' '.join(kinds)}")
        return 0

    if args.list:
        for kind in args.kinds:
            symbols = provider.symbols(args.exchange, kind)
            if symbols is None:
                print(f"could not list the {kind} of {args.exchange}", file=sys.stderr)
                return 1
            print(f"{args.exchange} {kind}: {len(symbols)} symbols")
            if symbols:
                print(" ".join(symbols))
            else:
                # An exchange it does not know is answered like one with nothing recorded.
                print("  none: --exchanges lists the names the provider knows")
        return 0

    if args.start is None:
        parser.error("--start: which day or hour to download from")
    end = args.end if args.end is not None else args.start.replace(hour=23)
    if end < args.start:
        parser.error("--end is before --start")
    hours = [args.start + dt.timedelta(hours=n) for n in range(int((end - args.start).total_seconds() // 3600) + 1)]

    try:
        import pyarrow.parquet  # noqa: F401, asked for before an hour is downloaded for nothing
    except ImportError:
        print("merging the hours needs pyarrow: pip install pyarrow", file=sys.stderr)
        return 1

    # An hour's file is kept under the exchange's name, so that a symbol two exchanges have
    # is not merged of both.
    parts = args.dest / ".parts" / args.exchange
    stamp = "%Y%m%d" if args.start.hour == 0 and end.hour == 23 else "%Y%m%dT%H"
    files = []  # (the merged file, [(the provider's file, the hour's part)])
    wanted = []
    for symbol in args.symbols:
        for kind in args.kinds:
            merged = args.dest / f"{symbol}_{kind}_{args.start:{stamp}}_{end:{stamp}}.parquet"
            if merged.exists() and not args.force:
                print(f"{merged.name} is there already")
                continue
            of_file = [(f"{args.exchange}/{hour:%Y-%m-%d}/{hour:%H}/{symbol}_{kind}.parquet", parts / f"{symbol}_{kind}_{hour:%Y%m%d_%H}.parquet") for hour in hours]
            files.append((merged, of_file))
            wanted.extend(item for item in of_file if args.force or not item[1].exists())

    print(f"{len(files)} files to make in {args.dest}, of {len(wanted)} hours to download")
    if args.dry_run:
        for merged, of_file in files:
            print(f"  {merged.name}: {len(of_file)} hours, {sum(1 for item in of_file if item in wanted)} to download")
        return 0
    if not files:
        return 0
    if not key and len(wanted) > 60:
        print(f"no {KEY_VARIABLE}: 60 requests a minute, so about {len(wanted) * UNKEYED_SPACING / 60:.0f} min")
    parts.mkdir(parents=True, exist_ok=True)

    missing = set()
    failed = set()
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        outcomes = pool.map(lambda item: provider.fetch(*item), wanted)
        for done, ((remote, part), outcome) in enumerate(zip(wanted, outcomes), 1):
            if outcome == "ok":
                print(f"[{done}/{len(wanted)}] {part.name} ({part.stat().st_size / 1e6:.1f} MB)", flush=True)
            elif outcome == "missing":
                # An hour the provider did not record, or one not published yet.
                missing.add(part)
                print(f"[{done}/{len(wanted)}] {remote}: the provider has no such file", flush=True)
            else:
                failed.add(part)
                print(f"[{done}/{len(wanted)}] {remote}: {outcome}", file=sys.stderr, flush=True)

    code = 0
    for merged, of_file in files:
        hours_of = [part for _, part in of_file]
        if any(part in failed for part in hours_of):
            # A file with a hole nobody chose is worse than none: its hours wait for the next run.
            print(f"{merged.name}: not made, {sum(1 for part in hours_of if part in failed)} hours failed to download; run again", file=sys.stderr)
            code = 1
            continue
        there = [part for part in hours_of if part.exists()]
        if not there:
            print(f"{merged.name}: not made, the provider has none of its hours", file=sys.stderr)
            code = 1
            continue
        rows = merge(there, merged)
        gaps = len(hours_of) - len(there)
        print(f"{merged.name}: {rows} rows of {len(there)} hours{f', {gaps} hours the provider has not' if gaps else ''} ({merged.stat().st_size / 1e6:.1f} MB)", flush=True)
        if not args.keep_parts:
            for part in there:
                part.unlink()
    return code


def merge(parts, merged):
    """Writes the rows of `parts`, in their order, to the one file `merged`; says how many.

    An hour at a time, so that a month takes the memory of its largest hour. The first part's
    columns are the file's: one that names them otherwise is not made to fit, and fails.
    """
    import pyarrow.parquet as pq

    unfinished = merged.with_name(merged.name + ".part")
    rows = 0
    writer = None
    try:
        for part in parts:
            table = in_time_order(pq.read_table(part))
            if writer is None:
                writer = pq.ParquetWriter(unfinished, table.schema, compression="zstd")
            elif table.schema != writer.schema:
                # The same columns of another width, as a venue's ids outgrow 32 bits.
                table = table.select(writer.schema.names).cast(writer.schema)
            writer.write_table(table)
            rows += table.num_rows
    finally:
        if writer is not None:
            writer.close()
    # Only a whole file takes the name: one cut short would be taken for done the next time.
    unfinished.replace(merged)
    return rows


def in_time_order(table):
    """`table`, an hour, with its order book snapshots no later than the update after each.

    The provider opens an hour of order books with a snapshot of the book it stamps with the
    hour itself, which may be some milliseconds after the time the venue gave the update that
    follows it. Read in the file's order, time would then go backwards, which what replays the
    file refuses. Such a snapshot is given the time of the update after it: the book it tells
    is the one that update changes. Tables of anything else are as they were.
    """
    import pyarrow as pa
    import pyarrow.compute as pc

    if "event_type" not in table.column_names or "event_time" not in table.column_names:
        return table
    times = table["event_time"].combine_chunks()
    snapshot = pc.fill_null(pc.equal(table["event_type"], "snapshot"), False).combine_chunks()
    # Where a run of snapshot rows starts and where it ends: there are a few of them an hour.
    edges = pc.pairwise_diff(snapshot.cast(pa.int8()))
    starts = ([0] if len(snapshot) > 0 and snapshot[0].as_py() else []) + pc.indices_nonzero(pc.equal(edges, 1)).to_pylist()
    ends = pc.indices_nonzero(pc.equal(edges, -1)).to_pylist()
    pieces = []
    kept = 0
    for start, end in zip(starts, ends):  # a run that ends the table has no update after it
        after = times[end].as_py()
        if after is None or pc.max(times.slice(start, end - start)).as_py() <= after:
            continue
        pieces.append(times.slice(kept, start - kept))
        pieces.append(pa.array([after] * (end - start), type=times.type))
        kept = end
    if not pieces:
        return table
    pieces.append(times.slice(kept))
    return table.set_column(table.column_names.index("event_time"), table.schema.field("event_time"), pa.concat_arrays(pieces))


if __name__ == "__main__":
    sys.exit(main())
