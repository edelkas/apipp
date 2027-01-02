# The database

MySQL 8.0.19 or later (the seeding uses row aliases in `INSERT ... ON
DUPLICATE KEY UPDATE`; tested with MySQL 9.7). `apipp init` creates the
database (utf8mb4) and the tables below. The schema's version is kept in
`metadata` (`schema_version`). `apipp upgrade` takes an older database to
this build's version, one step at a time (version 1 to 2 adds the scores
and replays tables; 2 to 3 lets an alias's `replaced_at` be NULL; 3 to 4
adds `orphan_replays`; 4 to 5 adds `failed_replays`). The other commands
refuse a database at another version. `init` creates missing tables only
at the current version.

Conventions:

- Ids are the official server's wherever the object exists there (levels,
  episodes, stories, userlevels, players).
- Times are UTC: `DATETIME` columns, and the connection's session runs in
  `+00:00`.
- Names are utf8mb4. What the server sends is made valid UTF-8 first
  (invalid bytes become U+FFFD; a level list's author names are cut at 16
  bytes, which can split a character: the partial character is dropped).
- `scores` columns are denormalized: the count of non-obsolete scores of
  players not blacklisted, kept up to date ([scores.md](scores.md)).

Schema version 13. Version 12 had no `userlevel_scores` or `maps` on
`players` (and its first and last seen counted runs only); version 11 had no `vanilla_scores`, `first_seen` or
`last_seen` on `players`; version 10 had no `splits`, `part_scores` (episode and
story runs) or `deaths` (story runs); version 9 had `ranking_tied` (`tied_rank`, board,
`player_id`) where `ranking_tied_score` is; version 8 had no `gold` on the boards tables and had
`rank_board` (`rank`, board) where `ranking_rank` is, and no
`ranking_tied`; version 7 had `player_best` (`player_id`, `obsolete`,
`rank`) where `player_best_by_board` is; version 6 lacked `rank_board` on the scores tables (the
scores function's rank ranges); version 5 lacked the indexes of the player's page
(`player_best` on the scores tables, `player_favs` on `userlevels`, which
replaced the foreign key's own `player_id`); version 4 had no `failed_replays`; version 3 had no
`orphan_replays`; version 2 had `aliases.replaced_at` NOT NULL; version 1
had no scores and replays tables.

## metadata

Miscellaneous state, one string per key.

| Column | Type | |
|---|---|---|
| `key` | VARCHAR(191) | primary key |
| `value` | TEXT | |

Keys so far:

| Key | Value |
|---|---|
| `schema_version` | `5` |
| `created_at` | when `init` made the tables |
| `upgraded_at_<version>` | when `upgrade` reached that version |
| `levels_seeded_at` | when `seed levels` last ran |
| `levels_fixture_crc32` | the fixture's CRC-32 then (its last 4 bytes, hex) |
| `seed_userlevels_<mode>_next_page` | the next page `seed userlevels` reads for solo, coop or race (resumes there) |
| `seed_userlevels_<mode>_max_id` | the newest id when that mode's seeding began (for the progress bar) |
| `seed_userlevels_<mode>_done_at` | when that mode's seeding reached the end |
| `players_seeded_at`, `players_fixture_crc32` | when `seed players` last ran, and its fixture's CRC-32 |
| `scores_seeded_at`, `scores_fixture_crc32` | when `seed scores` last ran, and its fixture's CRC-32 |
| `pipeline_started_at`, `pipeline_pid` | when `start` last started, and its process id |
| `pipeline_sweep_<mode>_page` | the next older userlevel page `start` reads for solo, coop or race (from 1) |
| `pipeline_campaign_next` | the next campaign board it reads, as `level 12`, `episode 3` or `story 0` |
| `pipeline_userlevel_next` | the next userlevel board: the lowest userlevel id from this one up |
| `pipeline_replays_<type>_next` | the next replay id it asks for, for `level` (and userlevels), `episode` and `story` |
| `server_requests_<kind>` | requests to the server over the database's life, by kind: `query_levels`, `get_scores`, `get_replay`, `login`, `other` (docs/pipeline.md, the server figures) |
| `server_failed`, `server_bytes_in`, `server_bytes_out`, `server_request_ms` | failed requests (no answer, or not HTTP 200), bytes received and sent (HTTP headers and bodies), the requests' time in ms |
| `server_traffic_since` | when the first figures were saved (UTC) |
| `last_import_at`, `last_import_source` | when `import` last ran, and the dump's database, date and schema (docs/dump.md) |
| `import_unfinished` | the dump of an import that did not finish (removed when one does) |

Each `pipeline_` cursor is saved once the answers before it are stored
([pipeline.md](pipeline.md)).

## stories, episodes, levels

The official campaign, from the levels fixture (`seed levels`,
[fixtures.md](fixtures.md)).

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | primary key; the game's id |
| `code` | VARCHAR(16) | unique: `SI-A-00-00` (level), `SI-A-00` (episode), `SI-00` (story) |
| `name` | VARCHAR(128) | levels only: the title (`the basics`) |
| `mode` | TINYINT UNSIGNED | 0 solo, 1 co-op, 2 race |
| `tab` | TINYINT UNSIGNED | 0 intro, 1 N++, 2 legacy, 3 ?, 4 ultimate, 5 !, 6 TEN++ |
| `gold` | INT UNSIGNED NULL | the gold pieces on the map (entity type 2's count); an episode's: its levels' summed, a story's: its episodes'. NULL when a map is not there or does not read (shorter than its entity counts). Filled by `seed levels` and `upgrade` (schema 9) |
| `episode_id` | INT UNSIGNED NULL | levels: `id / 5`; NULL in the secret tabs, which have no episodes |
| `story_id` | INT UNSIGNED NULL | episodes: `id / 5`; NULL outside a story |
| `scores` | INT UNSIGNED | denormalized (above) |

Foreign keys: `levels.episode_id` to `episodes`, `episodes.story_id` to
`stories`.

What exists, as the game builds its lists (LevelQueryCache's
loadBuiltInLevelsFromTextFile, the episode tables in BuiltInEpisodes.h):

- **4690 levels**: 2215 solo, 1130 co-op, 1345 race.
- **880 episodes**: every 5 levels, except in the secret tabs (?, !, ?! and
  !?), whose levels are played one by one.
- **65 stories**, solo only: the A-E rows of the intro, N++, legacy and
  ultimate tabs (5 + 20 + 20 + 20). The X row's episodes and the co-op and
  race episodes belong to none (`story_id` NULL).

## userlevels

Levels published by players (`seed userlevels`; later kept up to date from
the newest pages and a slow sweep of the older ones).

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | primary key; the server's level id (above 20000) |
| `name` | VARCHAR(128) | the title |
| `mode` | TINYINT UNSIGNED | 0 solo, 1 co-op, 2 race |
| `player_id` | INT UNSIGNED | the author (`players`) |
| `fav_count` | INT UNSIGNED | times favourited (++'d): the list record's +0x18 |
| `timestamp` | DATETIME | when it was published |
| `updated_at` | DATETIME | when a field last changed (at first, when it was added) |
| `scores` | INT UNSIGNED | denormalized (above) |
| `gold` | INT UNSIGNED NULL | the gold on its map, as the campaign's (set when its map is stored; `import` fills those it lacks) |

A userlevel row is written only when a field differs from the list; then
`updated_at` is set.

Index: `player_favs` (`player_id`, `fav_count`), for an author's maps:
counted, their favs summed, the first, last and most favved, all off the
index (the id follows in it). It serves the foreign key too.

## map_data

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | primary key: a level's or userlevel's id (one id space on the server) |
| `data` | MEDIUMBLOB | the level block (docs/protocol.md, "The level list"), zlib-compressed; up to 16 MiB |

Kept apart from `levels` and `userlevels` so that their queries do not
carry the blobs. Userlevels keep the server's own zlib stream; official
levels the fixture's.

## players

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | primary key; the server's user id |
| `name` | VARCHAR(64) NULL | the latest name seen; NULL until one is |
| `name_truncated` | BOOLEAN | the name is a level list's 16-byte cut, the whole name not seen yet |
| `vanilla_scores` | INT UNSIGNED | (schema 12) the official campaign's boards (levels, episodes, stories) with a run of theirs: their runs not obsolete, a player having one best run a board |
| `userlevel_scores` | INT UNSIGNED | (schema 13) the same over the userlevels |
| `maps` | INT UNSIGNED | (schema 13) the userlevels they published |
| `first_seen`, `last_seen` | DATETIME NULL | (schema 12) the earliest and latest `timestamp` of their archived runs (userlevel runs' included) and (schema 13) of their maps (when published); NULL with neither |

A player gets a row when first seen in a score list, a replay or a level
list, or when blacklisted. The last five columns are kept from the runs
and maps (`db/player_stats.h`), for the players function's list and its sorting:
counted over all runs, `MIN`/`MAX(timestamp)` by player takes a minute on
the test database (1.7 million level runs; no index holds the times), the
count 3 s. `scores::Keeper::archive` gives a batch one time (its runs'
`timestamp`), widens the players' `first_seen`/`last_seen` to it and
counts their boards again off `player_board`; unfolding a level run counts
its player's again. A page of userlevels (`db::storeLevelList`) counts
the maps of the authors of the maps it adds (or whose author or time
changed) and widens their times to their maps'; a map's time or author
changing back, which the server does not do, would leave a time only
widened until the next recount. The upgrades to 12 and 13, `apipp import`
and the archive command's seeding count everyone's (`!fill-players`: 5 s
on the test database, 7 s with the maps).

## aliases

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | auto-increment |
| `player_id` | INT UNSIGNED | `players` |
| `name` | VARCHAR(64) | a name the player had |
| `replaced_at` | DATETIME NULL | when a new name replaced it; NULL when unknown (a name from a players fixture) |

**How names are followed** (db/players.cpp, `decideName`). Score lists show
whole names; level lists only their first 16 bytes:

| Seen | Stored | Then |
|---|---|---|
| any | none | the name is stored (flagged truncated if it was a cut one) |
| a cut name (16 bytes) | starts with it (whole or cut) | no change |
| a cut name | does not | a new name: the old one archived, the cut one stored, flagged |
| a whole name | the same | no change (a truncated flag is cleared) |
| a whole name | a cut name it starts with | the whole name stored, no alias (the same name, now complete) |
| a whole name | anything else | a new name: the old one archived |

`seed players` follows its own rules: the stored name prevails over an
archive's ([fixtures.md](fixtures.md#seed-players)).

## blacklist

| Column | Type | |
|---|---|---|
| `player_id` | INT UNSIGNED | primary key; `players` |
| `timestamp` | DATETIME | when the player was blacklisted |
| `reason` | VARCHAR(1024) | |

## level_scores, episode_scores, story_scores, userlevel_scores

One row per run ever seen on a board, kept when the player improves
(`obsolete` instead of a deletion). What fills and updates them:
[scores.md](scores.md).

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED (`level_scores`: BIGINT UNSIGNED) | primary key: the server's replay id; an unfolded level run's is made (scores.md) |
| `player_id` | INT UNSIGNED | `players` |
| `level_id` / `episode_id` / `story_id` / `userlevel_id` | INT UNSIGNED | the board |
| `score` | INT NULL | ngine's score, in 60ths of a second; NULL before simulation, or when the run does not win |
| `og_score` | INT NULL | the server's score, in 60ths (rounded); NULL when unknown (unfolded runs) |
| `frame_count` | INT UNSIGNED NULL | the run's ticks (ngine) |
| `gold_count` | INT UNSIGNED NULL | the gold collected (ngine) |
| `rank` | INT UNSIGNED NULL | 0 is first; NULL for runs off the board (obsolete, no score, blacklisted player) |
| `tied_rank` | INT UNSIGNED NULL | as `rank`, equal scores sharing one |
| `obsolete` | BOOLEAN | not the player's best on the board |
| `engine` | VARCHAR(64) NULL | `ngine <version> <model>` once simulated; with `score` NULL, the simulation failed |
| `timestamp` | DATETIME | when the run was added |
| `parent_type` | TINYINT UNSIGNED NULL | `level_scores` only: 1 episode, 2 story, for a run unfolded from one |
| `parent_id` | INT UNSIGNED NULL | `level_scores` only: that run's replay id |
| `splits` | VARBINARY(20) / (100) NULL | `episode_scores` and `story_scores` only (schema 11): the clock when each level ended, in 60ths, a little-endian int32 per level played (the levels after the one a run ended on have none; a story's includes the level's gold, added when it is won). Empty for a run ngine could not simulate; NULL until simulated with them |
| `part_scores` | VARBINARY(20) / (100) NULL | as `splits`: each level's score as a level run with the same play would get it (90 s, less the ticks but the winning one, plus 2 s a gold; a story's from its winning attempt: what unfolding scores), -2^31 for a level not won |
| `deaths` | INT UNSIGNED NULL | `story_scores` only (schema 11): the attempts retried (ngine's `deaths`); NULL until simulated with it |

Indexes: `board_rank` (board, `rank`) for a board in order, `player_board`
(`player_id`, board) for a player's runs on a board, `player_best_by_board`
(`player_id`, `obsolete`, board, `rank`) for a player's best runs and their
ranks without reading the rows, on a range of boards: a mode's (the
player's page: [web.md](web.md#a-players-page); an obsolete run has no rank), `ranking_rank` (`rank`, board,
`player_id`, `gold_count`, `score`) for the runs of a range of ranks on
every board, with what a ranking adds up (the scores function and the
rankings: [web.md](web.md#the-rankings); only best runs of players not
blacklisted have a rank), `ranking_tied_score` (`tied_rank`, board,
`player_id`, `score`) for the same by tied rank (the rankings and the
spreads with ties: [web.md](web.md#the-spreads)). Only `score`, `frame_count`, `gold_count`, `engine`,
`rank`, `tied_rank` and `obsolete` change after a run is added, and
`og_score` once: a run first seen through `get_replay` has none until a
board lists it.

Replay ids are per type on the server (a level replay and an episode replay
can share an id), so the four tables are separate id spaces. Userlevels
and levels share one: they are both the level type.

## level_replays, episode_replays, story_replays

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | primary key: the replay id (the score's `id`) |
| `data` | MEDIUMBLOB | the replay, zlib-compressed, as `get_replay` sends it after its 16-byte header |

`level_replays` holds the userlevels' replays too. MEDIUMBLOB holds up to
16 MiB. The game's own limits are far lower: 0x8000 compressed bytes for a
story, less for the others. Unfolded level runs have no row here.

## orphan_replays

Replays whose board the database lacks (schema 4). `get_replay` can name a
userlevel never listed (deleted from the server before `seed userlevels`
ran); its run cannot go into `userlevel_scores` (the foreign key), so the
replay waits here. When a userlevel page brings that userlevel, `start`
stores the run and replay and simulates them.

| Column | Type | |
|---|---|---|
| `type` | TINYINT UNSIGNED | the server's replay type: 0 level (or userlevel), 1 episode, 2 story |
| `id` | INT UNSIGNED | the replay id; primary key (`type`, `id`) |
| `board_id` | INT UNSIGNED | the board the replay's header names; indexed with `type` |
| `player_id` | INT UNSIGNED | the player the header names |
| `data` | MEDIUMBLOB | the replay, as in the replays tables |
| `timestamp` | DATETIME | when it was archived |

The replay sweep counts these as archived (it does not ask for them again).

## failed_replays

Replays whose `get_replay` failed every try while other requests succeeded
(schema 5). The replay sweep only goes up, so without a note these ids
would never be asked for again. `start` asks for them again once
`[scores] replay_retry_interval` has passed (a day by default), before the
sweep's next id; an answer, the replay or none by that id, removes the
row, and a retry that fails pushes the next one back by the interval. A
row whose replay was archived since (`seed scores`) is removed without a
request.

| Column | Type | |
|---|---|---|
| `type` | TINYINT UNSIGNED | the server's replay type: 0 level (or userlevel), 1 episode, 2 story |
| `id` | INT UNSIGNED | the replay id; primary key (`type`, `id`) |
| `failures` | INT UNSIGNED | requests that failed, over every attempt |
| `first_failed_at` | DATETIME | when it was first noted |
| `last_failed_at` | DATETIME | the latest failure |
| `next_retry_at` | DATETIME NULL | when to ask again; NULL: not automatically (`replay_retry_interval = -1`); indexed |
| `last_error` | VARCHAR(255) | why the latest request failed |

To retry them all now: `UPDATE failed_replays SET next_retry_at = UTC_TIMESTAMP()`
(a running `start` notices within a minute).
