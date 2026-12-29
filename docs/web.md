# The web pages

`apipp start` also serves web pages over the database: plain HTML and CSS,
no scripts, no frameworks, in the game's colours and font. The layout
follows the classic pouet.net: the logo (home), a bar with the functions,
then three columns of boxes, the middle one for the function's output.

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
| `/search?q=...&in=levels\|players` | the search box's target: not there yet |
| anything else | 404, in the layout |

Every page has the side columns:

- **Left: latest highscores**: the newest runs on the campaign's boards
  (levels, episodes, stories; not userlevels), as player, board and rank
  (`SI-A-00-00 4th`; ranks count from 0, as N++'s community does). Newest
  by replay id within each type, then by when they were archived across
  the types (the ids of different types do not compare). Only ranked runs
  (the player's best, simulated, not blacklisted), and only those ranked
  0th to 19th (`[web] latest_top`, 0 for any rank). Unfolded level runs
  are not runs anyone submitted and are left out.
- **Left: latest userlevels**: the highest ids, with the author.
- **Right: search** (a stand-in), **stats**, **links**.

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

## Colours

Each colour is one of the game's: a swatch and an index in it, the same in
every palette, taken from the palette `[web] palette` (`vasquez`, the
game's default). The 123 palettes the game bakes in are built in
(npp/rsblsb/BakedPalettes.h, synced from the reconstruction), so a choice
of palette by the visitor can come later.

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
as CSS variables in `/theme.css`; the layout is `/style.css`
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
allowing only the site's own files, `Referrer-Policy`. Pages are
`no-cache`; fonts a week, the icon a day. `[web] threads` (8) requests at
once; idle connections close after 5 s. DEBUG logs every request (method,
path, status, size, the visitor's address).

## Checked (2026-12-29)

- Windows, `start --local --port 8080` on the test database: every address
  above (statuses, types, sizes), 1-3 ms a page, gzip; the stats against
  the database; screenshots in headless Chrome at 1280 and 560 pixels wide
  (three columns; one, the middle first).
- A port in use refused before the logon (Windows and Linux); a bad
  `--port`; `--no-server`.
- Linux, `start --daemon --local --port 8090` on WSL's MySQL: the pages,
  then SIGTERM stops the pipeline and the pages in 2 s.
- Unit tests: the palettes (the seven vasquez colours above), escaping,
  ordinals, the theme, `[web]` and its errors, and a server on a loopback
  port with figures of its own (escaping names, 404s, POST refused).
