# The N++ server protocol

A reference for what N++ (2026, npp.dll; the same requests as the 2018 Linux
build) asks of its server at `https://dojo.nplusplus.ninja`, and what the
server answers. It is meant for API++ (which reads the official server) and
for anyone writing a third-party server.

Each fact comes from one of three places, marked where it matters:

- **Code:** the reconstructed game code in `npp/` (synced from the
  reconstruction, see `npp/SYNC.md`), verified there against the original
  binaries. The main project's `docs/server.md` holds the 2018 details.
- **Live:** requests to the official server on 2026-12-26, from a test
  account, through the game's own request code (`apipp game`) and through
  hand-built requests (`apipp game batch` with `raw` lines). Live results
  can change whenever the server does.
- **Mock:** requests that would change the server's data (scores, levels,
  flags, ++ / track / follow) were sent only to a local mock server, to see
  exactly what the game sends. They were never sent to the real server.

Integers are little-endian. "The game" means N++'s own client code.

## Contents

1. [Checking the brief](#checking-the-brief)
2. [Transport](#transport)
3. [Authentication](#authentication)
4. [The requests](#the-requests)
5. [get_scores](#get_scores)
6. [get_replay](#get_replay)
7. [query_levels, query_episodes and the searches](#query_levels-query_episodes-and-the-searches)
8. [login](#login)
9. [recover_data](#recover_data)
10. [The requests that change data](#the-requests-that-change-data)
11. [Other paths](#other-paths)
12. [Formats](#formats)

## Checking the brief

The claims API++ started from, checked against the code and the server.

| Claim | Verdict |
|---|---|
| Server `https://dojo.nplusplus.ninja`, paths `/prod/steam/<query>` | **Right.** The URL is `server_name/server_endpoint/<path>` with svars `server_name` = `https://dojo.nplusplus.ninja` and `server_endpoint` = `prod/steam` (Code: NPPGameBakedVars, setSVars; also the data file `NPP/npp.vars`). The paths are svars too (`server_url_*`). Behind the server's proxy the path is `/steam/...`: its 404 page says `Cannot GET /steam/...` (Live). |
| Base params `app_id=230270` (optional), `user_id` (optional), `steam_id` (required), `steam_auth` (required) | **Right.** The game always sends `app_id` and `steam_id`, sends `user_id` once it knows it, and always sends `steam_auth`. The server ignores `app_id` (missing or `app_id=1` gives the same answer) and ignores `user_id` (missing, the player's own or another value give byte-identical answers). Without `steam_id` or a valid `steam_auth` it answers `-1337` (Live). |
| All requests are GETs, except possibly login | **Partly.** get_scores, get_replay, query_levels / query_episodes, search/levels and recover_data are GETs. login, submit_score, submit_level, submit_built_in_level, flag_level_episode and followtracknpp are multipart POSTs (Code, Mock). |
| Any status but 200 is a failure | **Right,** and also: a 200 can carry `-1337` (authenticate again), an empty body (nothing found, or an unsupported query) or `-1` (unsupported / no data). The game treats any curl-completed transfer as completed, whatever the HTTP code, and judges only the body (Code). Seen non-200s: 404 (unknown path, Express-style text page) and 504 after 30 s (get_scores with qt 4 or 7) (Live). |
| `-1337` means bad or expired `steam_auth` | **Right.** The body is exactly `-1337` (5 bytes). The game then asks Steam for a new ticket and sends the same request again (Code; seen Live). |
| get_replay: `qt` 0 levels, 1 episodes, 4 stories, and `replay_id` | **Right** (Code: the builder; Live). The server also takes no `qt` (= 0). `qt` 2 and 3 answer empty, 5 answers `-1` (Live). |
| get_replay answer: 16-byte header (tag, replay id, level / episode / story id, player id), then the zlib replay; the tag is 0 for levels and stories, 1 for episodes | **Right** (Live: 0 for levels and stories, 1 for episodes). The game ignores the tag (+0) and reads the other three (Code). |
| No score in a replay answer | **Right.** The header has no score; get_scores has it. |
| An empty get_replay body means the replay does not exist | **Right** (Live: replay ids 1 and 4000000000, and an episode id asked as a story). The game reports it as "no answer" (status 2). |
| get_scores: `qt` 0 global, 1 around mine, 2 friends; and `level_id` / `episode_id` / `story_id` | **Right,** and the game's panel also pages `qt` up to 8, which the server does not serve: 3, 5, 6, 8 and 9 answer empty, 4 and 7 time out (504) for a level. For episodes, 3 and 6 answer an empty board (Live). Details in [get_scores](#get_scores). |
| get_scores' score is the score × 1000 | **Right:** an integer, the score in seconds × 1000 (Live: level 0's best is 179950). |
| query_levels: `qt` the category (10 = newest), `mode` 0 solo, 1 coop, 2 race, `page` | **Right.** Also mode 3 (the game's GameMode 3; one level on the server, Live). The categories are the game's LevelSource numbers (see [the table](#level-sources)). |
| Pages hold at most 500 userlevels | **Right** for lists (the game rejects a count over 500); searches hold 100 per page (Live). |
| query_levels format: a 48-byte header, 44-byte map headers, then level blocks with a 6-byte head (size, entity count) and zlib data | **Right** (Code, Live). Details in [the level list](#the-level-list). |
| Player names come from the top-20 boards | **Right,** and also from the level lists (author names, cut to 16 bytes there) and from login (the logged-in player's own). |
| Names are up to 16 bytes | **Not quite.** Board names arrive whole: up to 26 bytes seen (Live). Level-list author names are a fixed 16-byte field. The game keeps 16 bytes on the high score panel. |
| Login gives the user id and name for the Steam ID | **Right:** `{"user_id": N, "steam_id": "…", "name": "…"}` (Live). The game reads `user_id` and `name`. |

## Transport

The game's client is `SteamHTMLInterface` (npp/net/SteamHTMLInterface.cpp):
libcurl on one worker thread, one request at a time.

- **URL:** `server_name/server_endpoint/<path>`, where `<path>` is the svar
  `server_url_<request>` (literal for `recover_data` and
  `submit_built_in_level`). A missing svar logs a warning and gives an empty
  path.
  - With svar `server_override`, every request goes to `server_bin` instead,
    and the query starts with `request=<path>&`.
- **Query,** in this order:
  - `app_id=230270&steam_id=<SteamID64>`
  - `&user_id=<id>` once the login has given one (`-1` before)
  - `&steam_auth=<ticket as upper-case hex>`
  - for a GET, the request's variables, `&name=value` each, curl-escaped.
- **GET:** the query only.
- **POST:** the same query without the variables, and a multipart form
  (curl's `CURLOPT_HTTPPOST`):
  - `user_id`, when known;
  - every text variable, in the order the request added them;
  - then every binary variable as a file part: `name="<var>"; filename="<var>"`,
    `Content-Type: application/octet-stream`.
  - So the text fields always come first, whatever order the request added
    them in (Mock: login sends `size`, `stats_size`, then `data`, `stats`).
  - Header `Cache-Control: no-cache`.
- **Both:** user agent `libcurl-agent/1.0`; port svar `server_port` (0, the
  scheme's); timeout svar `net_http_timeout_time` (5 s).
- **Waiting for Steam:** a request is sent only once Steam has approved the
  ticket. A newer request replaces one still waiting.
- **The answer:** a 200 whose body is exactly `-1337` makes the game get a
  new ticket and send the request again. Anything else completes the
  request, and its callback reads the body (statuses below).
- **Debugging:** svar `sys_debug_curl` logs each request (method, URL without
  the query, variables), each 200 body (with `%s`: binary answers show their
  bytes up to the first zero) and the auth steps, **including the ticket**.

The callbacks report one of four statuses to the caller:

| Status | Meaning |
|---|---|
| 0 | OK |
| 1 | the answer is wrong |
| 2 | no answer (missing body) |
| 3 | incomplete (a member missing; also JSON that does not parse for login and get_scores) |

**Quirk (Code, Mock):** a binary variable of size 0 is sent as heap garbage.
`HtmlRequest::addBinaryVar` stores `malloc(0)`, and curl takes a buffer length
of 0 to mean "use strlen", so the part holds whatever bytes precede the
first zero. The game never sends an empty binary var (its login stats are
always compressed data), but a client reusing its code must not either.
API++'s login does not go through the game's builder for this reason.

## Authentication

`steam_auth` is the player's Steam session auth ticket, the bytes of
`ISteamUser::GetAuthSessionTicket` for app 230270, in upper-case hex.
`docs/steam.md` explains how API++ makes one without the Steam client.

What the server accepts (Live):

- A ticket made by a Steam session that is still logged on.
- **A ticket stops working soon after its session ends.** A ticket worked
  right after its session's connection closed, then got `-1337` at 30 s and
  every time after (up to 4 min). With the session kept alive (heartbeats),
  one ticket served every request of a run, including after 2 minutes idle.
  So a scraper must keep a Steam session logged on (API++'s TicketKeeper).
- **One live ticket at a time, in API++'s case.** When API++ makes a second
  ticket, the first gets `-1337`. This is our client's doing: its
  ClientAuthList lists only the newest ticket, which ends the earlier ones.
  The real Steam client lists all of a game's active tickets.
- `-1337` for:
  - a garbage ticket of the right length;
  - only the first 60 bytes of a valid ticket (GC token and session header,
    no ownership ticket);
  - an empty `steam_auth`, or none;
  - no `steam_id`.
- **The server does not bind the ticket to `steam_id`.** A valid ticket with
  another `steam_id` value was accepted: the board came back, without the
  `userInfo` of the ticket's player (Live, one request, with a Steam ID that
  names no account). Not probed further.
- `user_id` plays no part: the player is the `steam_id` (`userInfo` is the
  same with no `user_id`, the right one or another).

## The requests

The game's builders (npp/net/NPPServerInterface.cpp), the same in 2018 and
2026 except that `submit_built_in_level` is no longer called in 2026.
Variables are listed in the order they are added. *(u)* prints unsigned,
*(i)* signed (values from 2^31 print negative, Mock: score 3000000000 went
as `-1294967296`).

| Request | Method | Path | Variables |
|---|---|---|---|
| login | POST | `login` | `username`, `password` (never sent: the game passes null); `size` (u); file `data`; `stats_size` (u); file `stats` |
| getHighScores | GET | `get_scores` | `level_id` / `episode_id` / `story_id` (u) by type; `qt` (i) |
| getReplayData (by replay) | GET | `get_replay` | `replay_id` (u); `qt` = 0 / 1 / 4 by type |
| getReplayData (by player) | GET | `get_replay` | `user_id` (u); `level_id`+`qt=0` / `episode_id`+`qt=1` / `story_id`+`qt=4` |
| queryUserLevels | GET | `query_levels` (levels) / `query_episodes` (episodes) | `qt` (i, the source); `mode` (i); `page` (i); `player_id` (i) unless the player is 0xffffffff |
| searchUserLevels | GET | `search/levels` (levels) / svar `server_url_search_episodes` (episodes) | `search`; `mode` (i); `page` (i) |
| restoreProgress | GET | `recover_data` | none |
| submitScore | POST | `submit_score` | `level_id`+`qt=0` / `episode_id`+`qt=1` / `story_id`+`qt=4` (i); `size` (u, the replay's); `score` (i); file `ninja_check` (20 bytes, a SHA-1); file `replay_data` |
| submitLevel | POST | `submit_level` | `size` (i); `name`; `mode` (i); `ninja_check` (text); file `data` |
| submitBuiltInLevel | POST | `submit_built_in_level` | `size` (i); `level_id` (i); `name`; `user_id=0`; `mode` (i); file `data` |
| flag | POST | `flag_level_episode` | `id` (u); `flag_type` (i, the level type) |
| ++ / track / follow batch | POST | `followtracknpp` | `values` |

**The episode search goes nowhere.** No svar `server_url_search_episodes`
exists: not baked into the game (Code) and not in `NPP/npp.vars`. So an
episode search is a GET of `/prod/steam/?…&search=…` (Mock), which the server
answers with a 404 page (Live). The server does have `search/episodes`
(Live: an empty, valid list). Episode lists are dead anyway (below).

## get_scores

`GET get_scores?…&level_id=N&qt=Q` (or `episode_id`, `story_id`).

Answer (Live):

```json
{
  "userInfo": {"my_score": 101500, "my_rank": 8361, "my_replay_id": 4000123, "my_display_name": "…"},
  "scores": [{"score": 179950, "rank": 0, "user_id": 123456, "user_name": "…", "replay_id": 4184000}, …],
  "query_type": 0,
  "level_id": 0
}
```

- `scores`: up to 20 rows, best first; `rank` counts from 0.
- `userInfo`: only when the player (the `steam_id`) has a score there. It is
  `{}` on a friends board without one (Live, a story). `my_display_name` is
  not read by the game.
- The id member is the one asked for: `level_id`, `episode_id` or `story_id`.
  With two ids in the query, `level_id` wins (Live).
- `score`: the score × 1000, an integer.

Query types (Live, level 0, episode 0, story 0, a level id that does not
exist, a userlevel):

| `qt` | Level | Episode / story |
|---|---|---|
| none | as 0 | (as 0) |
| 0 | global top 20 | global top 20 |
| 1 | 20 rows around the player's own, **worst first** | empty board when the player has no score |
| 2 | friends (empty for a player with none) | friends |
| 3 | empty body | episode: empty board; story: empty body |
| 4 | **504 after 30 s** | not tried |
| 5 | empty body | not tried |
| 6 | empty body | episode: empty board; story: empty body |
| 7 | **504 after 30 s** | not tried |
| 8, 9, -1 | empty body | not tried |

- No id: empty body. `level_id=-1`: empty body. A level id that does not
  exist: an empty board (`{"scores": [], "query_type": 0, "level_id": 99999999}`).

**Quirk (Code, Mock): a name ending in a backslash or a quote breaks the
board for the game.** The game's JSON lexer (`rsblsb::Lexer::readString`)
takes a backslash followed by a quote as an escaped quote and then skips
the character after it unread. A JSON server writes such names as
`"ab\\"` and `"ab\""`: in the first the second backslash and the closing
quote read as an escaped quote, in the second the closing quote is the
character skipped. Either way the string runs on into the next member and
the answer does not parse:

```
ERROR: String missing end quote on line: 1, col N
ERROR: Unable to parse JSON object, expecting String for name, got: replay_id
ERROR: Unable to parse JSON object, expecting '}' at end of object.  Got {
```

and the callback reports status 3 with no rows: the game shows that board
as empty while such a player is in its top 20 (or around the player, or
among friends). Both npp.dll and libnpp.so do it (the mock answered 14
boards, a name varied in each: those ending in `\`, `"`, `\\` or `\"`
failed; a backslash or quote inside a name, control characters, newlines,
tabs, non-ASCII raw or as `\u` escapes and slashes parse). apipp (0.18.1)
reads such a body itself, as the callback would have
(`src/gameside/board.h`): the answer's status becomes 0, and the pipeline
logs `get_scores ...: the game's JSON reader rejected it ...: read by
apipp` after the game's three lines. Since 0.24.0 those lines print as
warnings when apipp read the body (`WARNING: String missing end quote
...`), errors only when it could not either: the game's log functions
are apipp's (`src/gameside/game_log.h`; the game's own `Log.cpp` built
with its functions renamed, the source unchanged), and the HTTP worker's
lines are held from each request it sends (the curl wrapper) until the
answer's callback, a rejected get_scores body's until apipp has read it.
Checked with the mock on the Linux build: the four boards' lines all
`WARNING:`, none `ERROR:`.
- Userlevels have boards too (Live: `level_id` of a userlevel gave its 3 rows).
- The game's panel steps `qt` 0 to 8 in groups of 3 (Code). Only 0 to 2 are
  served.

Quirks (Live):

- **Ranks among ties are shuffled.** Rows come in score order, but tied
  scores take their ranks in any order: level 0's ranks read
  0, 1, 6, 2, 5, 3, 4, 14, 7, …
- **Ranks have gaps.** Level 0's top 20 had no rank 18 and a rank 20.
- **"Around mine" runs backwards:** ranks 8362 down to 8343, scores rising.
- **`my_rank` depends on `qt`:** the same score had `my_rank` 8361 with `qt`
  0 and 2852 with `qt` 1, while the rows around it carry ranks near 8361.
- Names: up to 26 bytes seen; one non-ASCII.
- **Boards the game never shows answer too.** The `?` tab's first episode
  slot (episode 360, levels 1800–1804) held one score; a co-op story slot
  (story 168) none (Live, 2026-12-27). The game has no episodes in the
  secret tabs and stories only in solo (API++'s docs/database.md).

What the game does with it (Code, `get_highscore_callback`):

- It needs `level_id` / `episode_id` / `story_id`, and `query_type` from 0
  to 8, else status 3.
- `userInfo` is optional. If it has `my_score`, `my_rank` and
  `my_replay_id`, the player's row takes them, with the profile's name.
- Every row needs `score`, `rank`, `replay_id`, `user_id` and `user_name`. A
  row missing one stops the reading (status 3, count 0).
- **More than 20 rows overflow** the game's result (into the player's row and
  past it, on the stack). A server must not send more.
- **A name is copied with its own length as the only bound.** Anything over
  19 bytes runs into the next row's fields. The panel shows 16 bytes.

## get_replay

`GET get_replay?…&replay_id=N&qt=T` (T: 0 level, 1 episode, 4 story).

Answer: a 16-byte header, then the replay as one zlib stream.

| Offset | Type | Contents |
|---|---|---|
| 0x00 | u32 | 0 for a level or story replay, 1 for an episode (the game ignores it) |
| 0x04 | u32 | replay id |
| 0x08 | u32 | the level / episode / story id |
| 0x0c | u32 | the player's user id |
| 0x10 | zlib | the replay (see [Replays](#replays)) |

- **Replay ids are per type.** The same number names one replay with `qt=0`
  and another with `qt=1` (Live: a level replay's id, asked with `qt=1`, gave
  some episode's replay with that id; a story replay's id, asked with
  `qt=0`, gave a level replay).
- No `qt`: a level replay. `qt` 2 or 3: empty. `qt` 5: `-1`.
- A replay that does not exist: empty body.
- **By player:** `get_replay?…&user_id=U&level_id=N&qt=0` answers `-1` for
  levels, episodes and stories (Live). The server does not serve it, and the
  game could not use the answer anyway: its callback matches on a
  `player_id` the builder never sends (Code).

The game (Code, `download_replay_callback`) wants at least 20 bytes (else
status 2). It hands over the replay only if the header matches: the replay
id it asked for, or, for any replay id, a level id under 0x11f (type level)
or an episode id under 0x1a04 (type episode).

## query_levels, query_episodes and the searches

`GET query_levels?…&qt=S&mode=M&page=P[&player_id=U]`,
`GET search/levels?…&search=TEXT&mode=M&page=P`.

The answer is a level list ([format](#the-level-list)).

Live:

- **Newest (10):** 500 per page, newest first (ids strictly falling), pages
  from 0; past the end, a valid empty list. Lifetime 5 s. On 2026-12-27 the
  whole of it: solo 214 pages (106,692 levels), co-op 24 (11,506), race 14
  (6,887); ids 22715 to 147951, published 2015-06-02 to 2026-12-27. About
  0.5 s a page.
- Missing `page` means 0; missing `mode` means 0.
- Modes 0, 1, 2 and 3 all answer (3: one level).
- Best (7), featured (8), top weekly (9: 57 levels), hardest (11): lists,
  not in id order; lifetime 1200 s. Popular (16): empty.
- Mine, favourites, friends, tracked, following (12–15, 18, 22, 26, 30): a
  valid empty list for the test account, lifetime 1200.
- **By author (32–35):** a valid empty list even with `player_id` of an
  author with 118 of the newest 500 levels. Not served, it seems.
- Sources the server does not handle answer a 48-byte header with count,
  lifetime and +0x28 all 0: 0 (built-in), 17 (played recently), 20 (friends
  played), 36 (search, through query_levels), 37 and 40.
- **Episode lists are dead:** `query_episodes` answers `-1` (newest),
  empty (best) or `-1` (featured). The game reads only level lists anyway.
- Search: 100 per page, pages from 0, the source 36 in the header. An
  empty `search` text lists levels too. `search/episodes` exists (an empty
  list); the game never calls it ([above](#the-requests)).

### Level sources

The `qt` of query_levels: the game's LevelSource numbers
(npp/ui/LevelSourceNames.cpp in the reconstruction).

| `qt` | List | Served (Live) |
|---|---|---|
| 0–6 | built-in (never asked for) | no |
| 7 | best | yes |
| 8 | featured | yes |
| 9 | top weekly | yes |
| 10 | newest | yes |
| 11 | hardest | yes |
| 12, 13 | mine (by ++ / by date) | yes |
| 14, 15 | favourited (by date / by ++) | yes |
| 16 | popular | yes (empty) |
| 17 | played recently (the game refuses it) | no |
| 18, 19 | made by friends | yes |
| 20 | played by friends | no |
| 21 | favourited by friends | not tried |
| 22–25 | tracked by friends (4 sorts) | yes (22) |
| 26–29 | tracked | yes (26) |
| 30, 31 | following | yes (30) |
| 32–35 | one player's (date / made by ++ / ++'d / tracked) | answers empty |
| 36 | search | through search/levels |
| 0x25–0x27 | (2026) built-in TEN++, SSS, SSS2 | no |

## login

`POST login?app_id=…&steam_id=…&steam_auth=…`, multipart, no `user_id`
before the first login.

| Field | Contents |
|---|---|
| `size` | the size of `data` |
| `stats_size` | the size of `stats` |
| `data` (file) | the pending replays and play counts (below) |
| `stats` (file) | the options and stats, compressed (below) |

The game's `data` (Code, `generateLoginData`):

- the count of pending level replays, then each: id, score, size, the replay;
- the same for episode replays;
- the count of level play counts, then each: level id, count;
- the same for episodes.

All ints. With nothing pending, it is 16 zero bytes.

The game's `stats` part is two compressed blocks, each size first: the
NPPOptions, then the PlayerStatExtended block.

API++ sends what inne sends: `size=16`, `stats_size=0`, `data` = 16 zero
bytes, `stats` empty.

Answer (Live): `{"user_id": 123, "steam_id": "7656…", "name": "…"}`. Note
`steam_id` is a string. The game reads `user_id` and `name`, keeps 15
characters of the name, and sends `user_id` from then on. Status 1 for an
empty body, 3 for no JSON or a missing member.

## recover_data

`GET recover_data`: `-1` for the test account (Live). The game passes the
text on as is (Code).

## The requests that change data

Never sent to the real server; their wire format is from the code and the
mock server (`apipp game … --server http://127.0.0.1:PORT`, which refuses
any other server for these).

- **submit_score:** text fields `level_id` (or `episode_id` / `story_id`),
  `qt` (0 / 1 / 4), `size`, `score`; files `ninja_check` (20 bytes) and
  `replay_data`. The mode is not sent.
- The game expects back (Code) a JSON object with `score`, `rank`,
  `replay_id`, `user_id`, `qt` and the id `qt` names; `better` (bool)
  optional.
- **submit_level:** `size`, `name`, `mode`, `ninja_check` (text), file `data`.
  The game expects the new level id as decimal text, > 0.
- **submit_built_in_level** (2018 only): `size`, `level_id`, `name`,
  `user_id=0`, `mode`, file `data`; answer as submit_level.
- **flag_level_episode:** `id`, `flag_type` (0 level, 1 episode). No callback.
- **followtracknpp:** `values` = records `type,id` separated by `;`. Types:
  0 / 1 ++ level / episode, 2 / 3 un-++, 4 / 5 track, 6 / 7 untrack,
  8 follow player, 9 unfollow (Mock: each wrapper's code). The answer is
  ignored; on failure the batch is resent up to 10 times.

## Other paths

Baked as svars but used by no request (Code), tried with a GET (Live):

| Path | Answer |
|---|---|
| `get_level?level_id=…` | no answer within 30 s |
| `get_episode?episode_id=…` | 404 |
| `favourites?mode=0` | 404 |
| `npp`, `unpp`, `track`, `untrack`, `follow`, `unfollow` | not tried (they may change data) |

An unknown path answers 404 with a text page that **echoes the whole query,
`steam_auth` included**. Never log such bodies.

## Formats

### The level list

The answer to query_levels and the searches (Code: `userLevelQueryCallback`,
npp/net/LevelQueryCache.cpp; Live).

Header, 0x30 bytes:

| Offset | Type | Contents |
|---|---|---|
| 0x00 | char[16] | when the server made the list, `YYYY-MM-DD-HH:MM` (apparently UTC, Live) |
| 0x10 | u32 | count: 0 to 500 (100 for searches) |
| 0x14 | i32 | page |
| 0x18 | i32 | level type: 0 levels (the game reads only these) |
| 0x1c | u32 | the source (`qt`; 36 for a search) |
| 0x20 | u32 | mode |
| 0x24 | i32 | lifetime in seconds: 5 for newest, 1200 for the rest, 0 for an unsupported source (the game uses at least 300) |
| 0x28 | i32 | 500 (25 for top weekly; 0 for an unsupported source). Unknown; perhaps the page size. |
| 0x2c | i32 | 0 (5 for top weekly). Unknown. |

Then `count` records, 0x2c bytes each:

| Offset | Type | Contents |
|---|---|---|
| 0x00 | u32 | level id |
| 0x04 | u32 | the author's user id |
| 0x08 | char[16] | the author's name (not terminated at 16) |
| 0x18 | i32 | the ++ (favourite) count: up to 290 over all 125,085 userlevels, 0 for most new ones (Live, 2026-12-27). The game keeps it in RawLevelData +0x10 (`unknown10`). |
| 0x1c | char[16] | when the level was published, the same format |

Then `count` level blocks:

| Offset | Type | Contents |
|---|---|---|
| 0x00 | u32 | the block's size, these 6 bytes included |
| 0x04 | u16 | its entity count |
| 0x06 | zlib | the level |

The inflated level (Live: always exactly this size) is:
- a 0xb0-byte header (+0x04 the mode, +0x1e the title: a 0x81-byte field,
  NUL-terminated unless the title fills it; 4 of 125,085 userlevels fill
  it, one running on through the author bytes after it. The game copies
  only the first 0x20 bytes);
- 966 tile bytes;
- 40 u16 counts;
- the entities, 5 bytes each, from 0x4c6.

The counts follow the level block's rule (countLevelRecords): a locked or
trap door (types 6, 8) is two records, door then switch, and the switch
types (7, 9) count none; so the size is 0x4c6 + 5 × (the counts' sum + the
type 6 and 8 counts). All of 3,000 sampled userlevels hold to it (Live,
2026-12-27). (The game's built-in lists count those switches under their
own types as well; API++'s fixture writes the block rule.)

The game rejects the whole list for a short block, a bad date or a count
over 500 (details in the main project's `docs/server.md`).

### Replays

After get_replay's 16-byte header, one zlib stream (Live):

- a level: one replay (about 500 bytes inflated in the samples);
- an episode: u32 magic `0xffc0038e`, five u32 sizes, then the five
  levels' replays;
- a story: u32 magic `0xff3800ce`, the total size, 25 u32 sizes, then the 25
  replays.

The game's replay layout and its simulation are ngine's business: API++
gives ngine the replay to compute a score.
