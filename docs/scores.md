# Scores and replays

Schema version 2 adds the leaderboards: four scores tables, three replays
tables, and the logic that keeps them consistent. This page describes what
happens to a run. The columns are in [database.md](database.md).

## A new run

A run is a replay id not seen before on a board (a level, episode, story or
userlevel). What `scores fetch` does with each board, and what the monitor
will do later:

1. **Archive** (one transaction): the player (`players`, with their name;
   `get_scores` answers carry whole names), the score (`og_score` is the
   server's, `timestamp` is now), and the replay (`*_replays`). A replay
   that cannot be downloaded leaves the score without one. The next fetch of
   that board tries the download again.
2. **Simulate** with ngine. Every run of the board that has a replay and no
   `engine` goes in one ngine call per 100 runs. The map is the board's
   levels from `map_data`, in order.
   - **A win** sets `score`, `frame_count`, `gold_count` and `engine`; an
     episode or story run also `splits` and `part_scores` (a story's
     `deaths` too: [database.md](database.md)), whatever its end.
   - **A death or an unfinished run** sets `frame_count`, `gold_count` and
     `engine`, and leaves `score` NULL. A replay ngine cannot read or play
     also leaves `score` NULL. `engine` set with `score` NULL means the run
     was simulated and failed.
   - **ngine not running, or a map missing,** changes nothing. The runs stay
     unsimulated and are retried later.
3. **Unfold** a won episode or story run into level runs (below).
4. **Bring the board up to date** (still in step 2's transaction):
   - **bests:** `obsolete` marks every run of a player but their best;
   - **ranks:** `rank` and `tied_rank` are recomputed;
   - **count:** the board's `scores` is updated.

   The levels that got unfolded runs are updated the same way.

`engine` is `ngine <version> <physics model>`, such as `ngine 0.6.0
2026-x86`. Scores are kept in 60ths of a second. `og_score` is the
server's integer (the time × 1000) × 60 / 1000, rounded. ngine's time (to
the millisecond) × 60 is rounded the same way.

## Bests, ranks, counts

For one board:

- **obsolete:** a player's runs sorted by their effective score, highest
  first. That is ngine's `score` once a run is simulated (NULL when it did
  not win), else the server's `og_score` (a run not simulated yet, or an
  archived one without a replay). Runs with none come last. Among equal
  ones, a run with a `score` comes first, then the lower id. Every run but
  the first is obsolete, so exactly one run per player and board is not.
  When that one has no `score`, the player is not ranked on the board:
  their best is a time ngine has not checked.
- **rank:** the runs that are not obsolete, have a score, and whose player is
  not blacklisted. They are sorted by `score` (descending) then id
  (ascending), and numbered from 0. `tied_rank` is the same, except that
  equal scores share the lowest rank and the next score skips: 0, 0, 0, 3.
  Every other run has NULL in both.
- **scores** (in `levels`, `episodes`, `stories`, `userlevels`): the number
  of ranked runs.

Blacklisting a player (or `blacklist --remove`) re-ranks every board they
have runs on. `scores refresh` recomputes boards from their runs.

## Unfolded level runs

Players rarely submit the level runs inside their episode and story runs.
The game's option for that is off by default. So each level an episode or
story run won becomes a candidate level run:

- **Episode:** the level's ticks and gold, as ngine's split gives them.
- **Story:** the winning attempt only (the story's clock runs over the
  retries; a level run is one attempt). That is the split's
  `attempt_frames` and its gold. RECON: this assumes that a story's level
  restarts from scratch after a death, so the last attempt plays like a
  level run.

Its score is what the level's clock gives for that play:
`5400 − (frames − 1) + 120 × gold`. That is 90 s, one 60th per tick except
the winning one, and 2 s per gold piece. Every one of the 97 level runs won
on levels 0–4 matches this formula exactly. For episodes it is also checked
against the episode's clock (a logged warning if not). A level the run
finished with no time left as a level run (score ≤ 0) is skipped.

The candidate goes into `level_scores` only if it beats the player's best
level run there (by the effective score above), or the player has none.
It is also stored when it ties a best that has no `score` of its own: then
it is the same time, checked.

A stored unfolded run gets `parent_type` 1 (episode) or 2 (story),
`parent_id` (the parent's replay id), the parent's `timestamp`, and
`og_score` NULL. It has no replay of its own: the parent's holds it. Once
stored, re-simulating the parent updates it.

Unfolded runs have no replay id, so their `id` is made:
`parent_type × 10^12 + parent_id × 100 + level index` (0–4 or 0–24).
These ids are above every replay id, which are 32-bit. One consequence:
when an unfolded run ties a level run, the level run ranks first, whichever
came first.

**Order:** `scores simulate` does levels and userlevels first, then
episodes, then stories. An unfolded run is then only stored when it beats
level runs that are already simulated. Done the other way round, the result
is the same, except that some unfolded runs would be stored and later
made obsolete by the level run.

Not handled yet:
- When a re-simulation of the parent no longer wins (a new ngine), its
  unfolded runs stay as they were.
- When a level run that was not simulated yet turns out better, an unfolded
  run stored before it stays, as an obsolete run.

## Commands

| Command | |
|---|---|
| `scores fetch --board B --id N [--to M] [--no-simulate]` | Fetches boards N to M from the server: the global top 20, the new runs, their replays and players, then simulates and updates each board. |
| `scores simulate [--board B [--id N]] [--redo]` | Simulates the runs with a replay and no `engine` (episodes and stories: or no `splits`, as after the upgrade to schema 11: on the test database 18 min for 12,180 episode runs, 24.5 min for 1,309 story runs; the pipeline does the same while idle). `--redo` does every run with a replay (after an ngine update, say). |
| `scores refresh [--board B [--id N]]` | Recomputes the bests, ranks and counts from the stored scores. |
| `scores status` | A summary: per board type, the runs, replays, simulated, scored and failed runs, how ngine's scores compare with the server's, obsolete and ranked runs; the unfolded runs, engines, replay sizes, boards, players and seeds; `start`'s cursors and the orphan replays. |
| `seed scores --fixture FILE` | Adds an archive's runs and replays (docs/fixtures.md). It does not simulate them: `scores simulate` does that afterwards. |
| `blacklist --id N [--reason TEXT]`, `blacklist --id N --remove` | Then re-ranks the player's boards. |

B is `level`, `episode`, `story` or `userlevel`. ngine is `[general] ngine`
in the config. It runs from a temporary folder of its own, removed
afterwards.

## Checked (2026-12-27, the live server)

- **Levels 0–4** (the top 20 of each, 100 runs): 94 runs give the server's
  score.
  - 3 runs have a server score near 499.97 s, which a 90 s level cannot
    give. ngine scores them 32.6 s, 101.4 s and 76.4 s, and they ranked
    18–19. All three are one player's. That player's episode 0 run, below,
    then unfolded better level runs on those three levels, which made the
    hacked runs obsolete.
  - 3 runs end without a win: 2 deaths and 1 unfinished, with server scores
    of 119.0 s, 179.9 s and 117.7 s. They are left off the boards.
- **Episode 0:** 20 runs.
  - One run's server score is 448 s and ngine's 206.5 s; its unfolded
    levels are ngine's play.
  - 56 level runs were unfolded, of which 51 are a player's best.
  - The 5 episodes unfolded in full have scores equal to the sum of their
    level runs less 4 × 90 s.
- **Story 0:** 19 of 20 runs win; one with a server score of 793 s never
  finishes. 434 level runs were unfolded.
- After these, levels 0–4 have 36–45 ranked runs, more than episode 0's 20.
- **A userlevel** (the most ++'d): all 20 runs give the server's score.
- **Repeats:** a second fetch, `simulate`, `simulate --redo` and `refresh`
  left every count and sum the same.
- **Synthetic boards:** ties, an older run among equals, an unsimulated run,
  a blacklisted player, and blacklisting then un-blacklisting a ranked
  player.

## Checked (2026-12-28, the archive)

The test database seeded from the 2026-12-28 archive (docs/fixtures.md),
then `scores simulate` over every run with a replay: 80,004 runs in 63 min.

| | runs with a replay | won in ngine | ngine = server | ngine > | ngine < | no win |
|---|---|---|---|---|---|---|
| level | 66,677 | 66,562 | 66,436 | 117 | 9 | 115 |
| episode | 12,167 | 12,040 | 12,015 | 0 | 25 | 127 |
| story | 1,300 | 1,295 | 1,294 | 0 | 1 | 5 |

(The 20 userlevel runs of 2026-12-27 and the 100 level runs fetched then are
included.) ngine gives the server's score for 99.8% of the runs it scores.
151 differ by more than a second. ngine scoring higher than the server
happens on levels only.

- **Unfolded:** 52,461 level runs: 30,958 from 9,095 episode runs and
  21,503 from 1,148 story runs. 44,166 are a player's best and ranked.
- **Archived runs without a replay** (1,580,595, mostly below the top 20)
  count as the player's best by their server score. 7,827 of them are
  faster than the player's unfolded run on that level. In 6,717 more, the
  player's level run and unfolded run have exactly the same score: the
  same play, submitted twice, which also checks the unfold formula on real
  data. The unfolded run is the best in those ties.
- **Redo of episodes 0–19,** their unfolded runs deleted first: 1,010 of
  the 1,019 came back with the same scores. The other 9 each had a faster
  run by the same player.
- Exactly one run per player and board is not obsolete, and every board's
  count equals its ranked runs.
