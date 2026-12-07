# EDGE-OF-TIME (SIP) — SKILL SPEC v0.1

Deterministic time-indexed assertion (`A`), edge query (`Q`), and point-in-time (`V` / `AT`) engine for AI agents and automated pipelines.

## Primitives (3)
- `A` = ASSERT (ingest timestamped claim)
- `Q` = QUERY (read current edge or conflict status)
- `V` = AT/VERIFY (resolve state at exact timestamp `T` or check drift since `T`)

## Wire Syntax (1 line per command, pipe-delimited, zero prose)
- Assert: `A|<ts_unix_ns>|<src>|<key>|<val>`
- Query edge: `Q|<key>`
- Query at time: `V|<key>|<ts_unix_ns>`

## Rules
1. Order by `<ts_unix_ns>` ascending; break exact timestamp ties deterministically by `<src>`, then input sequence.
2. `V` returns the latest assertion for `<key>` with `ts <= target_ts`, or `MISS` if none exists.
3. `Q` returns the latest assertion for `<key>` and flags `CONFLICT` if competing values collide without supersession.
4. Emit explicit status tokens (`OK`, `MISS`, `CONFLICT`, `ERR`); never invent timestamps or missing history.

## Pacing & Tiers (3 / 6 / 9)
- Starter allowance: `9` free calls per session/key before metered or paid machine settlement (`HTTP 402` / `x402` or pre-approved agent budget) on hosted lanes.
