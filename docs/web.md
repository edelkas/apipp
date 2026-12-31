# The web pages

`apipp start` also serves web pages over the database: plain HTML and CSS,
one small script (sorting and paging search results), no frameworks, in
the game's colours and font. The layout
follows the classic pouet.net: the logo (home), a bar with the functions,
then three columns of boxes, the middle one for the function's output.
Around it all, a frame of tiles, as around a level in play
([below](#the-frame)).

```
apipp start [--port N] [--local] [--no-server]
```

| Option | |
|---|---|
| `--port N` | listen on N (else `[web] port`; its default is 80, or 443 with HTTPS) |
| `--local` | listen on 127.0.0.1 only (testing) |
| `--no-server` | no web pages, only the pipeline (`[web] enabled = false` does the same) |

The port is taken before the Steam logon: a port in use (or one below 1024
without the privileges) stops the start with a message. Another program
cannot share the port (Windows: `SO_EXCLUSIVEADDRUSE`; Linux: no
`SO_REUSEPORT`). `start --daemon` serves the pages too; stopping `start`
stops them. On Windows, listening on every address (the default) may
bring up the firewall's prompt the first time.

HTTPS: `[web] tls_cert` and `tls_key`, PEM files (the certificate with its
chain, and the key). There is no HTTP-to-HTTPS redirect.

## The pages so far

| Address | |
|---|---|
| `/` | the home page: a welcome in the middle |
| `/scores`, `/rankings`, `/levels`, `/userlevels`, `/players` | the bar's functions: not there yet (a message) |
| `/search` | the search ([below](#search)) |
| `/level/N`, `/episode/N`, `/story/N`, `/userlevel/N` | the board's page ([below](#the-boards-pages)); `?from=R`: the leaderboard at rank R |
| `/level/N/scores?from=R&count=C` (and the others') | a block of the leaderboard, for site.js |
| `/level/N/map`, `/userlevel/N/map` | the map, as the editor's file |
| `/player/N` | the player's page ([below](#a-players-page)) |
| `/player/N/scores` | the player's scores: not there yet (a message) |
| `/config?palette=NAME&back=PATH` | the visitor's palette ([below](#the-visitors-palette)), then back to the page |
| `/style.css`, `/theme.css?p=N`, `/site.js`, `/fonts/...`, `/favicon.ico` | the files the pages use |
| anything else | 404, in the layout |

Every page has the side columns:

- **Left: latest highscores**: the newest runs on the campaign's boards
  (levels, episodes, stories; not userlevels), as player, board, rank
  (`SI-A-00-00 4th`; ranks count from 0, as N++'s community does) and the
  day it was archived (the time, UTC, on hover). The player links to
  their page, the board to the level's, episode's or story's. Newest
  by replay id within each type, then by when they were archived across
  the types (the ids of different types do not compare). Only ranked runs
  (the player's best, simulated, not blacklisted), and only those ranked
  0th to 19th (`[web] latest_top`, 0 for any rank). Unfolded level runs
  are not runs anyone submitted and are left out.
- **Left: latest userlevels**: the highest ids: the name (to the
  userlevel's page), the author (to theirs), the day it was published.
- **Right: search**, **config** (the visitor's palette), **stats**,
  **links**.

The stats:

| Row | |
|---|---|
| levels, episodes, stories, userlevels | rows in the database |
| players | the highest player id the database knows; *archived*: the players in it. The server's -1 (4294967295), which some userlevels list as their author, is no player and is left out |
| scores | submitted to the server: the highest replay id of each type (levels and userlevels share one), summed; *archived*: runs in the database (not unfolded ones); *with replay*: replays archived; *simulated*: runs ngine played (won or not) |

The figures are read by a thread of the server's own, with its own
connection: the lists every `latest_refresh` seconds (10), the stats every
`stats_refresh` seconds (60; about a second on 1.7 million runs). Pages
are built from that copy, so a request never waits for MySQL (about 2 ms
a page) and visitors add no queries. If the database stops answering, the
pages keep the last figures, the log has one warning, and the thread tries
again every 10 seconds.

## Search

`/search` (the side box, or the form there): levels, userlevels or
players whose name contains the text. The match ignores case (and, by the
columns' collation `utf8mb4_0900_ai_ci`, accents: `e` finds `é`); `%`
and `_` are plain characters. An empty text matches every name. The page
has two boxes in the middle: the search form with its filters, then the
results.

| Search | Filters (each optional; all combine) | Results' columns |
|---|---|---|
| `levels` | mode; tab (the list follows the mode) | ID, mode, tab, code, name |
| `userlevels` | mode; author (a player id); published from, to (dates, both included, UTC) | ID, mode, name, author, date |
| `players` | | ID, name |

The parameters: `in` (`levels`, `userlevels`, `players`), `q` (at most 64
bytes), `mode` (`solo`, `coop`, `race`), `tab` (the game's tab number),
`author`, `from` and `to` (`YYYY-MM-DD`). Example: userlevels with "test"
by player 54303 published in 2020-2022:
`/search?in=userlevels&q=test&author=54303&from=2020-01-01&to=2022-12-31`.
A bad parameter gives the form and why (HTTP 400).

The tabs, per mode (`tab` values; the database's `levels.tab`):

| tab | solo | coop | race |
|---|---|---|---|
| 0 | SI | CI | RI |
| 1 | S | C | R |
| 2 | SL | CL | RL |
| 3 | ? | | |
| 4 | SU | | |
| 5 | ! | | |
| 6 | ?! and !? | CT | RT |

Results go at most `[web] search_max` (1000) at once, by id; when more
match, the box says how many and asks to refine the search. Names link to
the level's, userlevel's or player's page (`/level/N`, `/userlevel/N`,
`/player/N`), the author to theirs.

In the browser (web/site.js, the only script): a click on a column's
header sorts by it, again for the other way (equal ones stay by id); the
pager has first, prev, next, last, a page to go to, and results per page
(10 to 100, `[web] search_page` at first: 20). Nothing is asked of the
server again. The form shows only the chosen kind's filters and leaves
empty fields out of the address. Without the script the page still
works: every filter shown, every result on one page.

Times on the test database: 3-20 ms for levels and players, up to 100 ms
for a userlevel text found in 1,594 names (no index helps a substring;
125,000 userlevels are scanned). The connections for searches come from a
pool (`[web] threads` kept at most); one the server lost is replaced and
the search tried again once.

## The boards' pages

A level's, episode's, story's or userlevel's page has two boxes in the
middle: a summary, then the leaderboard.

| Board | The summary |
|---|---|
| level | ID, mode, code, name, its episode (a link; none in the secret tabs), scores, entities, the map |
| episode | ID, mode, code, its levels (links, with their names), its story (when it has one), scores |
| story | ID, mode, code, its episodes (links), scores |
| userlevel | ID, mode, name, author (a link), published (date and time, UTC), favs (++), scores, entities, the map |

*Scores* is the board's `scores` column: its runs that are not obsolete,
of players not blacklisted. *Entities* come from the map (`map_data`,
inflated): its 40 per-type counts in the game's order, named as the game
names them (localization.txt): "1 ninja, 3 mines, 15 gold, 1 exit door, 1
exit switch". A locked or trap door counts with its switch, as a level
block counts it.

*Map* downloads the map as the editor's own file (the reconstruction's
UnpublishedLevels.cpp): a u32 version (6), a u32 size (the file's), then
the level block, inflated. Its name is the one the editor gives its files,
the title with `< > : " / \ | ? *` as `_`. Put it in the profile's
`levels` folder and the editor lists it.

The leaderboard: the ranked runs by rank (the player's best, simulated or
known by the server's score, not blacklisted), one per row:

| Column | |
|---|---|
| rank | from 0th; a tie's tooltip names the rank it shares |
| replay | the replay id. An unfolded level run (a level's part of an episode or story run) shows its parent's id with `*`, its tooltip saying so |
| player | a link to their page |
| score | ngine's, in seconds as N++ shows them (`91.900`); its tooltip: the ngine version and model, and the server's score (`og_score`); `*` when the two differ. A run with no replay shows the server's score (tooltip: not simulated) |
| frames, gold | ngine's |
| date | when API++ archived it (the time, UTC, on hover) |

### Paging a leaderboard

A board can hold every run ever submitted to it: the first levels will
have hundreds of thousands. So the runs come in **blocks of 100 ranks**,
read through the (board, `rank`) index as `rank >= R AND rank < R + 100`
(ranks run 0 to n-1 without gaps), which costs the same at any depth; the
total is `MAX(rank) + 1`, read off the same index. Measured on a
synthetic board of 200,000 runs (MySQL 9.7, Windows):

| Query | Time |
|---|---|
| 100 runs by rank range, at rank 0 or 150,000 | 11-16 ms (the client's figure) |
| 1,000 runs | ~60 ms |
| every run (21 MB as text) | ~7 s |
| `LIMIT 100 OFFSET 150000` | ~4 s (it reads the 150,000 first) |
| `MAX(rank)` / `COUNT(*)` | 4 ms / 440 ms |

So: neither the whole board at once (seconds, tens of MB) nor OFFSET
paging. The page comes with the block holding the rank asked for
(`?from=R`); site.js shows a page of it (10 to 100 rows, the same pager as
the search's) and asks for other blocks as pages need them
(`/level/N/scores?from=R&count=100`: the rows as HTML, the server's own,
so the page and the blocks look the same), plus the blocks on either
side of the page ahead of time, so next and prev never wait. It keeps at
most 50 blocks (5,000 runs), dropping those farthest from the page; the
address follows the page (`?from=`), so a reload or a link comes back to
it. A block is the size of the largest page, so a page needs one block,
or two where it straddles them. Measured end to end on that board: the
page 6-10 ms (45 kB, 4.5 kB gzipped), a block 3-4 ms (37 kB, 1.8 kB
gzipped). Without the script, the page shows the block whole, with links
to the blocks around it.

## A player's page

Three boxes in the middle:

| Box | |
|---|---|
| Player | ID, name ("not seen yet" for an id only the scores name), *blacklisted since* when they are, userlevels (a link: the search of their maps, `/search?in=userlevels&author=N`), vanilla scores (a link: `/player/N/scores`, not there yet), userlevel scores |
| Highscoring | the official campaign's runs: 0th, top 5, 10, 20, 50, 100, 500, 1000, points, average rank; in columns all, levels, episodes, stories |
| Mapping | maps, first and last (name, a link, and the date), most favved (and its favs; the first published of those with the most), favs, average favs |

The score counts are the player's runs not obsolete (their best on each
board), ranked or not; the tops and the average count ranked ones (a
blacklisted player's runs have no rank). Points: 20 for a 0th, 19 for a
1st, down to 1 for a 19th. First and last go by id, the order the server
published them in.

### Its queries

Each figure is one aggregate over an index, so its cost follows what the
player has (best runs, maps), not the size of the tables:

- a scores table: `COUNT`, the eight tops as `SUM(rank < N)`, points as
  `SUM(IF(rank < 20, 20 - rank, 0))` (`rank` is unsigned: `20 - rank`
  alone overflows) and `SUM(rank)`, over `player_id = N AND obsolete = 0`
  of `player_best` (`player_id`, `obsolete`, `rank`): a covering range,
  no row read. One query per table, four in all.
- the maps: `COUNT`, `SUM(fav_count)`, `MIN(id)`, `MAX(id)`,
  `MAX(fav_count)` over `player_favs` (`player_id`, `fav_count`), then
  `MIN(id)` at that fav count (the index's end), then the three maps by
  primary key.

Schema 6 brings both indexes (`apipp upgrade`: 5.4 s on the test
database, 2 million runs). Measured (MySQL 9.7, Windows, three runs):

| Player | Query | Before (`player_board`) | After |
|---|---|---|---|
| synthetic: 46,891 level runs, 4,690 best | level scores | ~1.0 s | 50-60 ms |
| the test database's most runs (3,938) | level scores | 90-130 ms | 28-33 ms |
| the test database's most maps (3,635) | maps | 76 ms (+56 for the most favved, a sort) | 17 ms (+5) |

Whole pages (end to end, warm): 8-26 ms. The cost: one more index to keep
as ranks change; re-ranking all 200,000 runs of the synthetic board took
10-11.6 s with it against 8.6-8.7 s without, and a usual refresh moves far
fewer ranks.

## The visitor's palette

The Config box offers the game's 123 palettes by name (case aside), and
"default" (`[web] palette`) first. A pick goes to `/config`, which keeps it in a cookie
(`palette`, a year; `SameSite=Lax`, `HttpOnly`, `Secure` with HTTPS) and
sends the browser back to the page it was on (`back`, a path of this site
only). "default" deletes the cookie, so the visitor follows `[web]
palette` again. The pages then link that palette's `/theme.css?p=N`
(each palette's theme is made once, with its checksum in the address).
site.js sets the palette as soon as it is picked; without the script, a
"set" button does. A cookie naming no palette is ignored.

## The frame

`[web] frame` (on by default): a frame of tiles around the pages, in the
tiles' colour (`solid`, outlined with `border`), as thick as the top bar
(one tile, 24 px; half on screens under 500 px). It is the body's border,
and the body is positioned, so the game's entities can be drawn on it
later.

## Colours

Each colour is one of the game's: a swatch and an index in it, the same in
every palette, taken from the visitor's palette, else `[web] palette`
(`vasquez`, the game's default). The 123 palettes the game bakes in are
built in (npp/rsblsb/BakedPalettes.h, synced from the reconstruction).

| `[web.colors]` | Default | In the game | vasquez | Used for |
|---|---|---|---|---|
| `background` | `["BACKGROUND", 2]` | the play area's background | `#8c9487` | the page |
| `solid` | `["BACKGROUND", 0]` | the tiles | `#4f564d` | the bar, table headers, buttons |
| `border` | `["BACKGROUND", 1]` | the tiles' outline | `#4f564d` | lines |
| `text` | `["NINJA", 0]` | ninja 0 | `#000000` | text on the background |
| `link` | `["NINJA", 1]` | ninja 1 | `#eddc54` | links on the background |
| `solid_text` | `["MENU", 28]` | the level's name in play (InGameOverlayRender, `kMenuName`) | `#ecffdf` | text on the solid colour |
| `solid_link` | `["TIME_BAR", 0]` | the time bar's time left (InGameOverlayTimeBars, the fill) | `#fecc04` | links on the solid colour |

The swatches and their sizes are the game's (src/web/palettes.h:
`BACKGROUND` 6, `NINJA` 4, `MENU` 42, `TIME_BAR` 8, ...); `loadConfig`
refuses an unknown palette, swatch or index. The colours reach the pages
as CSS variables in `/theme.css?p=N` (N the palette's index; without
it, `[web] palette`'s); the layout is `/style.css`
(web/style.css, built into apipp). Both addresses carry a checksum, so
browsers keep them until they change.

## Font

Sys, the game's font, in its four weights (regular for text, bold for
headers). It is a commercial font (© Fabrizio Schiavi, fsd.it, all rights
reserved), shipped with the game: it is not in this repository. apipp
serves it from `[web] game_dir`, N++'s `NPP` folder (it reads `Fonts/Sys.otf`,
`Sys-Bold.otf`, `Sys-Italic.otf`, `Sys-BoldItalic.otf`, or the same files
in the folder itself) and, from there too, `npp.ico` as the icon. Without
them the pages use Verdana (or the browser's sans-serif) and no icon.

## Requests

GET and HEAD. Gzip when the browser asks (a home page: 3 kB, 1 kB packed).
Headers: `X-Content-Type-Options: nosniff`, a `Content-Security-Policy`
allowing only the site's own files (no inline scripts or styles), `Referrer-Policy`. Pages are
`no-cache`; fonts a week, the icon a day. `[web] threads` (8) requests at
once; idle connections close after 5 s. DEBUG logs every request (method,
path, status, size, the visitor's address).

## Checked (0.11.0, 2026-12-31)

- The pages (`apipp_tests --serve`) of the test database's player with the
  most runs and of its most prolific mapper, against SQL written
  separately (the three tables as one UNION, `AVG`, `ORDER BY` with
  `LIMIT`): every figure equal. No obsolete run holds a rank (the index
  relies on it). 404 for none.
- A synthetic player in the scratch database, with three synthetic maps:
  the page in headless Chrome; the userlevels link's search (the author
  alone) finds the three.
- Unit tests: the page rendered from its figures (links, the columns,
  averages, none, blacklisted).

## Checked (0.10.0, 2026-12-30)

- The pages on the test database (`apipp_tests --serve`: the web server
  alone on a config's database, no pipeline): a level's (54 runs, 29
  unfolded, 21 tied), an episode's (a score differing from the server's),
  a story's, a userlevel's (its entities, its map: version 6, the size
  matching the file); 404 for none.
- On a synthetic board of 200,000 runs: the timings above; in headless
  Chrome over DevTools, next and prev served from blocks fetched ahead,
  a jump to page 7,501 asking for its block and its two neighbours, 100
  per page, last, first, a reload at `?from=150020`, the tooltips.
- Unit tests: the map (inflating, short maps, the counts in words, the
  editor's file and its name), a board's page and blocks rendered (ties,
  unfolded runs, differing scores, server-only scores, the pager's links),
  the palettes' order.

## Changed while start runs

At `start`'s prompt, `config` changes the [web] settings marked live in
`apipp config web` (the palette, the colours, the frame, the links, the
lists' rows and intervals, the search's sizes) for the next request at
once: the themes are made again, the lists read again. The others
(address, port, TLS, threads, `game_dir`, `enabled`) wait for the next
start ([config.md](config.md#the-config-command)).

## Checked (2026-12-29)

- Windows, `start --local --port 8080` on the test database: every address
  above (statuses, types, sizes), 1-3 ms a page, gzip; the stats against
  the database; screenshots in headless Chrome at 1280 and 560 pixels wide
  (three columns; one, the middle first).
- A port in use refused before the logon (Windows and Linux); a bad
  `--port`; `--no-server`.
- Linux, `start --daemon --local --port 8090` on WSL's MySQL: the pages,
  then SIGTERM stops the pipeline and the pages in 2 s.
- The search (0.8.0), live on the test database: each kind and filter,
  the example above (127 userlevels), more than 1,000 matches, `%` taken
  as itself, bad dates. In headless Chrome driven through its DevTools
  (cdp): every pager control, results per page (kept at the first row
  shown, capped at 100), sorting each column both ways (checked in order
  over all 601 rows), the form's fields per kind, the tabs following the
  mode, empty fields left out.
- Unit tests: the palettes (the seven vasquez colours above), escaping,
  ordinals, the theme, `[web]` and its errors, and a server on a loopback
  port with figures of its own (escaping names, 404s, POST refused).
- 0.9.0 (2026-12-30), live on the test database: the side tables' links
  and dates; `/config` (the cookie, the way back, another site's address
  refused, an unknown palette 400); the cookie's palette in the page and
  its theme; `config` at the prompt turning the frame off, the rows to 3
  and a colour to `MENU 3`, at once, then back. In headless Chrome: the
  frame as thick as the top bar (24 px), the palette set by picking it
  (the button hidden, the cookie, back on the same search), "default"
  deleting the cookie; screenshots wide and narrow.
