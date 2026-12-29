# Keeping the database up to date: `apipp start`

`apipp start` prints where each task resumes, then shows a prompt while
the work goes on in the background:

| Command | |
|---|---|
| `help` | the commands |
| `quit` (or Ctrl+C) | stop: the request in flight ends, what was fetched is stored, the cursors are saved |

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
| userlevel boards | `get_scores` | every 10 s | every userlevel in id order, round and round; about two weeks per round |
| replays | `get_replay` | every 5 s | each id from 0 up to the highest known, the three types taking turns |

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
