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
| `/level/N`, `/episode/N`, `/story/N`, `/userlevel/N`, `/player/N` | their pages: not there yet (a message) |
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
`/player/N`; not there yet), the author to theirs.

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

## The visitor's palette

The Config box offers the game's 123 palettes, and "default" (`[web]
palette`). A pick goes to `/config`, which keeps it in a cookie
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
