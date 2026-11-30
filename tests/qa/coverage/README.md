# Coverage (COV-1)
- `inventory.py` lists the product surface from the code (web topics/ops, daemon commands, services, cores, systems).
- A test claims items with a header line `# covers: <item or glob> ...`; package host tests count for the daemon commands they send; `extra.map` (`TEST-ID item...`) for anything else.
- `debt.txt` = items without a test, accepted on 2026-11-30. It may only shrink: COV-1 fails on a NEW uncovered item (a feature added without a test) and on a debt line that is now covered (remove it: `python3 tests/qa/coverage/inventory.py --debt > tests/qa/coverage/debt.txt`).
