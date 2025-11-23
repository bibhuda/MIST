# MIST — Minimal standalone language & terminal

MIST is a tiny scripting language runtime (native C) + REPL + package skeleton helper.
This repository contains a minimal single-file interpreter `mist.c` that compiles to a native `mist` binary.

## Quick start

1. Build:
```bash
gcc -std=c99 -O2 -o mist mist.c
