#!/usr/bin/env python3
"""Downloads recorded market data from CryptoHFTData into data/.

The provider keeps one Parquet file per exchange, symbol, kind of data and hour (UTC). This
fetches the hours asked for and names them as the backtest and the libstore examples expect:

    data/SOLUSDT_trades_20261007_00.parquet
    data/SOLUSDT_orderbook_20261007_00.parquet
    data/SOLUSDT_ticker_20261007_00.parquet

    scripts/chd_download.py --symbols SOLUSDT --start 2026-10-07 --end 2026-10-08
    scripts/chd_download.py --kinds trades orderbook --start 2026-10-07T00 --end 2026-10-07T05
    scripts/chd_download.py --exchanges
    scripts/chd_download.py --list --exchange okx_futures

It needs nothing but Python's standard library. Without an API key the provider allows 60
requests a minute, which this keeps to; a key lifts that, and is read from the environment
(CRYPTOHFTDATA_API_KEY), never from the command line, where it would stay in the shell's history.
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
    parser.add_argument("--force", action="store_true", help="download again what is there already")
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

    wanted = []
    present = 0
    for symbol in args.symbols:
        for kind in args.kinds:
            for hour in hours:
                remote = f"{args.exchange}/{hour:%Y-%m-%d}/{hour:%H}/{symbol}_{kind}.parquet"
                target = args.dest / f"{symbol}_{kind}_{hour:%Y%m%d_%H}.parquet"
                if target.exists() and not args.force:
                    present += 1
                else:
                    wanted.append((remote, target))

    print(f"{len(wanted)} files to download to {args.dest}, {present} there already")
    if args.dry_run:
        for remote, target in wanted:
            print(f"  {remote} -> {target.name}")
        return 0
    if not wanted:
        return 0
    if not key and len(wanted) > 60:
        print(f"no {KEY_VARIABLE}: 60 requests a minute, so about {len(wanted) * UNKEYED_SPACING / 60:.0f} min")
    args.dest.mkdir(parents=True, exist_ok=True)

    counts = {"ok": 0, "missing": 0, "failed": 0}
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        outcomes = pool.map(lambda item: provider.fetch(*item), wanted)
        for done, ((remote, target), outcome) in enumerate(zip(wanted, outcomes), 1):
            if outcome == "ok":
                counts["ok"] += 1
                print(f"[{done}/{len(wanted)}] {target.name} ({target.stat().st_size / 1e6:.1f} MB)")
            elif outcome == "missing":
                # An hour the provider did not record, or one not published yet.
                counts["missing"] += 1
                print(f"[{done}/{len(wanted)}] {remote}: the provider has no such file")
            else:
                counts["failed"] += 1
                print(f"[{done}/{len(wanted)}] {remote}: {outcome}", file=sys.stderr)

    print(f"{counts['ok']} downloaded, {counts['missing']} not at the provider, {counts['failed']} failed")
    return 1 if counts["failed"] else 0


if __name__ == "__main__":
    sys.exit(main())
