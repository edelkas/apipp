# Steam: logging on and making N++ tickets

N++'s server wants a Steam session auth ticket in every request
(`steam_auth`, see protocol.md). The game gets one from the Steam client:
`steam_api.dll` (2025) is only a loader that finds the running client
(registry `Software\Valve\Steam\ActiveProcess`) and calls its
`CreateInterface`. A server has no Steam client, so API++ speaks to Steam
itself (`src/steam`): the bare minimum to log on and make tickets.

Verified live on 2026-12-26 with a test account: logon with a refresh token,
password login (no Steam Guard asked), tickets accepted by N++'s server.

Message names and field numbers are from SteamDatabase/Protobufs
(`steammessages_base`, `steammessages_clientserver_login`,
`steammessages_clientserver(_2)`, `steammessages_auth.steamclient`,
`enums_clientserver`). The approach to tickets follows SteamKit2.

## Connecting

1. `GET https://api.steampowered.com/ISteamDirectory/GetCMListForConnect/v1/?cellid=0&cmtype=websockets`
   lists connection managers (CMs). API++ tries the first four.
2. A WebSocket to `wss://<host:port>/cmsocket/`.
3. Every message is binary: u32 EMsg with the high bit set (protobuf), u32
   header length, `CMsgProtoBufHeader`, the body. Header fields used:
   `steamid` (1, fixed64), `client_sessionid` (2), `jobid_source` (10),
   `jobid_target` (11), `target_job_name` (12), `eresult` (13),
   `error_message` (14).
4. `Multi` (EMsg 1) carries several messages, gzipped when
   `size_unzipped` is set: u32 size + message, repeated.

## Logging on with a refresh token

A refresh token is a JWT (its `sub` is the SteamID64; `exp` its expiry,
months away). API++ checks both before connecting.

1. `ClientHello` (9805), `protocol_version` 65580.
2. `ClientLogon` (5514): `protocol_version` 65580, `cell_id`,
   `client_language`, `client_os_type` (-203, Linux), `should_remember_password`,
   `obfuscated_private_ip` (an IPv4 XOR 0xBAADF00D), `account_name`,
   `machine_name`, `supports_rate_limit_response`, and `access_token` (108)
   = the refresh token.
3. `ClientLogOnResponse` (751): `eresult` (1 = OK), `heartbeat_seconds`
   (3), `public_ip` (15). The header gives the session's Steam ID and
   session id, which every later message carries.
4. Steam sends `ClientGameConnectTokens` (779): field 2, 20-byte tokens
   (u64 token, u64 Steam ID, u32 time). Tickets use them up, one each.
5. `ClientHeartBeat` (703) every `heartbeat_seconds`, or Steam drops the
   session.
6. `ClientLoggedOff` (757) ends the session (Steam's choice).

## Getting a refresh token with a password

Before logon, unified service calls go through
`ServiceMethodCallFromClientNonAuthed` (9804); after it,
`ServiceMethodCallFromClient` (151); answers are `ServiceMethodResponse`
(147), matched by job id, the method in `target_job_name`.

1. `Authentication.GetPasswordRSAPublicKey#1` (`account_name`): modulus (1),
   exponent (2), timestamp (3).
2. Encrypt the password with that key (RSA PKCS#1 v1.5), base64.
3. `Authentication.BeginAuthSessionViaCredentials#1`: `device_friendly_name`
   (1), `account_name` (2), `encrypted_password` (3),
   `encryption_timestamp` (4), `remember_login` (5), `platform_type` (6, 1 =
   Steam client), `persistence` (7), `website_id` (8), `device_details`
   (9), `guard_data` (10). Answer: `client_id` (1), `request_id` (2),
   `interval` (3, float seconds), `allowed_confirmations` (4: type 1,
   message 2), `steamid` (5).
4. If a code is wanted (type 2 email code, 3 device code),
   `Authentication.UpdateAuthSessionWithSteamGuardCode#1`: `client_id`,
   `steamid`, `code`, `code_type`. Types 4 and 5 are confirmations on the
   phone or by email: nothing to send.
5. `Authentication.PollAuthSessionStatus#1` (`client_id`, `request_id`)
   every `interval` until it answers `refresh_token` (3), with
   `account_name` (6) and `new_guard_data` (7).

The test account needed no Steam Guard.

## The app ownership ticket

`ClientGetAppOwnershipTicket` (857, `app_id`) → response (858): `eresult`
(1), `app_id` (2), `ticket` (3).

Layout (178 bytes for N++, version 4):

| Offset | Type | Contents |
|---|---|---|
| 0x00 | u32 | size of the signed part |
| 0x04 | u32 | version |
| 0x08 | u64 | Steam ID |
| 0x10 | u32 | app id |
| 0x14 | u32 | external IP |
| 0x18 | u32 | internal IP |
| 0x1c | u32 | flags (0x2 seen) |
| 0x20 | u32 | created (Unix time) |
| 0x24 | u32 | expires (21 days later) |
| … | | licences, DLC |
| size | 128 bytes | RSA-SHA1 signature of the first `size` bytes, by Steam's system key |

It can be reused until it expires; API++ caches it (a 0600 file).

## The session auth ticket

What `GetAuthSessionTicket` returns, and what N++ sends as `steam_auth`
(234 bytes for N++):

| Part | Bytes |
|---|---|
| u32 20, then a GC token | 24 |
| the session header: u32 24, 1, 2, the public IP, 0, ms since connecting, a sequence number | 28 |
| u32 size of the ownership ticket, then the ownership ticket | 4 + 178 |

Steam has to know the ticket before a game server's check accepts it:
`ClientAuthList` (5432) with `tokens_left` (1), `tickets` (4: a
`CMsgAuthTicket` with `gameid` (4), `ticket_crc` (6) = CRC-32 of the first 52
bytes, `ticket` (7) = those 52 bytes), `app_ids` (5) and `message_sequence`
(6). Steam answers `ClientAuthListAck` (5575) with the CRCs it took.

`ClientGamesPlayed` (742) with N++'s game id (`games_played` 1 { `game_id`
2 = 230270 }) is sent while tickets are made, as the game would be running.

## How long a ticket works

- While its session lives: one ticket served a whole run of requests, with
  2 minutes idle in between (the session heartbeating).
- After the session's connection closes: it worked at once, then the N++
  server answered `-1337` at 30 s and from then on.
- `ClientAuthList` lists the tickets that stay active. API++ lists only the
  newest, so a new ticket ends the previous one (the server then answers
  `-1337` to the old one).

So API++ keeps one session logged on for as long as it makes requests
(`steam::TicketKeeper`: heartbeats on its own thread, logs on again when
the connection drops) and makes a new ticket when the server answers
`-1337`.

## Secrets

Refresh tokens, passwords and tickets are credentials. API++ reads tokens
and passwords from environment variables (`STEAM_TOKEN_<steamid>`,
`STEAM_USERNAME_<steamid>`, `STEAM_PASSWORD_<steamid>` by default), writes
tokens and cached tickets only to 0600 files, and never prints them. The
game's own `sys_debug_curl` log prints the ticket, so API++ only turns it on
for debugging, and server error pages echo the query (the ticket with it),
so their bodies are never logged.
