# The fixtures

Three files seed a database: the levels fixture (built in), and the
players and scores fixtures made from an archive of the leaderboards.

## The levels fixture

`data/levels.bin` holds the official campaign: every story, episode and
level with its metadata, and each level's map data. It is built into the
executable (`seed levels` uses it; `--fixture FILE` reads another) and made
by `apipp fixture build --levels DIR --out data/levels.bin` from the game's
`NPP/Levels` folder (the 2026 game, with the TEN++ files CT, RT, SSS and
SSS2).

### How it is made

With the game's own code (npp/, src/levels/fixture_build.cpp):

- The lists, their modes and sources, in the game's order (NPPGame::init):
  SI, S, SL, SS, S2, SS2, SSS, SSS2; CI, C + C2, CL + CL2, CT; RI, R + R2,
  RL + RL2, RT. `SL2.txt` is not one of them: the game never loads it.
- The ids: each list's first id (firstLevelOf), then one by one. The level
  counts must be the episode tables' (BuiltInEpisodes.h), or the build
  fails.
- Each level as the game loads it (LevelQueryCache's
  loadBuiltInLevelsFromTextFile): the text decoded (TextLevels.cpp), the
  header filled in (id, mode, source 1, author id 0, no date, the title,
  author "Metanet Software"), then written as a level block
  (setupLevelBlockData) and compressed with zlib (level 9). The block is the
  one a level list carries for a userlevel: a 0xb0-byte header, 966 tiles,
  40 counts, 5-byte entities.
- One difference from the game's built-in lists: they count a locked or
  trap door's switch under its own type (7, 9) as well as the door, while a
  level block (the editor's files, the attract files, the server's levels)
  counts the door as two records (door, then switch) and the switch types
  as none (countLevelRecords). The fixture's blocks follow the block rule,
  so a block's records are exactly what its counts say.
- The codes: the game's serials (getEpisodeIdString) with the community's
  tab names, as inne has them:

| Tab | mode | tab | Ids | Level code | Episodes | Stories |
|---|---|---|---|---|---|---|
| SI (intro) | 0 | 0 | 0–124 | `SI-A-00-00` | `SI-A-00` | `SI-00` (5) |
| S (N++) | 0 | 1 | 600–1199 | `S-A-00-00`, `S-X-00-00` | `S-A-00`, `S-X-00` | `S-00` (20) |
| SL (legacy) | 0 | 2 | 1200–1799 | `SL-A-00-00` | `SL-A-00` | `SL-00` (20) |
| ? (secret) | 0 | 3 | 1800–1919 | `?-A-00`, `?-X-00` | none | none |
| SU (ultimate) | 0 | 4 | 2400–2999 | `SU-A-00-00` | `SU-A-00` | `SU-00` (20) |
| ! (secret ultimate) | 0 | 5 | 3000–3119 | `!-A-00`, `!-X-00` | none | none |
| ?! (TEN++, SSS) | 0 | 6 | 3600–3624 | `?!-A` … `?!-Z` (no N) | none | none |
| !? (TEN++, SSS2) | 0 | 6 | 3625–3649 | `!?-A` … | none | none |
| CI | 1 | 0 | 4200–4249 | `CI-A-00-00` | `CI-A-00` | none |
| C (C, C2) | 1 | 1 | 4800–5399 | `C-A-00-00` | `C-A-00` | none |
| CL (CL, CL2) | 1 | 2 | 5400–5729 | `CL-A-00-00` | `CL-A-00` | none |
| CT (TEN++) | 1 | 6 | 7800–7949 | `CT-A-00-00` | `CT-A-00` | none |
| RI | 2 | 0 | 8400–8424 | `RI-A-00-00` | `RI-A-00` | none |
| R (R, R2) | 2 | 1 | 9000–9599 | `R-A-00-00` | `R-A-00` | none |
| RL (RL, RL2) | 2 | 2 | 9600–10169 | `RL-A-00-00` | `RL-A-00` | none |
| RT (TEN++) | 2 | 6 | 12000–12149 | `RT-A-00-00` | `RT-A-00` | none |

A level's letter is its episode's column (A to E, then X for the extra
row), the first number the row, the second the level within the episode.
In a tab with a second file (C2, CL2, R2, RL2) its episodes are numbered
after the first file's rows. The secret tabs name each level like an
episode (its column and row), the ?! and !? tabs by a letter. Stories are
the solo A–E rows (5 episodes each), the game's only stories.

### Format (version 1)

Little-endian. `str8`: a length byte, then that many bytes (UTF-8).

| Field | Type |
|---|---|
| magic | `APIPPLVL` (8 bytes) |
| version | u32: 1 |
| stories, episodes, levels | u32 each: the counts |
| each story | u32 id, u8 mode, u8 tab, str8 code |
| each episode | u32 id, u8 mode, u8 tab, u32 story id (0xffffffff: none), str8 code |
| each level | u32 id, u8 mode, u8 tab, u32 episode id (0xffffffff: none), str8 code, str8 name, u32 size, the map data (zlib) |
| checksum | u32: CRC-32 (zlib's) of every byte before it |

A file of another version, a bad checksum or a malformed record is
refused.

## The players and scores fixtures

`data/players.bin` and `data/scores.bin` hold an archive of the
leaderboards. They are made from a database holding an inne dump's
`raw_players`, `raw_scores` and `raw_demos`. Load the dump into a database
of its own on the same server first (`mysql inne_raw < dump.sql`), then:

```
apipp fixture players --source-db inne_raw --out data/players.bin
apipp fixture scores --source-db inne_raw --out data/scores.bin
apipp seed players --fixture data/players.bin
apipp seed scores --fixture data/scores.bin
apipp scores simulate
```

The archive's tables:

- `raw_players`: `id`, `name`. Names are whole, as `get_scores` shows them.
- `raw_scores`: `id` (the archive's own), `replay_id`, `player_id`,
  `highscoreable_type` (0 level, 1 episode, 2 story), `highscoreable_id`,
  `score` (60ths of a second, rounded), and `rank` / `tied_rank`, which the
  fixture leaves out because API++ computes its own.
- `raw_demos`: `id` (a `raw_scores.id`) and `demo`: the server's replay
  without get_replay's 16-byte header, zlib-compressed (the archive's
  compression, level 9, not the server's; the replay inflates the same).

A level score whose board is a userlevel (an id of `[userlevels] first_id`,
20000, or more) becomes a userlevel score.

### The 2026-12-28 archive

`inne20261228_raw_only.sql`, the user's:

- **Players:** 27,740 (CRC-32 c2eecf2d, 432 KB). Every one is named.
  Names are 1 to 32 characters (up to 61 bytes); one holds a control
  character.
- **Scores:** 1,660,739 (CRC-32 d6d403be, 40.1 MB):

  | | scores | with a replay |
  |---|---|---|
  | level | 1,647,272 | 66,677 |
  | episode | 12,167 | 12,167 |
  | story | 1,300 | 1,300 |
  | userlevel | 0 | 0 |

  - Every level board is a campaign one (3,345 boards, every solo and co-op
    tab). There are no race scores.
  - Replays are the top 20s only, the same 80,144 as the 2026-12-19
    archive.
  - Every row is complete. No replay id repeats within a type, and every
    board exists in the levels fixture.
  - 1,477 players have two scores on one level. `seed scores` keeps both,
    the lower one obsolete.

Checked by an independent reader against the archive tables: every player
and name byte for byte; every score's player, board and score; every
replay by SHA-256 (all of them inflate); the sort order and the counts.

### Players fixture format (version 1)

| Field | Type |
|---|---|
| magic | `APIPPPLR` (8 bytes) |
| version | u32: 1 |
| players | u32: the count |
| each player | u32 id, u8 flags (1: named), str8 name (UTF-8; empty when not named) |
| checksum | u32: CRC-32 of every byte before it |

Sorted by id.

### Scores fixture format (version 1)

| Field | Type |
|---|---|
| magic | `APIPPSCR` (8 bytes) |
| version | u32: 1 |
| counts | for level, episode, story, userlevel: u32 scores, u32 of them with a replay |
| sizes | u64 the records' bytes, u64 their compressed bytes |
| records | zlib (level 9) of the records below |
| checksum | u32: CRC-32 of every byte before it |

Each record: u8 board type (0 level, 1 episode, 2 story, 3 userlevel), u32
replay id, u32 player id, u32 board id, u8 flags (1: a server score, 2: a
replay), i32 the server's score in 60ths (0 without one), then with a
replay its u32 size and bytes (zlib, as the replays tables hold it).
Sorted by board type, board, score (best first), id.

### seed players

Each player of the fixture:

| Fixture | Stored | Then |
|---|---|---|
| a name, or none | no player | the player is added (named, or not) |
| a name | no name | the name is stored |
| the same name | | no change; a cut name's flag is cleared (it was whole) |
| a name | a cut name it starts with | the name completed (no alias) |
| another name | a name | **the stored name stays**; the fixture's becomes an alias (`replaced_at` NULL) unless the player has that alias already |
| no name, or "" | anything | no change |

Names compare byte for byte: a change of case or accent is another name.

### seed scores

Each run of the fixture:
- **A run we already have** stays as it is. If it had no replay, it gets
  the fixture's.
- **A new run** is added with its replay, if it has one. `og_score` is the
  archive's score and `timestamp` the seeding time.
- **A run on a board the database lacks** (a userlevel not seeded) is
  skipped and counted.
- **Players** the runs name get a row. They stay unnamed until
  `seed players` or a server answer names them.

Nothing is simulated. The boards that got runs are refreshed so that each
player keeps one run that is not obsolete. Nothing ranks before a
simulation, though: rank and tied_rank need ngine's score. Then
`scores simulate` simulates the runs that have a replay, board by board.
Runs without a replay keep only `og_score`. They still count as a
player's best (docs/scores.md): an unfolded run slower than one of them is
obsolete, and the player is not ranked on that level.

Seeded from the 2026-12-28 archive on the test database, then simulated
(see docs/scores.md for the results): `seed scores` took 1 min 26 s,
and `scores simulate` 63 min for the 80,004 runs with a replay.
