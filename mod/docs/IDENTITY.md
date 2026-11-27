# Player identity core

The native API is `src/game/players.h`. Ownership remains an integer: host **0**, guest A **1**, guest B **232**. The guest has **-1** while waiting for its host-issued binding. Do not infer guests from `f != 0`: NPC factions are also nonzero. Do not hook the folded return-0/return-1 getters.

## API reference

| API | Contract |
|---|---|
| `wl3_is_player_faction(f)` | 0/1, plus 232 only with effective MaxPlayers >= 3. |
| `wl3_is_guest_faction(f)` | Player faction other than host. |
| `wl3_local_faction()` | Safely reads checked `NetworkManager.singleton.localFaction` on attached game threads; cached binding on native/unattached threads. -1 if unavailable/pending. Read-only provider also installs in MaxPlayers=2. |
| `wl3_player_faction_count()` | Number of currently present entries in the identity session roster. Does not count disconnected persisted owners. |
| `wl3_players_snapshot(out,capacity)` | Copies a coherent roster in 0,1,232 order, returns copied count. Iterate this snapshot rather than multiple count/index reads. |
| `wl3_player_present(f)` | Current roster membership. |
| `wl3_faction_for_connection(ptr)` | Server pointer comparison -> faction or -1. Never dereferences supplied pointer. |
| `wl3_faction_for_connection_id(id)` | Server connection ID -> faction or -1. |
| `wl3_connection_for_faction(f,&token,&id)` | Returns true for a bound server connection. Token is borrowed identity, not a GC root; use only on its owning game-thread callback. |
| `wl3_local_reference_matches(ref)` | String comparison against the host-issued own `_lidN`; false before binding. |
| `wl3_orphan_faction(saved)` | 232 -> 0 when B absent in 3P mode; otherwise unchanged. Pure decision over session snapshot. |
| `wl3_debug_player_slot()` | Immutable debug slot string, empty outside DebugHooks. The `--wl3-slot` command line (host/guest-a/guest-b) takes priority; otherwise INI `[WL3MPFix] DebugPlayerSlot=guest-a` or guest-b. Always empty in a public build (`WL3_PUBLIC=1`), which reads neither. |
| `wl3_players_begin(server)` | Clears live bindings and local ID, preserves remembered keys. Host present when server; local 0 or -1. |
| `wl3_players_set_local(f,ref)` | Publishes cached binding; identity feature also writes checked game field before replay. |
| `wl3_players_assign(key,ref,conn,id)` | Server allocator, first free slot or remembered owner; rejects active duplicate identity, changed key on same live connection, and capacity overflow. ID zero binds host. |
| `wl3_players_remove(conn)` | Removes live binding, retains remembered key. |
| `wl3_players_roster(factions[3])` | Client roster writer: entries are 0/1/232 in their positions or -1. |
| `wl3_players_parse(text)` / `format(out,size)` | Strict, bounded, transactional persistence codec. Parsing rejects duplicate factions/keys, invalid tokens, unknown records, missing newline and oversized values. Refuses to overwrite active guest mappings. |
| `wl3_players_load(path)` / `save(path)` | Binary file codec; save writes a sibling `.tmp`, flushes, and atomically replaces final file. Errors are reported, not silently assumed successful. |
| `wl3_players_configure()` | Startup-only debug source initialization. |
| `wl3_players_set_local_reader(reader)` / `wl3_players_set_vanilla_reader(reader)` | Startup-only read provider registration; internal to identity_api. |

All roster/mapping/cache string access uses an SRW lock; no managed call occurs while holding that lock. Snapshot connection addresses are comparison tokens, not retained managed objects. The feature keeps explicit strong GC handles for queued wire buffers and connection/manager objects. Feature detours and packet queues run on Unity's managed network/main thread; the Steam ID side cache has a separate lock. The read provider requires an attached runtime thread and returns cached state otherwise. Unknown/pending identity is never silently interpreted as guest A.

The roster is populated by `identity_assign` in 3P sessions. In MaxPlayers=2, a read-only provider deduplicates the four vanilla lobby/gameplay reference lists into host/guest slots, checking the actual inflated List layouts. This observation requires an attached game thread; unattached native callers receive no vanilla roster. The 3P roster is native and can be snapshotted from any thread.

## Features

* `identity_api`: read-only local faction provider in either mode.
* `identity_faction232`: mandatory REQUIRES_3P. Constructor sets numberOfFactions=233 before four arrays allocate. Init clones serialized RemotePlayer with Object.Instantiate, changes faction/name/parent, preserves hatesParty/hates, builds all five replacement arrays before publication, uses GC roots and write barriers. Query hooks normalize 232 only for hostility, never ownership. See source declarations for byte guards.
* `identity_assign`: mandatory REQUIRES_3P; depends on faction plumbing. Network binding, local-reference correction, event gate, persistence, Steam/debug keys.
* `identity_orphans`: mandatory REQUIRES_3P; depends on assignment. Fixes saved owners before squad spawning. Single-player's existing ChangeAllPcsToHostFaction handles this already.

With MaxPlayers=2, the 3P behavior features are skipped. Every hook forwards unchanged when inactive. Exact-byte/signature/offset/post-init failure rolls back the feature through the framework, and a mandatory startup failure disables all 3P features. Runtime faction initialization failure keeps/reverts the original arrays and calls `wl3_fail_closed`: MaxPlayers and installed hooks remain unchanged. StartHost, StartClient and the connection gate refuse further 3P admission with a restart-required log. The version suffix becomes `+3p-unavailable`.

## Protocol v2 (hardening h1)

UNET reliable channel 0; frame is little-endian **u16 payload length**, **u16 0x7E31**, then ASCII payload without NUL. Payload limit 240 bytes. Frames are deliberately below normal UNET packet size and do not require fragmentation. Receive hook removes only control frames; ordinary concatenated frames retain ordering and go through the original handler. No chat handler, text widget or profanity filter participates.

| Direction | Payload | Meaning |
|---|---|---|
| guest -> host | `WL3I2 H p2 <fingerprint8> -` | Hello using transport Steam ID or direct fallback. |
| debug guest -> host | `WL3I2 H p2 <fingerprint8> guest-a` / `guest-b` | Debug stable identity, honored only when host DebugHooks=1. |
| host -> specific guest | `WL3I2 A p2 <fingerprint8> 232 _lid3 7` | Assigned faction, own session reference and present roster bit mask. Bits: 1 host, 2 A, 4 B. |
| host -> assigned guests | `WL3I2 R 3` | Current roster; accepted only after a compatible assignment. |

The lobby suffix is `+3p-p2-<fingerprint8>`. `game/protocol.c` computes eight lowercase hex digits using FNV-1a32 over sorted, NUL-terminated schema tokens **and the names of linked production REQUIRES_3P features**. Debug/local-only features are excluded; reduced production builds differ. Both HELLO and assignment must match the epoch and complete fingerprint before binding or replay. Old WL3I1 peers are rejected. A rejected control frame also stops the rest of its containing packet. MaxPlayers=2 retains the vanilla version and sends no identity negotiation. This is a compatibility checksum, not cryptographic authentication.

**How to bump:** every wire layout, meaning, native carrier encoding, quorum or save-owner semantic change must increment its `name:version` entry in `game/protocol.c`; add an entry for a new protocol. Change `WL3_PROTOCOL_EPOCH` for incompatible negotiation/framing changes. Update this document and `docs/PROTOCOL_IDS.md` in the same change. Do not merely change a display mod version. The manifest covers identity, departure, round/waiting sync, conversation and ownership controls, owner tables, exit masks, ticket/echo semantics, save quorum/ownership and rejoin. The exact token list in protocol.c is authoritative.

The server accepts only HELLO from a guest; attempted assignment/roster frames disconnect that sender. Assignment is sent only over that guest's connection. Clients accept only their connected upstream. Conflicting repeat assignments, malformed control frames, invalid debug slot, duplicate stable IDs, unbound server, overflow, and timeout disconnect with `identity_assign disconnect: ...`. A typed chat message cannot set the binary message type. This is connection-bound authority, not a cryptographic protocol; a compromised host remains authoritative as in vanilla.

No game logs/chat messages contain control payloads during normal dispatch. Mod diagnostics record binding and roster facts. Enabling UNET's own raw `logNetworkMessages` can dump outgoing packet bytes before transport; this diagnostic mode is outside the chat pathway and should remain disabled for normal play.

The stable key is `steam:<uint64 CSteamID>` from SteamConnectionMap.Add on the host, never a client-supplied Steam number. `_lidN` is not persistent. Debug keys are `debug:guest-a` / `debug:guest-b`. Direct connect without slots uses `direct:<connectionId>`; that fallback cannot promise account-stable reconnects when connection IDs reorder. The two last slot owners persist beside the executable in `WL3MPFix.players.ini`; t06 local runs use the isolated instance directory. No file is written just by reaching the menu.

```text
WL3PLAYERS1
1=steam:111
232=steam:222
```

A new single guest gets 1. Remembered B keeps 232 even if it reconnects alone. A replacement guest can occupy a disconnected slot and replaces its remembered key. Two returning guests retain 1/232 in reverse connection order, provided nobody replaced those slots. Persistence is host-local, not per-save: hosting unrelated campaigns shares the mapping.

## Join timing and gate

1. `StartHost` establishes host identity before calling vanilla host startup. `StartClient_InXile` clears old bindings; its call to the folded remote getter is redirected to return -1. No shared stub is hooked.
2. `OnStartClient` captures manager and leaves a guest pending before publishing OnStartClientEvent. `OnClientConnect` roots upstream and sends HELLO before original ClientConnected publication. Tickets may exist here; t04 must keep ranges independent of faction assignment.
3. Server `ConnectionStage.ExecuteStage` creates PlayerReference(conn,-1), binds NetworkConnectionToClient and emits the reference-created event. The constructor detour captures the authoritative `_lidN`; it assigns only once HELLO and reference both exist. Replica constructors with -2 are excluded.
4. Guest `NetworkConnection.HandleBytes` copies and queues ordinary wire packets while pending, **before** deserialization or pooled EventInfo dispatch. The queue holds at most 64 buffers / 1 MiB, with strong GC roots. `get_IsLocalPlayer` returns false before binding. On assignment, localFaction and reference/roster are installed first; queued buffers then enter the original receive path in order. Reference events execute synchronously in their normal pool lifetime. Only the matching reference sets Lobby.MyPlayer. A reference event that bypasses this pending wire gate fails closed. Never queue a pooled EventInfo merely by rooting it: live evidence showed UniqueId/version invalidated before replay.
5. The server's ConnectionStage waits on the reference-created response and version/approval checks before LobbyEntryStage. Thus no lobby-ready/gameplay entry request from an unbound guest passes this gate. LobbyEntry -> ReadyCheck -> GameplayEntry / ClientLobbyAutoAdvancer use the correctly identified MyPlayer.
6. Character creation, LocalPlayerPartyInput/RegisterPc and save scene-entry occur after this gate. Their remaining binary ownership assumptions are next-wave work, listed in FACTION_SITES.md; identity timing alone does not implement those systems.
7. NetworkClient.UpdateClients checks both waiting client and pending server-peer deadlines (20 s). OnStopClient clears roots, buffers and binding and advances a session generation. Replay detaches each buffer before calling game code; reentrant teardown releases the remaining queue once and aborts the old packet tail. NetworkConnection.Disconnect (1D685D0) and public Dispose (1D68A50) retire server bindings even when PlayerReference.Dispose is inlined or never called. Rejection/timeout retires pending records before disconnect, preventing a second delayed timeout. PlayerReference.Dispose remains a backstop. Assignment survives ordinary scene changes/re-entry because it is connection-scoped. Repeating HELLO resends the same assignment.

**Corrected t02 finding:** both claimed inline copies are Ghidra tail-call expansion. Actual OnConnectionContinueClicked at F6D8F0 jumps to OnJoinGameClicked at F6D901; OnJoinGameClicked jumps to StartClient at F6DFDE. The only guest store to localFaction found by the binary scan is EDA2EC, guarded by the CALL patch at EDA2E0. OnJoinComplete's direct call is FA1029. Evidence: agents/t05-identity/directjoin-disassembly.txt and startclient-xrefs.txt.

## Orphaned saved characters

Before `ToGameSpawnLocalSquadStage.VerifyFactionsForMultiplayerGame` (2B98F80), iterate checked `Game.pcData` dictionary entries. Change PcData.faction 232 -> 0 if B is absent. Do this before the normal spawn loop matches saved faction to each player's spawn request. If any 232 existed, bypass vanilla's automatic 50/50 repartition, which would otherwise overwrite that decision when no faction-1 character exists. A later reconnect does not automatically reclaim these characters. Character trade/reclaim UI remains ownership task scope.

No binary `CmdEnsureCharacterOwnership` / `OnClientSwapOwnershipOfPc` is called. Those flip host/client and would lose a distinct B owner. The stored PcData change travels through ordinary spawn and RegisterPc; no live party list is modified directly. Single-player takes the separate existing ChangeAllPcsToHostFaction path.

## Integration checks

Build/tests and real-image declarations do not prove a three-peer join. Verify HELLO/reference arrival in either order, both opposite-order reconnects, a replaced guest, pending timeout, explicit guest-B debug source, scene re-entry, and save load with B absent. Confirm each guest's MyPlayer and localFaction; then implement remaining ownership/combat/UI tasks. The original main-menu smoke proved runtime faction allocation/clone and activation only. Fix round 1 subsequently verified all three clients in staging, distinct local references and 0/1/232 factions, unchanged A identity after B joins, B leave/rejoin retaining 232, and A leaving while B stays. Final run: `testdata/runs/20261007-223852-096825`; see `three-lobby-PASS.json` and per-instance `screenshots/fix1-lobby.png`. Remaining-client lobby lists still retain departed remote references, and the host logs a LobbyPlayerStaging.OnServerDisconnect index exception during optional leave testing. Those lobby/UI cleanup issues are not fixed here. No gameplay/character creation or distinct-account Steam join was tested.


## Fix round 2: gameplay replication and rejoin

`identity_diagnostics` is a DEBUG_ONLY + LOCAL_ONLY read-only harness extension: `identity_net_state [netId]`. It reports actual connection ready/disposed flags, player-controller identities and identity observer lists. UNET identity local/authority flags belong to network objects; use `state` / Mob.faction for ranger ownership. No diagnostic receive hook or exception interception remains in the final build.

The reported stale-B movement/AP behavior was reproduced in the prerequisite-only build, which lacks ownership/spawn fixes and gives B no faction232 character/selection. All connections were ready and all PC/input observer lists contained0/1/2, but vanilla UI/Mob callbacks threw while processing updates. Full ownership builds correctly deliver host/A combat movement and AP to B. Do not use the foundation-only build as a playable3P gameplay build, and do not suppress these errors in the transport.

`identity_rounds` mirrors `CombatZone.round` (+D4), a plain server-local field with no vanilla round SyncVar/RPC argument. Registered type **0x7EA0**, reliable channel0, host-to-client only, exactly8 bytes: little-endian u32 zone netId followed by i32 authoritative round (0..1000000). The host broadcasts active-zone snapshots once per second. Receivers authenticate the current host via netmsg, locate the local zone by netId and set only round. Unknown/unspawned zones are ignored and periodic retry handles late scene arrival. MaxPlayers2 remains unchanged. This is eventual state convergence, not an atomic AP/round packet.

`identity_rejoin` hooks LobbyController.OnNewClientConnection (F9B7D0) and PartyInventoryManager.OnLeavingGameplay (7E63A0), both exact-guarded, mandatory3P. An Unknown approval is promoted to Approved only while the local reference is the server's InGame reference; explicit denial and subsequent version checks remain. After identity binding and normal lobby scene/entry checks, the host uses SaveGameToMemory(midMap=true), ConvertSaveDataToFinalFormat, GetMemoryStream/GetHeaderFromLoadedData, and SaveLoadManager_OnServer_SendLoadDataOnAllClients. Native coroutines run on Unity's main thread. After transfer, OnServerExitGameplayAndReEnter rebuilds the session from the received data. The active rejoin is serialized and bounded by180 seconds. Managed failures log and abort the joining peer; retained handles/work are cleaned up. No persistent save path is used.

The inventory hook keeps the shared party inventory intact for a remote guest's departure. It preserves the original for the local reference and for a server-player/global exit. Without this guard, a later save snapshot throws at SaveData ctor10D013E because the shared inventory was cleared. This is separate from t08's live-PC preservation/reconciliation and does not edit its files.

Final proof: `testdata/runs/20261008-034403-994239`. Three peers agree on host/A moves and AP, and round2. B leaves, a native save transfer completes with `peers=3 acks=[0:5,1:5,2:5]`, and B returns as232 with its named character Bronco. All peers return to Gameplay. The existing t08 reconciliation is in that full build.

**Rejoin limitation:** this is a whole-session scene reload. The final test ended the current encounter and placed the party at scene entry positions; it does not preserve an uninterrupted combat turn or exact combat positions. Quest/NPC/loot continuity beyond the serializer's normal output was not separately audited. Distinct-account Steam rejoin and failure/cancellation edge cases remain unverified. A2P control with all3P features disabled instead enters LoadingExit/disconnect UI and rejects direct rejoin.

## Hardening h1: transaction result and owner rollback

Iterator termination is no longer success. The converter and transfer MoveNext detours observe normal completion and exception unwinding for the exact rooted iterator. A wrapper around d__88.MoveNext's call at RVA1295196 preserves ui_waiting's shared manager.Update hook, records `<transitionId>5__2`, and requires that exact sender to reach state6 with validation callbacks for every original peer. A changed reference/connection roster, reset, missing sender, wrong transaction, exception, watchdog timeout or terminated iterator without this proof calls fail_join. Cleanup stops the iterator, resets its sender manager, clears SendInProgress, releases retained roots and disconnects the joining peer. The successful native re-entry invocation is also exception-checked. No additional UNET receive hook was added.

Owner-map checkpoint API (main thread): `wl3_identity_set_owner_checkpoint(callback)`, declared in `players.h`. The callback returns nonzero on success and receives action BEGIN1, COMMIT2 or ABORT3 plus a nonzero u32 token. BEGIN must retain the full existing intended-owner map/count without replacing an outstanding same-token backup; ABORT restores that backup; COMMIT discards it after successful reentry. Failed transfer, OnStopClient and a 200-second receiving-peer deadline abort. A callback must survive native scene-reset notifications until the transaction terminates.

Registry message **0x7EA1** carries the same lifecycle to all guests: exactly five bytes, u8 action followed by little-endian u32 token. Only authenticated host traffic is accepted. BEGIN precedes native save packets on reliable channel0. Duplicate/stale terminal actions are ignored. A checkpoint failure fails closed. The host requires every current guest's SendBytes to accept BEGIN before starting snapshot work; normal transfer quorum is still required later.

**Integration prerequisite:** when own_save is linked, it must register this callback before gameplay rejoin. Without it, rejoin refuses before snapshot conversion/load. This guard is necessary: an actual-source offline probe confirmed LoadSavedDataIntoGameSingleton's ownership hook replaces sparse live runtime IDs with saved indices before reentry, so a later failed transfer otherwise leaves the old world with the next world's owner map. The small owner-side implementation and regression requirements are in `agents/t05-identity/H1_OWNER_HANDOFF.md`; registration status is recorded in the h1 report. Lobby joining is unaffected by this prerequisite.

## Fix3: creation rejoin with edited characters preserved

t05-identity-D20 supersedes t15-fieldfix-D3/D7: creation rejoin is accepted. This implementation uses the approved whole-session reload fallback. A bounded three-peer hot-join probe reproduced correct netIds/owners after targeted scene/player/readiness setup, but empty equipment, missing creation state and NPC initialization errors on the returning peer. A reliable single-client world/transition pipeline remains separate work.

`own_creation_resume` freezes each open editor before the host snapshot. Each present guest sends a connection-authenticated acknowledgment after applying/synchronizing its current editor through the native `SyncCharacterDataForMultiplayer` path. That path publishes the edited PcData; its server handler copies it synchronously before the following reliable-channel acknowledgment. A returning guest with no open editor acknowledges without replacing its last host-recorded panel. Snapshot work waits for all present seats, preserves the existing transaction/quorum/owner-checkpoint gates, and aborts cleanly on capture failure.

The host retains the actual `SaveData.pcs` array with a GC handle. PcData's native constructor captures name/customization/portrait/voice, attributes and remaining points, skills, perks (including background/quirk), abilities, status and equipped items including the starting weapon. Creation spawning is redirected through the existing saved-party spawn path with these exact records; it never creates fresh starter data. Preset application is suppressed during restoration. Each peer reopens `ShowForNewGame` on its own recreated ranger, restores its recorded panel, and starts a fresh zero-vote readiness generation. Normal Ready/Yes controls and native validation remain required. Native staged-list order may change; t15's captions still read the actual actor's faction and name.

Two additional native binary-ready consumers are corrected in own_ready: `CharacterCreationWindow.CanGoToPanel` (A36E00) uses the local seat's vote and the existing allowed-panel list; `OnCloseClicked` (A3A2E0) gets a synchronous, no-notify projection for B's legacy client-toggle read, restored in a finally block. A ready A cannot lock B's editor, or vice versa. MaxPlayers2 forwards unchanged.

Protocol **0x7EA3**, shared registry/reliable channel0, wire version byte1:

| Kind | Direction | Payload after version/kind bytes |
|---|---|---|
|1 editor position|C2H|i32 panel enum0..9, i32 owned runtime ID (10 bytes total)|
|2 begin|H2C|u32 token, three i32 panels, three i32 selections (30 bytes)|
|3 restore/show|H2C|same30-byte record, matching token|
|4 abort|H2C|same30-byte record, matching token|
|5 editor frozen/data flushed|C2H|u32 token, i32 panel, i32 selection (14 bytes); panel-1 means no current editor and retains host cache|
|6 capture failed|C2H|u32 token (6 bytes); host aborts before snapshot|

All integers are little endian. Source faction comes from the live connection, never a packet claim. Selected IDs must belong to that sender; malformed, foreign-source and stale-token messages do not mutate the snapshot. Editor position is refreshed every250ms while editing; BEGIN obtains a fresh synchronized position from surviving editors. The returning player's edits/panel are preserved as far as the host received them before departure. 0x7EA2 remains reserved but is no longer sent or registered as a creation-refusal handler.

Main-thread API in own_api.h: `resume_begin(token)` returns1 ready, -1 awaiting acknowledgments,0 failure; `resume_snapshot(saveData)` retains validated edited records; `resume_seed()` restores their dictionary entries before saved spawning; `resume_finish(success)` broadcasts restore or abort; `resume_tick()` tracks editors and performs deferred reopening; `resume_active()` suppresses starter resets. These functions are prefixed `wl3_own_creation_`. `wl3_own_creation_reset_ready()` starts a fresh host-issued creation ballot after reopening. Rooted records are released on restoration or abort.

Compatibility entries: creation-control:5, creation-resume:3, rejoin-transaction:4, save-owner-semantics:4. The old creation-rejoin-refusal entry is removed. All peers need the matching fingerprint. Gameplay rejoin retains the existing whole-session reload: it can end combat and place the party at scene entry; it is not uninterrupted hot join. The owner checkpoint described above is now registered by own_save and is exercised by the ownership abort tests and live rejoin.
