# Keeping the database up to date: `apipp start`

`apipp start` prints where each task resumes, then shows a prompt while
the work goes on in the background:

| Command | |
|---|---|
| `help` | the commands |
| `network` | the server figures, the latest requests and the next ones, redrawn in place ([below](#the-network-report)); any key returns to the prompt |
| `config [NAME [VALUE] \| NAME --reset]` | the settings, or one changed in the config file: the live ones (the intervals, the log's levels, the report's, most of [web]) take effect at once, the others at the next start ([config.md](config.md#the-config-command)) |
| `quit` (or Ctrl+C) | stop: the request in flight ends, what was fetched is stored, the cursors are saved |

`apipp start` also serves the web pages (docs/web.md: `--port N`, `--local`,
`--no-server`).

`apipp start --daemon` starts the same work in a background process and
returns once that process reports it runs (or why it could not: the
database, the lock, the Steam logon). On Linux the process leaves the
terminal's session; SIGTERM, SIGINT or SIGHUP stop it cleanly. On Windows
it is a detached copy of `apipp.exe` with no console; `taskkill /F /PID N`
stops it (not cleanly, but safely: an unfinished batch is rolled back and
fetched again on the next start). Its output goes to the log only.

One `start` per database: a MySQL lock (`GET_LOCK`) held while it runs
refuses a second one. The Steam account must not be used by anything else
meanwhile (a new ticket ends the previous one: docs/config.md).

## The tasks

| Task | Request | Default | |
|---|---|---|---|
| newest userlevels | `query_levels`, each mode's page 0 | every 300 s | new userlevels, new ++ counts and names |
| older userlevels | `query_levels`, one older page per mode | every 3600 s | page 1 up; past the last page, back to 1 |
| campaign boards | `get_scores`, a board's global top 20 | every 20 s | the 4,021 boards with scores: solo levels, solo episodes, co-op levels, co-op episodes, stories (race boards have none); about a day per round |
| userlevel boards | `get_scores` | every 10 s | every userlevel in id order, round and round; about two weeks per round. 1 read in 10 goes to one of the newest 100 userlevels instead, from the newest down ([below](#the-newest-userlevels)) |
| replays | `get_replay` | every 5 s | the replays of runs `get_scores` just archived first ([below](#new-runs-replays-first)), then each id from 0 up to the highest known, the three types taking turns |

The intervals are `[userlevels]` and `[scores]` in the config
(docs/config.md). Each newest and older userlevel task runs per mode (three
requests per interval).

**Cursors** in `metadata` (docs/database.md) make every task resume where
it stopped: the older pages per mode, the next campaign board, the next
userlevel board, the next replay id per type. A cursor is saved after the
answers before it are stored, so a crash only means fetching a few answers
again.

### What each answer does

- **A userlevel page**: new userlevels added with their maps, changed
  fields (title, ++ count) updated, authors' names followed (the 16-byte
  cut names of level lists, docs/database.md). Userlevels are never
  deleted, even when the server no longer lists them.
- **A board's top 20**: names (whole, from the JSON), new players, new runs
  with the server's score (`og_score`) and no replay; a run first seen
  through `get_replay` gets its `og_score`. Then the board's bests, ranks
  and count. The highest replay id in the rows raises the replay task's
  target for that type.
- **A replay**: the 16-byte header names the board and the player. The
  replay is archived without the header; its run is added (with no
  `og_score`) if `get_scores` has not listed it. Then the board's
  unsimulated runs are simulated and the board is brought up to date
  (docs/scores.md: bests, ranks, count, unfolding). An empty answer means
  the server has no replay by that id; nothing is stored.
  - Replays already archived (seeded ones, say) are passed over without a
    request.
  - A replay of a board the database lacks (a userlevel deleted before it
    was ever listed) goes to `orphan_replays`. If the userlevel turns up
    later, its runs are attached and simulated.
  - Level and userlevel replays share one id space (the server's level
    type). Below 0x20000 the ids are for local replays; the sweep still
    starts at 0.

The replay task stops when each type reaches its highest known id, and
resumes when `get_scores` shows a higher one.

### New runs' replays first

The sweep goes up from 0, a replay a turn (17,280 a day at the default
5 s), and the level type's ids are in the millions: a new run's replay
would wait for the sweep for months, its run unsimulated and unranked
meanwhile. So each run a board's top 20 adds goes into a queue, and the
replay task takes from it first: then failed replays due again, then the
sweep. The queue keeps the order the runs came in, each id once, at most
5,000 (more wait for the sweep, which gets them in time); a replay
archived meanwhile (by the sweep, say) is dropped from it unasked. A
request that fails stays first and is asked again at the next turn; one
that fails every try is noted in `failed_replays` like the sweep's, and
the sweep's cursor never moves for these. The queue is saved in
`metadata` (`pipeline_fresh_replays`, `type:id,...`) with the cursors,
when it changed, so a restart asks for the same ones first.

(Rebuilding it at the start from the runs without a replay was the other
way: the runs' `timestamp` has no index, and the query took 5 to 23 s on
the test database's 1.7 million level runs.)

### The newest userlevels

Most runs come in on the newest userlevels, which the round reaches only
every two weeks or so. So 1 read of the userlevel boards in
`[scores] userlevel_newest_every` (10) goes to one of the newest
`userlevel_newest_count` (100), with a cursor of its own: from the
newest down, then from the newest again (new userlevels join at the top
of the window). The round's cursor stays where it was. At the defaults
the newest 100 are read about every 2.8 hours, and the round goes 10%
slower. Both settings take effect at once from start's prompt.

## Scheduling

Requests go out one at a time from one thread, the **fetcher**. The task
due first goes first. A periodic task is due an interval after it was due
before; one that started more than an interval late is due an interval
after that start (no burst to make up for missed turns, after an outage
say).

At **full throttle** (interval 0) a task is due again as soon as its
request ends, so it queues behind every task that fell due meanwhile. A
periodic task waits at most one request per full-throttle task, and two
full-throttle tasks share the rest evenly (unit tests; a live run below).

**Failures:** after a failed request (no answer, an HTTP failure, -1337
after the game's own new ticket, an answer that is not what was asked) the
fetcher pauses for `[server] retry_delay` seconds, doubling for each
failure in a row, up to 5 minutes. The failed item is tried again on the
task's next turn. An item that fails more than `[server] retries` times
while other requests succeed is passed over (logged); during an outage
nothing is passed over. A passed-over replay id is also noted in
`failed_replays` (docs/database.md), since the sweep never comes back to
it: the replay task asks for it again once `[scores]
replay_retry_interval` has passed (a day by default; -1 never), before the
sweep's next id. An answer removes the note; a failed retry is not passed
over again, it just waits another interval.

The fetcher's answers go to a queue (up to 1,000; the fetcher waits when
it is full). The **processor** thread takes them in batches of up to 200:

1. each answer stored in its own transaction (an answer whose statement
   fails is logged and passed over; a lost connection to MySQL stops
   `start`);
2. orphans attached if the batch added userlevels;
3. the boards with new replays simulated, each once, levels before
   episodes and stories (docs/scores.md);
4. the boards with new runs but no new replays re-ranked;
5. the cursors saved.

When the queue is empty, the processor simulates the runs that were left
with a replay and no engine at the start, a board at a time (a seeding
with no simulation, a crash between storing a replay and simulating it).

### Re-ranking: per replay or in batches?

Measured on the test database (1.7 million runs, the 2026-12-28 archive),
MySQL 9.7 on this machine. Re-ranking a board (bests, ranks, count) takes
about 33 µs per run on the board when every row is rewritten. Writing only
the rows that change halves that:

| Board | Runs | Every row rewritten | Changed rows only |
|---|---|---|---|
| level 1 (the largest) | 6,174 | 207 ms | 104 ms |
| level 600 | 5,612 | 180 ms | 80 ms |
| level 1885 (about the median) | 298 | 13 ms | 4.4 ms |
| an empty board | 0 | 0.5 ms | 0.5 ms |

`refreshBoard` now writes changed rows only. Simulating costs more than
ranking: ngine on one level board's 20 replays, about 0.7–0.9 s (one ngine
call: its start, the map, the runs); a story's 20 runs with their 434
unfolded level runs and 26 boards re-ranked, about 3 s.

So once per replay is fine at the default interval (5 s), and at full
throttle (requests of 0.12–0.4 s) the processor batches by itself: it
takes everything fetched while it was busy, and simulates and re-ranks
each board once for the whole batch.

## The log

INFO: start and stop (with a summary), new userlevels, boards with new
runs, a type's highest replay id rising, orphans, rounds completed, items
passed over; a summary every 10 minutes. DEBUG adds one line per request
(its time, and how late it started) and per archived replay. Names never
appear in the log.

DEBUG also has every request sent to the server, from any command, as the
game's request code sent it, without the server's address and the ticket
(`steam_auth`):

```
server: get_replay?app_id=230270&steam_id=…&replay_id=5954713&qt=0: HTTP 200, 153 B in, 655 B out, 115 ms
```

## The server figures

Every request is counted where the game's code makes it (its call of
libcurl's `curl_easy_perform` goes through a counter, src/gameside/traffic.h):
by kind (`query_levels`, `get_scores`, `get_replay`, `login`, other), the
failures (no answer, or an HTTP status other than 200), the bytes each way
(HTTP headers and bodies, as curl counts them; TLS and TCP overhead are not
included) and the time the requests took. Three sets of figures:

- **the database's**, over its life, in `metadata` (`server_requests_<kind>`,
  `server_failed`, `server_bytes_in`, `server_bytes_out`,
  `server_request_ms`, `server_traffic_since`). `start` adds its figures once
  a minute and when it stops; the other commands that make requests
  (`seed userlevels`, `scores fetch`) when they end. A save that fails is
  tried again at the next. `scores status` shows them. The `game` and `get`
  testing tools use no database and are not counted;
- **the session's**, since the process started;
- **the window's**, over the last `[network] rate_window` seconds (300),
  for the rates.

## The network report

`network` at the prompt shows:

```
Server requests       database       session    per second (last 5 min)
  get_scores                35             6         0.430
  get_replay                77            11         0.788
  query_levels              21             6         0.430
  total                    133            23          1.65
  failed                     0             0             0
  received             10.3 MB       3.09 MB      221 kB/s
  sent                 87.0 kB       15.0 kB     1.08 kB/s
  request time         0.149 s       0.186 s       0.186 s
  waiting                                31%           31%  of the time on the server

Since 2026-12-29 00:43:25 UTC (database); 14 s (session, from 2026-12-29 01:17:13 UTC)
Pipeline: idle; 0 answers to store
Replays next: level 5,954,726 of 5,960,940, episode caught up at 7,028,228, story caught up at 680,960

Last requests  (UTC)
  01:17:24.2  get_scores      level 23658                 200     559 B   105 ms
  01:17:24.4  get_replay      level 5954722               200     328 B   104 ms
  ...
Next requests  (estimated)
  01:17:28.1  get_replay      level 5954726               in 0.8 s  replays
  01:17:29.1  get_scores      level 854                   in 1.8 s  campaign boards
  ...
```

- The columns: the database's figures (saved, and counted since the last
  save), the session's, and the rates over the window (or the session,
  while it is younger than the window). `login` and `other` appear once
  they happened.
- **Request time** is the average; **waiting** the share of the time a
  request was out.
- **Pipeline**: the request out (and for how long), a pause after failures,
  the answers waiting to be stored, items passed over.
- **Last requests**: when each started, its brief form (`level 12`, `episode
  3 qt=1`, `story 99` for get_replay's types, `coop page 4`; parameters at
  their usual values left out), the HTTP status, the bytes received, the
  time.
- **Next requests** is an estimate: the scheduler run forward from the
  fetcher's state, each request taking the recent average. A replay id
  shown may turn out archived already (it is then passed over), and a due
  retry of a failed replay shows as one.

On a terminal that shows ANSI escapes it is redrawn in place every
`[network] report_refresh` seconds (1), in color unless `[network] color =
false`, until a key is pressed (while it runs, console log lines are held
back: the log file has them). Elsewhere (stdout a pipe or a file) it is
printed once.

## Checked (0.13.0, 2026-12-31, the live server, the test database)

`start` on apipp_test with the test account for 4 minutes, at short
intervals (campaign and userlevel boards 5 s, replays 1 s) and 1 in 3
userlevel reads among the newest:

- 318 requests (4 failed: one userlevel board the game would not read,
  passed over after 4 tries, as before); 197 new runs, 147 of them from
  boards' top 20, their replays queued; 132 asked for first, the sweep
  having the turns the queue left (64). Of the 197 runs, 182 had their
  replay, were simulated and ranked within the same 4 minutes.
- 14 of the 43 userlevel board reads among the newest 100, from 148041
  down, the round going on from its own cursor; the network report's
  next requests showing them.
- The 15 still queued at the end saved; a restart asked for those 15
  first ("15 waiting" in the plan), then the new ones it found.

## Checked (2026-12-28, the live server, the test database)

- **3 minutes, short intervals** (replays every 1 s, boards every 5 s,
  userlevel pages every 30 and 60 s): 287 requests, none failed; 17 new
  userlevels, 24 changed; 349 new runs on 74 boards; 180 replays asked
  for, 139 archived and simulated (138 won), 41 missing; the level target
  rose from 5,952,399 to 5,958,556 through a campaign board. Every run
  with a replay simulated, every board count right, one non-obsolete run
  per player and board.
- **2.5 minutes, two tasks at full throttle** (replays and userlevel
  boards), the cursors resumed from the first run: 1,159 requests (0.12 s
  each on average), shared 569 / 570; the campaign boards every 20 s and
  the newest pages every 60 s started at most 0.7 s late. One orphan: a
  replay of userlevel 107,754, not in the database.
- **`--daemon` on Windows**: the background process reported its id; a
  second `start --daemon` and a foreground `start` were refused (the
  lock), each with the reason. Left running 14 minutes at the short
  intervals: its 10-minute summary had 929 requests, none failed, 521
  replays archived and simulated, 967 new runs on 240 boards; the race
  and co-op sweeps passed their last pages (13 and 23) and began again.
- **Killed** (`taskkill /F`) between storing a replay and simulating it:
  the next start listed the run as not simulated and simulated it while
  the queue was empty. Afterwards, over the whole database: no run with a
  replay unsimulated, every board count right, one non-obsolete run per
  player and board.
- **Linux** (2026-12-29; WSL's MySQL 8.0.46, a database made from scratch:
  `init`, `seed levels`, the two fixtures, then `start` with every replay
  cursor at 0):
  - the prompt (help, an unknown command, quit); the replay sweep from id
    0 (all missing below the online ids, as expected); while requests
    waited, the seeded runs were simulated (4,297 in 1.4 min, 4,274 the
    server's score);
  - `--daemon`: the process reported its id, was re-parented and is not a
    session leader; a second start, background or not, was refused (the
    lock); SIGTERM stopped it in 2 s, nothing left running;
  - SIGINT and SIGTERM to a foreground `start` whose standard input stays
    open (a supervisor's pipe): it exits in under 2 s. Before 0.5.1 it
    hung at exit (a reader blocked in `std::getline` held stdin's lock;
    the prompt now reads with `poll`/`read`, `ReadFile` on Windows).
- **Failed replays** (0.5.1, Windows): planted notes due now were asked for
  again before the sweep (a replay that exists: archived and simulated; an
  id never used: answered empty; one archived meanwhile: dropped without a
  request), all three removed; notes not yet due stayed. The pass-over
  statement's duplicate-key path was run by hand (counts add up). A real
  failure that exhausts the retries was not provoked live (the server did
  not fail); the pass-over rule itself is unit-tested.
- **The network report and the figures** (0.6.0): on Linux in a
  pseudo-terminal (`script`), redrawn in place each second (6 frames in
  5.5 s) until a key, then the prompt again; on Windows with stdout a pipe,
  printed once. Every request in the debug log (109 in 75 s, none with
  `steam_auth`); the figures in `metadata` after a minute, matching the
  requests made. The forecast of five requests matched the log: the same
  requests in the same order, each starting within 0.1 s of its estimate.
  Not checked: the redraw and the key in a real Windows console (only a
  pipe could be driven here).
