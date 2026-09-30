# Measured costs

One line per workflow or agent run, so later plans can be priced from real numbers.

| Date | Run | Model | Agents | Tokens | Notes |
| --- | --- | --- | --- | --- | --- |
| 2026-09-30 | Phase 0 (main loop) | Sonnet | 0 | not measured | `test_hex` passes (7724 checks). `mwcc_check.py` fails: network policy denies `files.decomp.dev` (403), so the compiler can't be downloaded. Phase 1 runs `ab-core` with `{mwcc: false}`; compile checks are native only. |
