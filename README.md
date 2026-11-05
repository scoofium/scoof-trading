# Scoof trading infrastructure

## Downloading bars

`scoof_downloader` fetches a venue's bars of the past over its public REST API, with no API key,
and writes them to Parquet, a file for each UTC day of each instrument's bars:

```sh
scoof_downloader --venue bybit --instrument BTCUSDT-LINEAR.BYBIT --bars 1-MINUTE-LAST,1-HOUR-LAST                  --from 2026-09-01 --to 2026-09-30 --out history
```

```text
history/BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20260901_00.parquet
```

- Venues are `bybit` and `okx`, and bars are those of a span of time and the last price, in the
  sizes the venue has. `--help` lists every option.
- A day with its file is not fetched again, so running the same command again goes on from where
  it stopped, and picks up new days. A day not over yet is never fetched.
- A file under its final name is always complete. A day with fewer bars than it should have, or
  none, is written and said on the standard error; delete its file to fetch it again.
- It exits 0 once every day asked for has its file, 1 if any has not, and 2 for options it cannot
  take.
- OKX is slower than Bybit, as it gives only 100 older bars a request: a day of minutes takes
  seconds there. `--pace` sets the least time between requests, 150 ms by default.

Nothing reads these files back yet: a backtest cannot replay them.
