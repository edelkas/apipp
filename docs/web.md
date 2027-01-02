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
| `/scores` | the scores function ([below](#the-scores-function)) |
| `/scores/block?...&from=N&count=C&before=ID` (or `after=ID`) | a block of its list, for site.js |
| `/scores/count?...` | its total: up to 10,001 (`10,000+`), -1 when counting took over 3 s |
| `/rankings` | the rankings ([below](#the-rankings)); `?from=N`: the ranking at place N |
| `/rankings/block?...&from=N&count=C` | a block of a ranking, for site.js |
| `/spreads` | the spreads ([below](#the-spreads)); `?from=N`: from place N |
| `/spreads/block?...&from=N&count=C` | a block of the spreads, for site.js |
| `/maxes` | the maxes ([below](#the-maxes)); `?from=N`: from place N |
| `/maxes/block?...&from=N&count=C` | a block of the maxes, for site.js |
| `/levels`, `/episodes`, `/stories` | the campaign's lists ([below](#the-campaigns-lists)); `?mode=M&tab=N` |
| `/players` | the players ([below](#the-players)); `?sort=...&order=...&from=N` |
| `/players/block?...&from=N&count=C` | a block of the players, for site.js |
| `/userlevels` | the userlevels ([below](#the-userlevels)); `?sort=...&order=...&from=N` |
| `/userlevels/block?...&from=N&count=C` | a block of the userlevels, for site.js |
| `/search` | the search ([below](#search)) |
| `/random?in=levels\|userlevels\|players` | the search box's *random*: a redirect to a random one's page ([below](#search)) |
| `/level/N`, `/episode/N`, `/story/N`, `/userlevel/N` | the board's page ([below](#the-boards-pages)); `?from=R`: the leaderboard at rank R |
| `/level/N/scores?from=R&count=C` (and the others') | a block of the leaderboard, for site.js |
| `/level/N/map`, `/userlevel/N/map` | the map, as the editor's file |
| `/score/level/N` (and `episode`, `story`, `userlevel`) | a run's page ([below](#a-runs-page)); N the replay id (an unfolded run's made id) |
| `/score/level/N/replay` (and the others') | the replay, as stored |
| `/score/level/N/attract`, `/score/userlevel/N/attract` | the attract file |
| `/player/N` | the player's page ([below](#a-players-page)) |
| `/player/N/scores` | 303 to `/scores?player=N` |
| `/config?palette=NAME&back=PATH` | the visitor's palette ([below](#the-visitors-palette)), then back to the page |
| `/style.css`, `/theme.css?p=N`, `/site.js`, `/fonts/...`, `/favicon.ico` | the files the pages use |
| anything else | 404, in the layout |

Every page has the side columns:

- **Left: latest highscores**, a box per type (levels, episodes, stories;
  not userlevels): the newest runs, as player, board, rank (`SI-A-00-00
  4th`; ranks count from 0, as N++'s community does) and the day it was
  archived (the time, UTC, on hover). The player links to their page, the
  board to the level's, episode's or story's. Newest by replay id, the
  server's order: true reverse chronological order within a type (the
  ids of different types do not compare, hence a box each). Only ranked
  runs (the player's best, simulated, not blacklisted), and only those
  ranked 0th to 19th (`[web] latest_top`, 0 for any rank). Rows:
  `latest_level_scores` (5), `latest_episode_scores` (3),
  `latest_story_scores` (3); 0 leaves the box out. Unfolded level runs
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

Beside *go*, *random* (`/random?in=KIND`, the box's text ignored and not
required) goes to the page of a random level, userlevel or player (one
with a name), each as likely: the kind's ids are kept in memory (125,175
userlevels: 0.5 MB) and read again once `[web] stats_refresh` seconds have
gone by, when the next pick asks. A pick takes 1.6 ms; one that reads the
ids 14-40 ms (test database). (Counting the table and reading up to a
random place took 0.2-0.3 s for the userlevels; a random id in the ids'
range is quick but not fair: the ids have gaps, the first coop and race
levels would come up hundreds of times as often.)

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
| (all three) | at the title row's right, *prev* and *next*: the boards before and after by id, across tabs and modes (a dimmed one at either end) |
| episode | ID, mode, code, its levels (links, with their names), its story (when it has one), scores, cleanliness |
| story | ID, mode, code, its episodes (links), scores, cleanliness; its leaderboard has *deaths* after gold |
| userlevel | ID, mode, name, author (a link), published (date and time, UTC), favs (++), scores, entities, the map |

*Cleanliness* (inne's): how close the board's 0th comes to its levels'
best: the levels' 0ths summed, less the 90 s each level after the first
starts with (4 x 90 s for an episode, 24 x 90 s for a story), minus the
0th's score. 0 is as good as the levels' 0ths; more is that much lost
(less than 0 only when a level's 0th is worse than the episode's run of
it). *None* without a 0th, *unknown* while one of its levels has none.
An episode's levels are ids 5 x id to 5 x id + 4, a story's 25 x id to
25 x id + 24 (checked against `episode_id` and the codes): one query over
`ranking_rank` (`rank` = 0, the id range).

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
| score | ngine's, in seconds as N++ shows them (`91.900`), a link to the run's page; its tooltip: the ngine version and model, and the server's score (`og_score`); `*` when the two differ. A run with no replay shows the server's score (tooltip: not simulated) |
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

## The scores function

The bar's *scores*: a form, then the runs it asks for, newest first.

| Filter | `?` | |
|---|---|---|
| type | `type=level` (the default), `episode`, `story` | |
| mode | `mode=solo`, `coop` | race has no scores |
| tab | `tab=0` to `6` (the game's numbers) | the list follows the type and mode: episodes have no secret tabs (?, !, ?! / !?), stories are solo's intro, N++, legacy and ultimate; a combination with no boards is refused ("There are no stories in co-op.") |
| ranks | `rank_min=A`, `rank_max=B` (from 0th; either end open) | ranked runs only |
| player | `player=N` | |
| obsolete runs | on unless `obsolete=0` | a player's runs they have since bettered |
| blacklisted players | off unless `blacklisted=1` | |

(The form's boxes follow hidden fields of the same names, so that an
unticked box still says so; the last value counts. site.js sends only what
differs from the defaults.)

The list: the leaderboards' columns (rank, replay, player, score with its
tooltip and `*`, frames, gold, date) and the board's code after the
replay, a link to its page. An obsolete run is faded, a blacklisted
player's struck through, and either's rank is `-` (its tooltip says why);
so is a best run's with no rank (not simulated, or its simulation failed).
The order is the replay id's, the server's: newest first. Level runs
unfolded from episode or story runs are not listed: their ids are made
(10^12 and up, not in that order), and their parent runs are in the
episodes' and stories' lists (the levels' leaderboards show them).

### Its queries

A list can hold every run (1.7 million level runs in the test database;
the archive will hold more), so it is paged like a leaderboard, in blocks
of 100, but with the **replay id as the cursor** (the seek method): the
block after one is `id < its last id ORDER BY id DESC LIMIT 101` (one
more than the block says whether others follow), the block before one
`id > its first id ORDER BY id ASC LIMIT 101`, reversed. Its cost does
not grow with depth, and runs that come in meanwhile do not shift the
blocks already read. Positions (`1-20 of ...`) are counted from the top as
the pages go. Near the top a block can also be read by `OFFSET` (at most
10,000), so that a page can be jumped to; farther down, a page is reached
from its neighbours (a jump there lands on the nearest one reachable).
The address keeps the page and its cursor (`?from=10200&before=3093000`),
so a reload or a link comes back to the same runs.

Each block is two steps in one statement: the ids from the scores table
alone, under the filters, then those 100 runs' columns joined to the
boards, players and blacklist by primary key. The filters, as the
planner gets them:

- mode and tab: each (mode, tab) of the boards' table is a run of ids
  with no other boards between (checked at each query: its count spans its
  range), so `board BETWEEN a AND b` (OR'd for a tab of both modes), no
  join;
- ranks: `rank` alone. A ranked run is a player's best and the player is
  not blacklisted (the ranking's own rule), so with a rank range those two
  conditions are left out, which leaves the new index `rank_board`
  (`rank`, board) covering: the latest 0ths are an index range sorted by
  id (since schema 9, `ranking_rank`, which begins with the same two
  columns, in its place: [the rankings](#the-rankings));
- a player: `player_board` or `player_best_by_board`;
- obsolete runs out: `NOT obsolete`; blacklisted players out:
  `player_id NOT IN (SELECT player_id FROM blacklist)`.

Measured on the test database (1.7 million level runs, MySQL 9.7), the
ids of a 101-run block (three runs):

| Filter | First block | After `OFFSET 9900` |
|---|---|---|
| none (the default) | 8-30 ms | 55-85 ms |
| a cursor 850,000 runs down | 27-35 ms | |
| co-op (2% of runs) | 28-40 ms | 0.5-0.7 s |
| a secret tab (1.6%) | 32-52 ms | 0.8 s |
| 0ths (0.2%) | 170 ms without `rank_board`, 16 ms with | 12-16 ms |
| ranks 0-19 | 15-20 ms | 0.45 s |
| a player (3,938 runs) | 16-24 ms | 17-24 ms |

Two things mattered more than any index: the unfolded runs (52,000 ids
at the top of the order, none co-op nor secret) made every sparse filter
walk past them (co-op: 100 ms, now 30), and with the blacklist condition
a rank range could not use its index covering (0ths: 100 ms, now 16).
Forcing the (board, rank) index for a tab was far worse (it reads every
run's row, then sorts: 1 to 45 s), as was a covering (board, obsolete,
player) index (a sort of every id in the range: 0.2 to 5 s). The cost of
`rank_board`: re-ranking a whole 200,000-run board takes 15-18% longer
(11.3-11.6 s against 9.8 s).

The total is asked for apart (`/scores/count`), so it never holds a page
up: `COUNT(*)` over the same ids stopped at 10,001 (`10,000+`) and limited
to 3 s (`MAX_EXECUTION_TIME`; over it: "more"). A full count of the
default list is 4 s; capped, 40-110 ms, up to 0.35 s for a sparse filter.
When the list's end is reached page by page, the total is known exactly.

End to end (`curl`, the test database, warm): a page 5-14 ms, a block
4-51 ms, a count 3-33 ms. With `ranking_rank` (0.15.0), the rank filters
again: pages 6-11 ms, counts 3-15 ms.

## The rankings

The bar's *rankings*: players ranked by their ranked runs (a player's best
on a board, simulated, the player not blacklisted: the runs with a
`rank`) on the boards a selection names. A form, then the ranking.

| Field | `?` | |
|---|---|---|
| ranking | `ranking=` | `count` (default), `gold`, `points`, `average_rank`, `score` (total score) |
| ranks | `rank_min=`, `rank_max=` | count only: the ranks counted (`0` to `19`: a top 20 count; empty: no bound). Default 0th to 0th |
| ties | `ties=1` | count, points and average rank: by `tied_rank` instead of `rank` (a tie sharing the best place of it) |
| at least | `min_runs=` | average rank only: the runs a player needs to be ranked. Empty: the community's minimum (inne's): per type, the boards selected up to 100 levels, 50 episodes, 10 stories (100 userlevels), summed, at most 100 |
| mode | `mode=` (any number) | `solo`, `coop`, `race`, `hardcore` (the stories); none: every mode |
| type | `type=` (any number) | `level`, `episode`, `story`, `userlevel`; none: every type |
| tab | `tab=` (any number) | the campaign's tabs by their codes' start (`SI`, `S`, `SL`, `?`, `SU`, `!`, `?!`, `CI`, ... `RT`); none: every tab. A tab leaves userlevels out (they have none); a story goes by its solo tab |

A board is in the selection when its type, its mode (a story's being
*hardcore*) and its tab are among those ticked (or none is ticked). With
no parameters: the 0th count of solo levels and episodes. The form shows
the rows that apply to the kind chosen and sends only those.

The values: **count**, the runs (in the range of ranks); **gold**, their
gold (`gold_count`, ngine's); **points**, 20 for a 0th down to 1 for a
19th (`20 - rank` over ranks 0-19, as on [a player's page](#a-players-page));
**average rank**, the ranks' mean (two decimals, lower first); **total
score**, the scores added up (seconds, as N++ shows them). Best first;
equal values by player id, a tie's tooltip naming the place it shares.

The ranking's header says what it is (`0th count: solo levels and
episodes: 48 players`) and its yardstick:

| Ranking | Yardstick |
|---|---|
| count | the most possible: the boards selected (a run each) |
| gold | the most possible: the boards' gold added up (the `gold` column: the maps' gold pieces, an episode's levels', a story's episodes'; boards whose gold is unknown are left out and counted) |
| points | the most possible: 20 per board |
| average rank | the best possible, 0.00, with the runs needed |
| total score | the community's total: the boards' 0th scores added up |

The SI levels' gold is 2,094 (and so their episodes' and stories'). The
ranking is paged like a leaderboard (blocks of 100 places, site.js asking
for more: `/rankings/block`); the page's address keeps the query and the
place.

### Its queries

Per type, one scan of the runs: `SELECT player_id[, value] FROM t s WHERE
rank range AND board condition`, the board condition as for the scores
function (the campaign's (mode, tab) groups are runs of ids: `BETWEEN`
each; userlevels' modes: a subquery), the rank range `rank >= 0` (every
ranked run), the count's range, or 0-19 for points. Two indexes (schema
9) cover them: `ranking_rank` (`rank`, board, `player_id`, `gold_count`,
`score`) and `ranking_tied` (`tied_rank`, board, `player_id`; since
schema 10 `ranking_tied_score`, with `score` too, for the spreads). The rows
are streamed (`mysql_use_result`) and added up per player here, then
sorted.

Grouping in MySQL instead (`GROUP BY player_id` over the same covering
range) was far slower: 0.5 s on the test database's solo levels, 4-5 s on
the scratch database's 200,000 players (its temporary table); added up
here, 0.1-0.17 s and 0.2-0.26 s. A computed ranking is kept for `[web]
rankings_refresh` seconds (300; at most 32 kept, the oldest going), so
other pages and blocks of it take 3 ms. The two indexes' cost: re-ranking
every board of the scratch database's busiest player (46,891 runs, and a
200,000-run board) takes 18.7-20.5 s against 17.1-18.2 s with schema 8's
`rank_board`.

## The campaign's lists

The bar's *levels*, *episodes* and *stories*: every board of the type, by a
mode and a tab. A form (mode: any or one the type has, `mode=solo`;
tab: any or one of that mode's, `tab=N`, the game's tab number, the list
following the mode; an empty one: any), then the boards. With neither
parameter, levels and episodes show solo's SI tab (125 levels, 25
episodes: a light first page; the form sends both fields, empty for any),
stories every one (65). The boards are sorted by a click on any column's
header and paged in the browser (`[web] search_page` rows a page), by ID
at first:

| Column | |
|---|---|
| ID | the board's id |
| mode, tab | the board's (the tab by its codes' start: `SI`, `CT`); sorted in the game's order |
| code | an episode's or story's links to its page |
| name | levels only, a link to the level's page |
| 0th | the 0th's score (ngine's), a link to the run's page; *none* without a ranked run |
| cleanliness | episodes and stories: the 0th against its levels' 0ths ([the boards' pages](#the-boards-pages)); *unknown* while a level has no 0th; sorted below every value |
| deaths | stories: the 0th's deaths (attempts retried); *unknown* until it is simulated again for them |
| player | the 0th's player, a link to their page |
| scores | the board's `scores` column (ranked runs: non-obsolete, players not blacklisted) |
| gold | the board's `gold` column (schema 9; *unknown* without a readable map) |

The header counts the boards and adds up their scores and gold. One query:
the boards (by mode and tab) joined to their 0th by `board_rank` (board,
`rank` = 0; with a tie at 0th, rank 0 is the first, as on the leaderboard)
and its player. Measured on the test database: every level 152 ms (4,690
rows: 1.7 MB, 186 kB gzipped), solo levels 45 ms, every episode 13 ms,
every story 4 ms.

The cleanliness is not stored: the level 0ths of the boards listed are
summed by `level_id DIV 5` (or 25) in one query, a covering range scan of
`ranking_rank` at `rank` = 0 (a row per level whatever the runs: 3.5 ms
for all 4,690). Every episode's list takes 22 ms with it (13 ms before),
every story's 7 ms, an episode's or story's page 5 ms.

## A run's page

`/score/level/N` (and `episode`, `story`, `userlevel`): the run with
replay id N (levels and userlevels share replay ids, hence the type in the
path; an unfolded run by its made id). The score in leaderboards and in
the scores function links here. Two boxes in the middle:

| Box | |
|---|---|
| the run | ID, the board (a link: code and name), mode, *part of* (an unfolded run: its parent run, a link), player (a link), rank (or why none: obsolete, blacklisted, not simulated, the simulation failed), score (ngine's, with its version and model), the server's score, frames, gold, archived, the downloads |
| the run (episodes, stories) | as above, without the mode (the code has it), ngine's score and the server's on one row; then *level scores* (each level's as a level run with the same play: what unfolding scores, a story's from its winning attempt; `-` a level not won) and *splits* (the clock at each level's end), one line each, a level's code on hover; a story's *deaths* (attempts retried). Until a run is simulated again for them (schema 11: the pipeline does it while idle, or `scores simulate`), they say so |
| Replay analysis | the replay's inputs as runs of equal keys ([below](#the-replay-analysis)) |

The downloads:

- **replay** (`/score/T/N/replay`, `T-N.replay`): the replay as the server
  sent it and the database keeps it, zlib-compressed. ngine reads it
  (`--replay`), and nclone. An unfolded run has none of its own: the page
  links its parent's.
- **attract** (`/score/level/N/attract`, levels and userlevels): an attract
  file, which the game's main menu plays in the background. It is u32 the
  level block's size, u32 the replay's, the level block (the map, as
  `map_data` inflated), the level replay (src/game/AttractMode.h in the
  reconstruction). Its name is the game's: the level's id `& 0x7fff`
  (writeAttractModeFiles). Put it in the profile's `attract` folder. The
  replay's type byte is set to 0 (a level's, as the game writes its own;
  `Replay::deserialize` ignores it anyway). An unfolded run from an
  episode has one too: its level's part of the episode replay is a level
  replay. One from a story has none (its part holds the attempts before
  the one that won). Offered only when the map is in the database.

### The replay analysis

A row each time the inputs change: start and end frame (from 1, the end
inclusive), length in frames, the input as the community writes it (`L`,
`R`, `J` held, in that order: `RJ` right and jump, `-` nothing; left and
right together is `LR`), then a column per key, L, J and R, a tick when
held and a cross (dimmed) when not. An input byte's bits are 1 jump,
2 right, 4 left (Ninja::think; with both held, left wins there); higher
bits are ignored.

An episode's replay holds 5 level replays and a story's 25: a *level*
column names each (a link), its frames from 1 again. Coop has two
players: a *player* column (1, 2). The table pages and sorts in the
browser, as the search's results do (a click on a header; `[web]
search_page` rows a page): by length, the longest holds first.

The replay's layout, inflated (ngine's README, the reconstruction's
Replay.cpp and TempReplayData.h): a level's is a serialized `Replay`
(u8 type, u32 its size, u32 version 1, u32 frames, u32, u32 mode, u32,
u8 a bit per player recorded, a u32 id per player, then a byte per frame
per player); an episode's is u32 `0xffc0038e`, five u32 sizes, the five
level replays; a story's u32 `0xff3800ce`, u32 the level replays' bytes,
25 u32 sizes, the 25. A replay that does not read says why in place of
the table.

Measured on the test database: 1,600 stored replays (the newest 400 of
each type) read with this layout by an independent reader. The frames
equal ngine's `frame_count` on all but 5, which are runs ngine did not see
win (`score` NULL: it counts up to the death). Pages, warm: a level's
3 ms (33 kB), a coop episode's 9-10 ms (326 kB; 19 kB gzipped), a story's
21-22 ms (858 kB, 2,546 rows; 46 kB gzipped).

## A player's page

Three boxes in the middle:

| Box | |
|---|---|
| Player | ID (signed, as the server means it: 4294967295 is -1), name ("not seen yet" for an id only the scores name), *blacklisted since* when they are, userlevels (a link: the search of their maps, `/search?in=userlevels&author=N`), vanilla scores (their best runs, then by type a link to the scores function's list of them, `/scores?type=level&player=N&obsolete=0` and the episodes' and stories', with `&blacklisted=1` for a blacklisted player; the levels' as *N + M unfolded*), userlevel scores |
| Highscoring | the official campaign's runs: 0th, top 5, 10, 20, 50, 100, 500, 1000, all (every ranked run), points, average rank; in columns by mode: solo (levels, episodes, all), coop (levels, episodes, all), hardcore (stories) |
| Mapping | maps (a link to them in the search, as the Player box's userlevels), first and last (name, a link, and the date), most favved (and its favs; the first published of those with the most), favs, average favs |

The score counts are the player's runs not obsolete (their best on each
board), ranked or not; the tops, *all* and the average count ranked ones (a
blacklisted player's runs have no rank, nor a run ngine could not score,
so *all* can be below the vanilla scores). The scores function lists the
runs sent to the server: a level's best that was unfolded from an episode
or story run (an id from 2^32) is not among them, so the levels' link
counts the others and the unfolded follow it, off `player_best_by_board`
(which holds the id). Points: 20 for a 0th, 19 for a
1st, down to 1 for a 19th. First and last go by id, the order the server
published them in.

### Its queries

Each figure is one aggregate over an index, so its cost follows what the
player has (best runs, maps), not the size of the tables:

- a scores table in a mode: `COUNT`, the eight tops as `SUM(rank < N)`,
  points as `SUM(IF(rank < 20, 20 - rank, 0))` (`rank` is unsigned:
  `20 - rank` alone overflows) and `SUM(rank)`, over `player_id = N AND
  obsolete = 0 AND board BETWEEN first AND last` of `player_best_by_board`
  (`player_id`, `obsolete`, board, `rank`): a covering range, no row read.
  A mode's boards are a run of ids (solo levels 0-3649, coop 4200-7949;
  solo episodes 0-599, coop 840-1589), read from the boards with `MIN` and
  `MAX` and checked to hold no other mode's (else `board IN (SELECT ...)`,
  which nothing in the game's boards needs). Five queries (solo and coop
  levels and episodes, stories) and the campaign's sum in C++. Userlevel
  runs: a `COUNT` over the same index.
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

Schema 8 (0.14.0) swaps `player_best` for `player_best_by_board`, with the
board's id before the rank, for the modes' ranges (`apipp upgrade`: 3 s on
the test database). Measured as above: the synthetic player's solo levels
26-70 ms and coop 18-46 ms, against 50-60 ms for the old single query;
grouping by mode with `CASE` over `player_best` instead read the rows:
150-300 ms. Whole pages since: 12-15 ms the synthetic player's, 12 ms the
test database's most runs.

Whole pages (end to end, warm, 0.11.0): 8-26 ms. The cost: one more index to keep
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
"set" button does. A cookie naming no palette is ignored. The box's
second line is the [decor](#the-decor): none, static or dynamic, in the
cookie `decor` the same way (dynamic, the default, as no cookie).

## The decor

A few of the game's entities on the pages, drawn from `web/sprites.svg`
(a community sprite sheet, built in): a piece of gold between the top
bar's links and between the Links box's; a floor guard standing on the
bar; a zap drone inside the [frame](#the-frame) (none without it), which
gets a lane of one tile inside it (the body's padding, 24 px); a
deathball. They are one tile each as in a level, a game unit a pixel (the
bar and the frame are a tile thick), and never take the pointer.

The sheet's sprites are `<g id="...">` groups in its `<defs>`, coloured
through CSS variables that its `:root` sets (vasquez's colours). The pages
allow no inline styles (the `Content-Security-Policy`), so `web/decor.h`
turns each sprite's `style` attributes into classes (`d0`, `d1`, ...: a
class a distinct style) and the theme (`/theme.css`) gets the rules, and
the variables: those the game has in its palettes from the visitor's
palette, the others as the sheet sets them. Each of those below is the
sheet's own colour in the game's vasquez:

| Variables | Swatch | Indexes |
|---|---|---|
| `--tiles-interior`, `--tiles-exterior`, `--tiles-background` | BACKGROUND | 0, 1, 2 |
| `--mine-exterior`, `--mine-interior` | ENTITY_MINE | 0, 1 |
| `--gold-interior`, `--gold-exterior`, `--gold-shine` | ENTITY_GOLD | 0, 1, 2 |
| `--zap-drone-interior`, `--zap-drone-exterior` | ENTITY_DRONE_ZAP | 0, 1 |
| `--chaser-drone-interior`, `--chaser-drone-exterior` | ENTITY_DRONE_CHASER | 0, 1 |
| `--floorguard-interior`, `--floorguard-eye` | ENTITY_FLOOR_GUARD | 0, 1 |
| `--deathball-inner`, `--deathball-middle`, `--deathball-outer` | ENTITY_BAT (the deathball) | 0, 1, 2 |

(`apipp_tests --palette NAME` lists a palette's every colour.)

*Dynamic* (the default): site.js moves them as the game does (the
reconstruction's `src/physics/entities`; 60 ticks a second; the animation
rates from the game's `npp.vars`):

| Entity | Here | In the game |
|---|---|---|
| floor guard | waits 1.5-7 s (1-4 s at first), then charges 2-7 tiles left or right (within the bar) at 24/7 px a tick and stops dead; its eye, a capsule, stretches where it goes | `EntityFloorGuard`: charges at a ninja level with it, stops at a wall; the eye at `anim_floor_guard_eye_move_rate` (16/s), back at half |
| zap drone | 8/7 px a tick along the lane, the frame always on the same side, clockwise or not (at random), from a random place; at a corner the rest of its step goes the new way; its body turns at 12/s towards its heading | `EntityDroneZap`, a drone that turns one way first (`DRONE_MOVELIST`); `updateTurn` at `anim_drone_turn_rate` |
| deathball | after the pointer: 0.04 px a tick² towards it, speed eased towards 0.85 (it settles at 1.21 while steering), 0.95 a tick slower without one (the pointer out of the window); it stays inside the frame (the body's padding box: the pointer on the frame or past it draws it to the edge), bouncing off it (twice as hard above 1.35 a tick); its rings spin faster the nearer it is | `EntityBat`, after the nearest ninja, off the level's tiles; `anim_bat_mid_rot_rate` 3.25, `anim_bat_out_rot_rate` -5.3333 |

*Static*: the same, placed at random (the deathball on the page's first
screen) and left there. *None*: no decor, the pages as before 0.21.0.
Without the script, the floor guard and the drone stay at their start
(the left ends) and the deathball is not shown.

## The frame

`[web] frame` (on by default): a frame of tiles around the pages, in the
tiles' colour (`solid`, outlined with `border`), as thick as the top bar
(one tile, 24 px; half on screens under 500 px). It is the body's border,
and the body is positioned: the decor's drone goes round inside it.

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
in the folder itself). Without them the pages use Verdana (or the
browser's sans-serif).

The icon is API++'s own, `web/favicon.ico`, built in (`/favicon.ico`).

## Requests

GET and HEAD. Gzip when the browser asks (a home page: 3 kB, 1 kB packed).
Headers: `X-Content-Type-Options: nosniff`, a `Content-Security-Policy`
allowing only the site's own files (no inline scripts or styles), `Referrer-Policy`. Pages are
`no-cache`; fonts a week, the icon a day. `[web] threads` (8) requests at
once; idle connections close after 5 s. DEBUG logs every request (method,
path, status, size, the visitor's address).

## The spreads

The bar's *spreads*: the boards of one type by the spread of their scores
between two ranks, largest or smallest first. The form:

| Field | Parameter | |
|---|---|---|
| type | `type=level\|episode\|story` | one type (no "any": spreads of different types do not compare); levels at first |
| mode | `mode=solo\|coop\|race` | empty: any; solo at first; the list follows the type (stories: solo) |
| tab | `tab=N` | empty: any (at first); the list follows the type and mode |
| ranks | `rank_min=A&rank_max=B` | A below B; 0th to 1st at first |
| ties | `ties=1` | by tied rank (`tied_rank`, as the rankings with ties); without at first |
| order | `order=largest\|smallest` | largest at first |

With none of these parameters, the defaults. A board's spread is its best
score ranked from A to B minus its worst (inne's `MAX - MIN`), in seconds
as the scores are. A board with fewer runs than B gives the spread to its
last ranked run (0th to 99th on a 50-run board: 0th to 49th); a board
with fewer than two runs in the range has none and is left out (the
header counts them). With ties, the range is of tied ranks: a tie at 0th
of five runs puts all five at 0 and the next at 5, so 0th to 1st is the
tie's spread, 0.

The list: # (the place in the order, from 0), mode, tab, code, name
(levels; else the code links), spread (its tooltip: the best and worst
scores, their ranks, the runs counted). Equal spreads go by board id.
Paged as the rankings are: the page has a block of 100, site.js asks
`/spreads/block` for the others; kept `[web] rankings_refresh` seconds
like a ranking (at most 32).

Computed by streaming the runs in the range off `ranking_rank` (`rank`,
board, ..., `score`) or, with ties, `ranking_tied_score` (`tied_rank`,
board, `player_id`, `score`; schema 10, in place of `ranking_tied`: an
index range scan on it needed the rows for the score), the boards
selected as the rankings select them, and keeping each board's best and
worst here. Measured: on the test database every query 5-62 ms (all
3,345 levels with runs, 0th to 999th, with ties: 60 ms); on the scratch
database, 204,688 ranked runs with ties (0th to 999,999th) 94 ms; a kept
list 4-6 ms. In MySQL, `GROUP BY` over the same ranges took 0.6 s
(without ties) and 3.7 s (with ties, before schema 10) on the test
database.

## The maxes

The bar's *maxes*, after the spreads: the boards whose 0th is tied by at
least `[web] maxes_min_ties` runs (2 by default; docs/config.md), the most
ties first (equal counts by board id). The
community calls them maxes: so many runs at one score suggest it is the
most there is. The form:

| Field | Parameter | |
|---|---|---|
| type | `type=level\|episode\|story\|userlevel` | one type; levels at first |
| mode | `mode=solo\|coop\|race` | empty: any; solo at first; the list follows the type |
| tab | `tab=N` | empty: any (at first); none for userlevels (the list is off, a tab sent is left out) |
| player | `player=ID` | only the maxes they have not tied (no run of theirs at the 0th's score); signed as the server's (`-1`); none at first |

The list: # (the place, from 0), ID, mode, tab and code (the campaign's),
name (levels' and userlevels'; an episode's or story's code links
instead), ties (its tooltip: the 0th's score). A player not in the
database gets a message (404). Paged as the spreads are (a block of 100,
`/maxes/block`), kept `[web] rankings_refresh` seconds like them.

The ties are tied ranks: runs at `tied_rank` 0, the ranked runs at the
board's best score (a blacklisted player's runs have no rank). One
`GROUP BY` board over the range `tied_rank = 0` of `ranking_tied_score`
(`tied_rank`, board, `player_id`, `score`: the index alone, the player's
too as `SUM(player_id = N) = 0`), the boards selected as the rankings
select them, `HAVING COUNT(*) >= N` (the setting); then the boards' fields, a thousand
a query. On the test database: 216 level maxes (the most 40 ties), 2
episodes, no story, 4 userlevels; a page 50-180 ms.

## The players

The bar's *players*: every archived player (a row of `players`, 39,538 on
the test database; those seen only as a map's author or a blacklist entry
too): ID (signed, as on their page: the server's -1, the author of maps
with none, not 4294967295), name (a link to their page; *player N* until seen), scores
(their vanilla scores, as on their page; a link to their best runs in the
scores function, `/scores?player=N&obsolete=0`, levels first, the others
by its type), userlevel scores (the scores function has no userlevels: no
link, as on their page), maps (a link to their maps in the search,
`/search?in=userlevels&author=N`), first seen and last seen (their
earliest and latest archived run's or map's time, userlevel runs'
included; *never* with neither). A count of 0 links nowhere. The header counts them. By ID at first, the
newest first; a column's header sorts by it (`?sort=id|name|scores|userlevel_scores|maps|first|last`,
`&order=asc|desc`; a click on the current one turns the order; name at
first ascending, the others descending); equal values go by ID the same
way (the IDs signed: -1 last by ID, descending). Paged as the rankings are: the page has a block of 100, site.js asks
`/players/block` for the others; `?from=N` starts at place N.

The figures are kept on the players' rows ([database.md](database.md#players)),
so a block is one `ORDER BY ... LIMIT 100 OFFSET N` over the 40,000 rows.
Measured on the test database, every block of every sort against the
same SQL: the first page 5-27 ms (101 ms cold), blocks 4-25 ms by ID (the
primary key) and 23-70 ms by the others (a sort of the table each time).
Indexes on the four columns (tried) made the first pages 8-9 ms but the
deep blocks no faster (an offset still walks the index), so there are
none. Sorting by the signed ID costs the primary key's order: blocks by
ID 28-59 ms since 0.22.0.

## The userlevels

The bar's *userlevels*: every published userlevel the database has (a row
of `userlevels`, 125,175 on the test database): ID, mode, name (a link to
its page), author (a link to their maps in the search,
`/search?in=userlevels&author=N`; *player N* until seen), favs, scores
(the runs on its board, as its page counts them), gold (the most on its
map; `-` without its map) and date (published). The header counts them.
By ID at first, the newest first; the headers sort as the players' do
(`?sort=id|mode|name|author|favs|scores|gold|date&order=asc|desc`; mode,
name and author at first ascending, the others descending; by author,
their names, those not seen yet last), equal values by ID. Paged the
same way (`/userlevels/block`).

A sort of the 125,000 rows takes 0.1-0.5 s (by author, a join with
`players`), too long for each block: the server keeps each order's ids
(`web::UserlevelOrder`, 0.5 MB) `[web] rankings_refresh` seconds, as a
ranking, and a block is a slice of them read by primary key. Measured on
the test database, all 1,252 blocks of each of 11 orders against the
same SQL: the first page 44-237 ms (the order read), every block after 2-4
ms. A map published meanwhile shows when the order is read again.
## Checked (0.24.0, 2027-01-02)

`[web] maxes_min_ties`: the title says it ("with 5 or more ties"), the
kept lists are keyed by it (a live change computes them again), the
block's link does not carry it. 827 checks, both OSes.

## Checked (0.23.0, 2027-01-02)

The maxes of 11 queries (levels by mode, by tab, with the player with the
most ties for 0th; every mode's; episodes; stories; userlevels, by mode
and with a player), every block, equal to SQL that does not use
`tied_rank`: for each board, the ranked runs at its best ranked score
(and none of the player's among them). In Chrome: 216 level maxes paged
to the last block (201-216, all 2 ties), the form's type to userlevels
(the modes kept, the tab list off) and back. No console message.

## Checked (0.22.0, 2027-01-02)

The userlevels: every order as above, row by row; in Chrome, the headers,
the links, six *next*s into fetched blocks, the author sort. The
deathball: the pointer at the window's bottom-left corner, outside the
frame: it came to rest at (8, 828) in the body's 1232 x 836 padding box,
its radius off both walls; then on to the pointer at the top right. The
player 4294967295's page: ID -1, maps linking to their 256 maps; the
players by ID ascending start at -1. No console message.

## Checked (0.21.0, 2027-01-02)

The test database upgraded to schema 13 (7 s). Every player's five
figures equal independent SQL over the four scores tables and
`userlevels` (39,538 players, 30,673 with runs or maps; 1,690,727 vanilla
scores, 5,149 userlevel scores, 125,175 maps). 14,961 players are now
first seen before the archive began (a map of theirs). `apipp_tests
--players-check` on the scratch database: 7 of 7, with a map (its time
the first seen) and a userlevel run.

The decor in Chrome (1400 x 900), no console message (no CSP refusal):
dynamic, the floor guard charged 4, 5 and 3 tiles and its eye stretched
right while it did; the drone went down the lane 12 px inside the frame
at 69 px/s (8/7 a tick), turned at the corner and on along the bottom
(anticlockwise); the deathball went for the pointer at 73 px/s (the
game's 1.21 a tick) and circled it, its rings turning faster as it
neared. Static: nothing moved in 2 s. The classic palette: the floor
guard, its eye and the gold in classic's colours. None: no sprite, no
gold. The players list sorted by maps, its links.

## Checked (0.20.0, 2027-01-02)

The test database upgraded to schema 12 (5 s). Every player's
`vanilla_scores`, `first_seen` and `last_seen` equal independent SQL over
the four scores tables (39,538 players, 17,272 with runs, 1,690,727
vanilla scores). `apipp_tests --players-check` (a scratch database only:
its name on the command line must be the config's) archives runs through
`scores::Keeper`: a new board counts one, a second run on it none, the
times widen, a new player gets 1 and the run's time; then it takes them
away. On the scratch database (schema 10 to 12): all five checks pass.

The list: all seven sorts tried page by page equal `ORDER BY` in SQL
(39,538 rows each). In Chrome: 1-20 of 39,538; six *next*s into fetched
blocks (121-140, `?from=120`); *last* (39,521-39,538); the *scores* header
(`?sort=scores&order=desc`, the mark on it). The player pages of the three
with the most runs: each link's count equals what the scores function
counts for it (levels 2,659, 2,598 and 1,932 beside 502, 240 and 917
unfolded).

## Checked (0.19.0, 2027-01-01)

The test database upgraded to schema 11, then `scores simulate` for the
episodes (12,180 runs, 18 min) and stories (1,309 runs, 24.5 min), ngine
0.6.0 as before. Every episode and story run and every unfolded level run
kept its score, frames, gold, rank and engine. Against the new fields:

- every win has all its levels (5 or 25), each won, the last split equal
  to the run's score;
- 52,746 part scores equal the unfolded level runs' scores;
- episodes: all 60,275 won levels' scores equal 90 s plus the clock's
  change over them;
- stories (9,601 deaths in 909 runs): every run with deaths has a level
  off the clock (a failed attempt's ticks count on the clock, not in the
  level's score), and 394 of the 395 without have none. The one left had
  the clock run out in two levels (a story's clock stops at 0): each ended
  at exactly its gold, 12 and 21 pieces.

The pages: a story run's and an episode run's rows; a story's leaderboard
with *deaths*; the stories list with the 0th's.

## Checked (0.18.0, 2027-01-01)

The cleanliness of all 880 episodes (611 with a value, 269 with no 0th)
and 65 stories on the test database against SQL written apart (the
levels through `episode_id` and `story_id`, not the id ranges), and on 14
of their pages; Chrome sorting the column both ways. *random*: 3,000
level picks by mode as the levels are (46.4 / 24.1 / 29.5% against 47.2
/ 24.1 / 28.7%); the button with the box empty for each kind (*go* still
needs a text).

## Checked (0.17.0, 2026-12-31)

Twelve spreads on the test database against SQL (`MAX - MIN` grouped by
board, `HAVING COUNT(*) >= 2`, ordered by the spread and id), every row
through all the blocks: the defaults, 0th to 19th with and without ties,
0th to 999th of every mode both ways, coop's CT from 5th to 9th, race
(none with two runs), episodes, stories, coop stories (none); six on the
scratch database. In Chrome: the type refilling the mode and tab lists,
a query sent and kept in the form, the last page, a page from place 1000
and the next one. The campaign lists' new defaults (solo SI for levels
and episodes, every story) and an emptied mode sent.

## Checked (0.16.0, 2026-12-31)

Ten lists on the test database (every level, solo, coop's CT, race, the
? tab, every episode, solo S episodes, every story, SU stories, and coop's
? tab, which has none) against SQL, row by row: id, mode, tab, code, the
0th's run, score and player, scores, gold. In Chrome: every column sorted
both ways over all 4,690 levels; the tab list following the mode; a query
sent and an emptied one; the headers keeping their alignment through the
sorting (site.js marked the sorted column by replacing a header's
classes, which dropped the analysis's alignment since 0.14.0).

## Checked (0.15.0, 2026-12-31)

Against rankings computed apart (SQL joining the boards tables for the
selection, the sums in Python), every place of 14 rankings on the test
database the same, players and values: 0th count of solo levels and
episodes, top 20 count, every rank with ties (coop levels), userlevels'
0ths with ties, 5th and below (solo and hardcore, SI and SU), gold (SI
levels; all), points (with ties; solo), average rank (the default
minimum; 5 runs with ties, S and C tabs), total score (hardcore, SI,
race userlevels: none); and on the scratch database two rankings of
199,999 players. The yardsticks as their own SQL gives them. In Chrome:
the form's rows following the kind, a query sent and shown, the last page
and page 5,000 of 199,999 players, a page opened at place 150,000.

## Checked (0.14.0, 2026-12-31)

On the test database (`--serve`, 127.0.0.1) against an independent reader
in Python, a run of each kind (a level's, a coop episode's, a story's, a
userlevel's, unfolded from an episode and from a story, one with no
replay):

- the analysis's rows equal the reader's count of input runs (77, 866,
  2,546, 26, 237, 126, 0);
- the replay downloads are the stored bytes;
- the attract files: named the level's id `& 0x7fff`, laid out as above,
  and ngine (`--attract`) plays each to the database's frames and score
  (1,354 frames 115.450, 523 frames 81.300, 4,317 frames 46.067); none for
  the story's part, a 404 there.

Headless Chrome: the story's 2,546 rows paged 20 at a time, sorted by
length (longest 152 frames first, the table's maximum); the coop
episode's level and player columns; the leaderboard's and the scores
function's scores linking to their runs' pages; the player's table by
mode.

## Checked (0.13.0, 2026-12-31)

- Headless Chrome on the scratch database: prev and next 5 px from the
  title row's right on titles of 11 to 36 characters; across a gap
  between tabs (level 124 to 600); dimmed at the first level and episode
  and the last level. The three latest-highscores boxes in order. The
  icon served built in.
- Unit tests: the boxes by type (one left out at 0 rows), the neighbours'
  links, the icon's route, `latest_scores`' message.

## Checked (0.12.0, 2026-12-31)

- The scores function on the test database (`apipp_tests --serve`), 16
  filter sets (each type; modes, tabs, rank ranges, players, obsolete and
  blacklisted in or out), against SQL written apart (the boards joined
  for mode and tab, `parent_type IS NULL` for unfolded runs, the
  blacklist by LEFT JOIN): the first page's ids, the next block's by
  cursor against `OFFSET 100`, the block before that one by `after` equal
  to the first, and the counts. All equal. Refused: stories in co-op,
  episodes in a secret tab, race, a range ending before it starts, a
  block far down with no cursor.
- In headless Chrome on the scratch database (synthetic players; one
  blacklisted for the test, its board re-ranked): a list of 246,890 runs
  shown as "10,000+", jumped to page 100, then next past the cap by
  cursor, a far jump moved to the nearest reachable page, a reload deep
  down (`?from=10200&before=...`) back to the same runs, first; obsolete
  runs faded (opacity 0.5), a blacklisted player's struck through with a
  dash and its tooltip, left out by default; the form's tab list
  following the type (stories: SI, S, SL, SU; none in co-op) and only
  non-defaults sent.
- Unit tests: the parameters (defaults, the last value winning, refusals),
  the query string, the rows (rank, code link, the three dashes), the
  pager's links by cursor, the form, the blocks; the routes without a
  database; the player's scores' redirect.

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
