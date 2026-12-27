# The database

MySQL 8.0.19 or later (the seeding uses row aliases in `INSERT ... ON
DUPLICATE KEY UPDATE`; tested with MySQL 9.7). `apipp init` creates the
database (utf8mb4) and the tables below; the schema's version is kept in
`metadata` (`schema_version`), so later versions can bring an older
database up to date.

Conventions:

- Ids are the official server's wherever the object exists there (levels,
  episodes, stories, userlevels, players).
- Times are UTC: `DATETIME` columns, and the connection's session runs in
  `+00:00`.
- Names are utf8mb4. What the server sends is made valid UTF-8 first
  (invalid bytes become U+FFFD; a level list's author names are cut at 16
  bytes, which can split a character: the partial character is dropped).
- `scores` columns are denormalized: the count of non-obsolete scores of
  players not blacklisted, kept up to date (0 until scores are stored).

Schema version 1:

## metadata

Miscellaneous state, one string per key.

| Column | Type | |
|---|---|---|
| `key` | VARCHAR(191) | primary key |
| `value` | TEXT | |

Keys so far:

| Key | Value |
|---|---|
| `schema_version` | `1` |
| `created_at` | when `init` made the tables |
| `levels_seeded_at` | when `seed levels` last ran |
| `levels_fixture_crc32` | the fixture's CRC-32 then (its last 4 bytes, hex) |
| `seed_userlevels_<mode>_next_page` | the next page `seed userlevels` reads for solo, coop or race (resumes there) |
| `seed_userlevels_<mode>_max_id` | the newest id when that mode's seeding began (for the progress bar) |
| `seed_userlevels_<mode>_done_at` | when that mode's seeding reached the end |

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

A userlevel row is written only when a field differs from the list; then
`updated_at` is set.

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

A player gets a row when first seen in a score list, a replay or a level
list, or when blacklisted.

## aliases

| Column | Type | |
|---|---|---|
| `id` | INT UNSIGNED | auto-increment |
| `player_id` | INT UNSIGNED | `players` |
| `name` | VARCHAR(64) | a name the player had |
| `replaced_at` | DATETIME | when a new name replaced it |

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

## blacklist

| Column | Type | |
|---|---|---|
| `player_id` | INT UNSIGNED | primary key; `players` |
| `timestamp` | DATETIME | when the player was blacklisted |
| `reason` | VARCHAR(1024) | |
