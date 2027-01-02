# API++

A third-party API for N++ focused on highscore leaderboards, built from the
official server's data. Work in progress. So far:

- **A MySQL database** (docs/database.md): the official campaign (levels,
  episodes, stories and their maps, from a fixture built into the
  executable), userlevels seeded from the server's level lists, players and
  their past names, a blacklist; the leaderboards (docs/scores.md): every
  run with its replay, rescored by simulating it with ngine, each player's
  best and the ranks kept up to date, and episode and story runs unfolded
  into the level runs they hold; players and scores seeded from an
  archive (fixtures).
- **Kept up to date** (`apipp start`, docs/pipeline.md): the newest and
  older userlevel pages, every campaign and userlevel board's top 20, and
  every replay up to the highest id known, on configurable intervals; new
  replays archived and simulated as they come, new runs' replays asked
  for first and the newest userlevels' boards read more often. Every
  request to the server
  counted (the database's life, the session, the last minutes) and shown
  live at the prompt (`network`).
- **Dumps** (`apipp export`, `apipp import`, docs/dump.md): the whole
  database in one file of typed tables, independent of MySQL; an import
  adds what a database lacks and keeps what it has.
- **A Steam client** (`src/steam`): logon with a refresh token or a password,
  app ownership tickets, and the session auth tickets N++'s server checks,
  without the Steam client (docs/steam.md).
- **N++'s own request code** (`npp/`, synced from the N++ source
  reconstruction, unchanged), set up outside the game (`src/gameside`): its
  svars, a stand-in for the Steamworks calls it makes, and a driver that
  sends one request at a time and waits for the game's callback.
- **The protocol reference** (docs/protocol.md): every request, its answer
  and the server's quirks, checked against the code and the live server.
- **Web pages** (`apipp start`, docs/web.md): plain HTML and CSS in the
  game's palette colours and font, laid out like pouet.net: the latest
  highscores and userlevels, the archive's stats, links; a search of
  levels, userlevels and players with filters, sorted and paged in the
  browser; the boards' pages (a summary with the entities, the map for
  the editor and links to the previous and next board, then the
  leaderboard, paged in blocks of ranks); the runs' pages (the fields,
  the replay and an attract file for the main menu to download, the
  replay's analysis: its inputs as runs of keys); the players' pages (who,
  highscoring on the campaign by mode, mapping); the scores function (the
  campaign's runs newest first, by type, mode, tab, ranks and player,
  paged by replay id); the rankings (players by count in a range of
  ranks, gold, points, average rank or total score, on any modes, types
  and tabs, with ties or not, against the most possible or the
  community's total); the boards by the spread of their scores between
  two ranks; the maxes (boards by their ties for 0th, those a player has
  not tied); the campaign's levels, episodes and stories by mode
  and tab (each one's 0th, scores and gold, an episode's or story's
  cleanliness, a story 0th's deaths, sorted by any column); an episode or
  story run's level scores, splits and deaths; a random level, userlevel or
  player from the search box; every archived player with their vanilla
  and userlevel scores, maps, and when first and last seen, sorted by any
  of them; every userlevel with its author, favs, scores and gold, sorted
  by any column; a palette per visitor; a frame of tiles around it all;
  the game's entities as decor (a floor guard on the top bar, a zap drone
  and a deathball after the pointer inside the frame, moving as in the
  game). Every function of the top bar is there.
- **Settings from the command line** (`apipp config`, docs/config.md): any
  setting shown or changed in the file, its comments kept; at `start`'s
  prompt the live ones (intervals, log levels, most of the web pages')
  take effect at once.

Planned: the web functions, then a configurable HTTP API.

## Usage

```
apipp [--config FILE] start [--daemon]      keep the database up to date (a prompt: help, network, config, quit)
apipp [--config FILE] config [NAME [VALUE] | NAME --reset]   show the settings, or change one in the file
      [--port N] [--local] [--no-server]    and serve the web pages (docs/web.md)
apipp [--config FILE] init                  create the database and its tables
apipp [--config FILE] upgrade               an older database's schema to this version's
apipp [--config FILE] seed levels           the official campaign, from the built-in fixture
apipp [--config FILE] seed userlevels       every userlevel, from the newest lists (resumable)
apipp [--config FILE] seed players --fixture FILE   players and names from a players fixture
apipp [--config FILE] seed scores --fixture FILE    runs and replays from a scores fixture
apipp [--config FILE] blacklist --id N [--reason TEXT]   (or --id N --remove)
apipp [--config FILE] scores fetch --board B --id N [--to M] [--no-simulate]
apipp [--config FILE] scores simulate [--board B [--id N]] [--redo]
apipp [--config FILE] scores refresh [--board B [--id N]]
apipp [--config FILE] scores status
apipp [--config FILE] export FILE [--force] the whole database to a dump file
apipp [--config FILE] import FILE           a dump into the database (what it has is kept)
apipp version
apipp fixture build --levels DIR --out FILE the fixture, from the game's NPP/Levels
apipp [--config FILE] fixture players|scores --source-db NAME --out FILE
```

The config is `apipp.toml` in the working directory unless `--config` names
another: a copy of `apipp.example.toml` with the database and the Steam
account filled in (docs/config.md). `seed userlevels` takes `--mode
solo|coop|race` and `--restart` (from page 0 again); interrupted, it resumes
at the page it was on. `seed levels` takes `--fixture FILE` for another
fixture. The `scores` commands are in docs/scores.md (B: `level`, `episode`,
`story` or `userlevel`); they run ngine, `[general] ngine` in the config.
`start`, its intervals and the network report are in docs/pipeline.md;
`export` and `import` in docs/dump.md; the web pages and their options in
docs/web.md.

## Building

### Windows

Visual Studio 2022 or later (C++), and [vcpkg](https://vcpkg.io) (in
`%USERPROFILE%\vcpkg`, or `VCPKG_ROOT`). Then:

```powershell
.\build.ps1
```

which builds `build\Release\apipp.exe`: x64, every library static (OpenSSL,
zlib, libcurl with Schannel, MySQL's client, toml++, nlohmann-json;
vcpkg.json), so the one file is all there is to deploy (with ngine, a
separate program). Its process code page is UTF-8 (a manifest; Windows 10
1903 or later). The first build compiles the libraries
(about 20 minutes, MySQL's client most of it).

### Linux

CMake 3.21, a C++17 compiler, OpenSSL 3, zlib, the MySQL client library
(`libmysqlclient-dev`), toml++ (`libtomlplusplus-dev`), nlohmann-json
(`nlohmann-json3-dev`; toml++ and it are fetched when missing) and the libcurl
runtime (`libcurl.so.4`; its headers come with `npp/`).

```sh
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
```

The levels fixture (`data/levels.bin`) is built in when it is there; without
it, `seed levels` needs `--fixture FILE`.

## Testing tools

Credentials are read from the environment and never printed:
`STEAM_TOKEN_<steamid>` (a refresh token), and for `steam login`
`STEAM_USERNAME_<steamid>` / `STEAM_PASSWORD_<steamid>`. Files written with
tokens, tickets or answers are 0600.

| Command | Does |
|---|---|
| `apipp steam logon --steam-id ID` | logs on with the refresh token, reports the session |
| `apipp steam login --steam-id ID --token-out FILE` | gets a new refresh token with the password (asks for a Steam Guard code on stdin if needed); without `--steam-id`, name the variables (`--username-env`, `--password-env`) and it reports the account |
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
| `src/gameside` | the game's collaborators: svars, OpSys, Steamworks stand-in, request driver, the request counter |
| `src/main.cpp` | the CLI |
| `src/app` | the commands, the config, the log, the Steam account |
| `src/db` | MySQL: the connection, the schema, players, userlevels, the server figures |
| `src/dump` | the dump format (export, import), engine-independent |
| `src/scores` | runs: archiving, ngine, bests, ranks, unfolding |
| `src/pipeline` | `start`'s scheduler, fetcher and processor |
| `src/levels` | the level list parser, the levels fixture (and its builder) |
| `src/fixtures` | the players and scores fixtures |
| `src/util` | files, processes, the daemon, the terminal, UTF-8, the progress bar |
| `src/web` | the web server, the pages, the palettes, the figures they show |
| `web/` | the pages' stylesheet (built in) |
| `tests/` | unit tests (`apipp_tests`) |
| `data/levels.bin` | the levels fixture (docs/fixtures.md) |
| `data/players.bin`, `data/scores.bin` | the players and scores fixtures (docs/fixtures.md) |
| `npp/` | N++'s code, synced by the reconstruction's `tools/modules/sync_apipp.py`; do not edit here |
| `docs/` | protocol.md, steam.md, database.md, scores.md, pipeline.md, config.md, fixtures.md, dump.md, web.md |
