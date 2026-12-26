# API++

A third-party API for N++ focused on highscore leaderboards, built from the
official server's data. Work in progress. So far:

- **A Steam client** (`src/steam`): logon with a refresh token or a password,
  app ownership tickets, and the session auth tickets N++'s server checks,
  without the Steam client (docs/steam.md).
- **N++'s own request code** (`npp/`, synced from the N++ source
  reconstruction, unchanged), set up outside the game (`src/gameside`): its
  svars, a stand-in for the Steamworks calls it makes, and a driver that
  sends one request at a time and waits for the game's callback.
- **The protocol reference** (docs/protocol.md): every request, its answer
  and the server's quirks, checked against the code and the live server.

Planned: a MySQL database seeded from the official server and kept up to
date by a gentle scraper, scores recomputed from replays with ngine (an
external binary), a configurable HTTP API, a TOML config.

## Building (Linux)

Needs CMake 3.16, a C++17 compiler, OpenSSL 3, zlib and the libcurl
runtime (`libcurl.so.4`; its headers come with `npp/`).

```sh
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
```

## Testing tools

Credentials are read from the environment and never printed:
`STEAM_TOKEN_<steamid>` (a refresh token), and for `steam login`
`STEAM_USERNAME_<steamid>` / `STEAM_PASSWORD_<steamid>`. Files written with
tokens, tickets or answers are 0600.

| Command | Does |
|---|---|
| `apipp steam logon --steam-id ID` | logs on with the refresh token, reports the session |
| `apipp steam login --steam-id ID --token-out FILE` | gets a new refresh token with the password (asks for a Steam Guard code on stdin if needed) |
| `apipp steam ticket --steam-id ID --out FILE [--ownership FILE]` | makes a ticket (it stops working soon after the program exits) |
| `apipp get PATH --steam-id ID --ticket FILE --var k=v ... --out FILE` | one hand-built GET |
| `apipp game REQUEST --steam-id ID [--ownership FILE]` | one request through the game's code on a live session |
| `apipp game batch FILE --steam-id ID ...` | one request per line, on one session (`sleep N` waits) |

`game` requests and their options:

| Request | Options |
|---|---|
| `login` | (API++'s own POST, as inne sends it) |
| `scores` | `--id N --type 0/1/2 --query Q` |
| `replay` | `--replay-id N --type 0/1/2` |
| `replay-by-player` | `--id N --player U --type T` |
| `levels` | `--source S --mode M --page P [--type 1] [--player U]` |
| `search` | `--text T --mode M --page P [--type 1]` |
| `recover` | |
| `raw` (batch lines) | `PATH [--var k=v]... [--auth valid/garbage/short/empty/none] [--no-app-id] [--app-id N] [--no-steam-id] [--steam-id-value N] [--user-id-value N] [--timeout S]` |

Every request takes `--out FILE` (the answer's bytes). `--debug-curl`
turns on the game's own request log, **which prints the ticket**: filter it.

**Requests that change data** (`submit-score`, `submit-level`,
`submit-built-in`, `flag`, `ftnpp`) are only sent to a local mock server:
`apipp game submit-score ... --server http://127.0.0.1:PORT`. Any other
server is refused, and mock runs use a placeholder account and ticket.

## Layout

| Path | Contents |
|---|---|
| `src/steam` | the Steam client (CM over WebSocket, logon, tickets, TicketKeeper) |
| `src/gameside` | the game's collaborators: svars, OpSys, Steamworks stand-in, request driver |
| `src/main.cpp` | the CLI |
| `npp/` | N++'s code, synced by the reconstruction's `tools/modules/sync_apipp.py`; do not edit here |
| `docs/` | protocol.md, steam.md |
