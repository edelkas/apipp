# The levels fixture

`data/levels.bin` holds the official campaign: every story, episode and
level with its metadata, and each level's map data. It is built into the
executable (`seed levels` uses it; `--fixture FILE` reads another) and made
by `apipp fixture build --levels DIR --out data/levels.bin` from the game's
`NPP/Levels` folder (the 2026 game, with the TEN++ files CT, RT, SSS and
SSS2).

## How it is made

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

## Format (version 1)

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
