# The configuration

A TOML file: `apipp.toml` in the working directory, or `--config FILE`.
`apipp.example.toml` is a commented copy with every default. Every key is
optional; an unknown section or key is an error (a typo would otherwise go
unnoticed).

Secrets can be written in the file or named by environment variable with
the `_env` keys (`password_env = "APIPP_DB_PASSWORD"`); a variable that is
set wins over the value in the file.

## The config command

```
apipp [--config FILE] config                       every setting, as TOML, with notes
apipp [--config FILE] config web                   a section's (web, web.colors, scores, ...)
apipp [--config FILE] config web.port              one: its value, whether the file has it, when a change takes effect
apipp [--config FILE] config web.port 8080         changes it in the file
apipp [--config FILE] config web.port --reset      takes it out of the file: back to its default
```

A value is given as on the command line: text needs no quotes
(`config web.palette solarized dark`), a colour may be `MENU 28`; anything
else as TOML writes it (`-1`, `0.5`, `false`,
`'[{ name = "a", url = "/a" }]'`). `server.paths.NAME` sets one request's
path. The new file is checked whole before it is written (`web.tls_cert`
without `tls_key` is refused, say), and only the one line changes: the
file's comments, order and spacing stay; a key the file lacks is added
after the last key of its table (or in a new table at the end), and a table
it brought goes again when its key does. The file is written in place (it
keeps its owner and mode; a private copy, `FILE.new`, is written first and
kept should that fail); a file that does not exist yet is made private
(0600). A key in an inline table (`paths = { ... }`) is left to be edited
by hand.

Secrets (`password`, `username`, `refresh_token`) are never shown (only
whether they are set), nor set this way: on a command line they would stay
in the shell's history and show in the process list. Their `_env` keys can.

The same command works at the prompt of `apipp start`
([pipeline.md](pipeline.md)): it changes the file the same way, and the
settings marked **live** take effect there at once; the others at the next
start (`config web.port` there also says what the running start uses, when
that differs: `start --port`, say). `start --daemon` has no prompt: its
settings change at its next start.

| Live (at once) | At the next start |
|---|---|
| `[log]` `level`, `console_level` | `[general]`, `[database]`, `[steam]`: the connections and the account are opened once |
| `[userlevels]` `newest_interval`, `sweep_interval`; `[scores]`' four intervals: the scheduler takes them before its next request (a task turned on is due at once; a shorter interval is due within it; a longer one keeps its next turn) | `[log]` `path`, `append`: the file is opened once |
| `[network]`: the rates' window, the report's refresh and colors | `[server]`: the requests' server, paths, timeout and retries (a server changed mid-run would mix two servers' data) |
| `[web]`: `palette`, `frame`, `links`, `latest_*`, `stats_refresh`, `rankings_refresh`, `maxes_min_ties`, `search_max`, `search_page`; `[web.colors]` | `[userlevels]` `first_id`: the stored userlevels depend on it |
| | `[web]` `enabled`, `address`, `port`, `tls_cert`, `tls_key`, `threads`: the socket; `game_dir`: the fonts are read once |

## [general]

| Key | Default | |
|---|---|---|
| `ngine` | `"ngine"` | the ngine executable (0.6.0 or later): a path, or a name on the PATH. The `scores` commands run it (docs/scores.md) |

## [database]

| Key | Default | |
|---|---|---|
| `host` | `"127.0.0.1"` | |
| `port` | `3306` | |
| `socket` | `""` | a Unix socket or Windows named pipe instead of TCP |
| `user` | `"apipp"` | |
| `password` / `password_env` | | |
| `name` | `"apipp"` | the database (`init` creates it) |

## [steam]

The account the server requests are made as. It must own N++.

| Key | Default | |
|---|---|---|
| `steam_id` | none | its SteamID64 (integer or string). When set, a token or login for another account is refused |
| `username` / `username_env` | | the account name, for the password login |
| `password` / `password_env` | | |
| `refresh_token` / `refresh_token_env` | | a refresh token: logs on without the password |
| `token_file` | `""` | where the password login's refresh token is kept (0600 on Linux) and read from on later runs |
| `guard_file` | `""` | Steam Guard's machine token, if the account has e-mail codes |
| `ownership_file` | `""` | the app ownership ticket, reused while it is valid (about 3 weeks) |

Where the refresh token comes from, in order: `refresh_token`(`_env`), then
`token_file`, then a password login (which writes `token_file` when it is
set). A token from `token_file` that no longer works is replaced by a new
login. Steam Guard codes are asked for on the terminal when Steam wants one.

Requests need a live Steam session: a ticket stops working about 30 s after
its session closes (docs/steam.md). API++ keeps one open while it runs, and
making a ticket ends the account's previous one, so do not use the account
for anything else at the same time.

## [log]

| Key | Default | |
|---|---|---|
| `path` | `"apipp.log"` | `""` for none |
| `level` | `"info"` | `error`, `warning`, `info` or `debug`: what goes to the file |
| `console_level` | `"warning"` | what also goes to stderr; `none` for nothing |
| `append` | `true` | `false`: a new file each run |

Lines: `2026-12-27 04:50:12.345 INFO  seed userlevels: solo page 3: ...`
(UTC). The log never holds secrets or server answers (an error page can echo
the ticket).

## [server]

| Key | Default | |
|---|---|---|
| `url` | `"https://dojo.nplusplus.ninja"` | scheme and host (a third-party server's, say) |
| `endpoint` | `"prod/steam"` | the path before every request's |
| `timeout` | `30` | seconds a request may take (the game's svar net_http_timeout_time) |
| `retries` | `3` | more tries for a failed request (a -1337 is retried by the game's own code, with a new ticket) |
| `retry_delay` | `10` | seconds between tries |

`[server.paths]`: a request's path, if a server moves it, by the game's
name without `server_url_`: `login`, `query_levels`, `search_levels`,
`query_episodes`, `submit_score`, `submit_level`, `get_replay`,
`get_scores`, `get_favourites`, `get_level`, `get_episode`, `ftnpp`,
`plusplus`, `unplusplus`, `track`, `untrack`, `follow_user`,
`unfollow_user`, `flag_level_episode`. The defaults are the game's
(docs/protocol.md).

## [userlevels]

| Key | Default | |
|---|---|---|
| `newest_interval` | `300` | seconds between reads of each mode's newest page (page 0) |
| `sweep_interval` | `3600` | seconds between reads of one older page per mode, cycling through them all (names and ++ counts change) |
| `first_id` | `20000` | ids below are official levels |

## [scores]

| Key | Default | |
|---|---|---|
| `campaign_interval` | `20` | seconds between `get_scores` of the campaign's 4,021 boards with scores, round and round (about a day per round) |
| `userlevel_interval` | `10` | seconds between `get_scores` of the userlevels, round and round (about two weeks per round) |
| `userlevel_newest_every` | `10` | 1 in this many of those reads goes to one of the newest userlevels instead (0: none); the round's place is kept |
| `userlevel_newest_count` | `100` | ... the newest this many, from the newest down, round and round (at the defaults, about 2.8 h a round) |
| `replay_interval` | `5` | seconds between `get_replay` requests (the three types take turns), up to the highest replay id known |
| `replay_retry_interval` | `86400` | seconds before a replay whose `get_replay` failed every try (noted in `failed_replays`) is asked for again; -1: noted, never retried. Retries go before the sweep, on the replay task's turns |

The intervals of both sections are what `apipp start` keeps
([pipeline.md](pipeline.md)). `0` is full throttle: one request after
another (the other tasks still get their turns). `-1` turns the task off.
`seed userlevels` reads page after page without waiting.

## [network]

| Key | Default | |
|---|---|---|
| `rate_window` | `300` | seconds the rates of the network report are over (10 to 86400) |
| `report_refresh` | `1` | seconds between the network report's redraws (0.1 to 3600; a fraction is fine) |
| `color` | `true` | colors in the network report, on a terminal that shows them |

The figures and the report are in [pipeline.md](pipeline.md). Every request
to the server is in the log at `level = "debug"`.

## [web]

The web pages `apipp start` serves ([web.md](web.md)).

| Key | Default | |
|---|---|---|
| `enabled` | `true` | `false`: no web server (as `start --no-server`) |
| `address` | `"0.0.0.0"` | where to listen (every address; `start --local`: 127.0.0.1) |
| `port` | `0` | 0: 80, or 443 with HTTPS (`start --port` wins) |
| `tls_cert`, `tls_key` | `""` | PEM certificate (with its chain) and key: HTTPS when both are given |
| `threads` | `8` | requests served at once (1 to 256) |
| `game_dir` | `""` | N++'s `NPP` folder: the Sys fonts (`Fonts/`) are served from it (the icon is built in) |
| `palette` | `"vasquez"` | one of the game's 123 palettes (its name; case does not matter): the default, which each visitor may change (the Config box) |
| `frame` | `true` | a frame of tiles around the pages, as around a level in play |
| `latest_level_scores` | `5` | rows of the latest level highscores (0 to 100; 0: no box) |
| `latest_episode_scores` | `3` | ... episode highscores |
| `latest_story_scores` | `3` | ... story highscores (`latest_scores`, before 0.13.0, is refused with these names) |
| `latest_top` | `20` | ... only runs ranked 0th to 19th; 0: any rank |
| `latest_userlevels` | `5` | rows of the latest userlevels |
| `latest_refresh` | `10` | seconds between reads of those lists |
| `stats_refresh` | `60` | seconds between recounts of the stats (and between readings of the ids the search box's *random* picks from) |
| `rankings_refresh` | `300` | seconds a computed ranking (or list of spreads, or order of the userlevels list) is kept for the pages that ask for it again (0 to 86400; 0: computed for each page). A ranking older than this is computed again at the next page that asks for it |
| `maxes_min_ties` | `2` | the maxes function's boards: those with at least this many runs tied for 0th (2 to 1000000) |
| `search_max` | `1000` | search results sent at most (1 to 10000); the browser pages them |
| `search_page` | `20` | search results per page at first (10 to 100) |
| `links` | Discord | the links box: `[{ name = "Discord", url = "https://discord.gg/nplusplus" }, ...]` (https://, http:// or /) |

### [web.colors]

Each a game colour, `["SWATCH", index]` (the table in [web.md](web.md#colours)):
`background` (`["BACKGROUND", 2]`), `solid` (`["BACKGROUND", 0]`), `border`
(`["BACKGROUND", 1]`), `text` (`["NINJA", 0]`), `link` (`["NINJA", 1]`),
`solid_text` (`["MENU", 28]`), `solid_link` (`["TIME_BAR", 0]`).
