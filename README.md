# WL3MPFix: three-player co-op for Wasteland 3

WL3MPFix lets three players play Wasteland 3 co-op: a host and two guests. The third player gets what the second
player has in the base game:
- their own ranger from the very start;
- their own turn in combat;
- their own seat in conversations;
- their own portrait panel, color and map markers;
- their own lobby slot and ready toggle;
- their own column on the squad screen.

It also fixes a long list of base-game bugs, in co-op and in single player (see "Fixes"), adds a Mod Options tab with
optional rule changes such as "Free Respec", "Shared XP" and "Shared player turns", and adds pings: markers on the
ground that every player sees.

The mod is one file, `winhttp.dll`, in the game folder. It changes the game's code in memory while the game runs and
doesn't change any of the game's own files. Apart from the game's own multiplayer connection to the other players, it
sends nothing anywhere: it doesn't check for updates or upload anything.

## Requirements
- Windows, and Wasteland 3 on Steam, game version 1.6.9 (build 1.6.9.420.309496, shown on the main menu).
- The mod checks the game's `GameAssembly.dll` each time the game starts. With any `GameAssembly.dll` other than Steam
  1.6.9's (after a game patch, from another store, or one that another mod has changed), it turns itself off: the game
  runs as it would without the mod, and `WL3MPFix.log` says why. GOG hasn't been tried; Xbox Game Pass isn't
  supported.
- Steam Deck and Linux (Proton) haven't been tried.
- Every player in a session needs the same version of the mod. The exception is two-player mode (see "Two-player
  mode").

## Install
1. Close the game.
2. Copy `winhttp.dll`, `CollectLogs.bat` and `CollectLogs.ps1` into the Wasteland 3 folder, next to `WL3.exe`. On Steam
   that's usually `C:\Program Files (x86)\Steam\steamapps\common\Wasteland 3\`. If the folder already has a
   `winhttp.dll` from another mod, the two can't be used together: replacing it removes that mod. If it has a
   `version.dll` from WL3MPFix 2.0.0, delete that (see "Update").
3. Optional: copy `WL3MPFix.ini` there too. Without it the mod uses its defaults.
4. Start the game the usual way.

To check that it works, open `WL3MPFix.log` next to `WL3.exe`. Its first line contains `WL3MPFix <version> loaded`,
and a later line ends in `effective MaxPlayers=3` (`=2` in two-player mode). The game's Options window also has a Mod
Options tab.

While it runs, the mod writes these files next to `WL3.exe`:
- `WL3MPFix.log`, the log of this launch, and `WL3MPFix-prev.log`, the previous launch's (so restarting after a problem
  doesn't lose it);
- `WL3MPFix.players.ini`, on the host: which Steam player is the second player and which the third, so they get the
  same seats next time;
- `WL3MPFix.ini`, when you change a setting in Mod Options.

### Update
Close the game and replace `winhttp.dll`, `CollectLogs.bat` and `CollectLogs.ps1` with the new version's. Keep your own
`WL3MPFix.ini`: the one in the download has only the defaults, and would reset your settings. Everyone you play with
needs to update too.

From 2.0.0: version 2.0.0 was `version.dll`, and 2.0.1 is `winhttp.dll` (some Windows 11 builds never load a
`version.dll` placed next to `WL3.exe`). Delete `version.dll` from the game folder, then copy in `winhttp.dll`. If both
are left there, only one of them runs, and `WL3MPFix.log` says which file to delete.

New versions are published on this mod's GitHub Releases page, the page you downloaded this from.

### Uninstall
Back up your save folder, `Documents\My Games\Wasteland3\Save Games`, first: three-player saves need the mod (see
"Saves"). Then delete `winhttp.dll` from the game folder (and `version.dll`, if 2.0.0's is still there), which turns
the mod off. You can also delete
`CollectLogs.bat`, `CollectLogs.ps1` and the files the mod writes (listed above).

## Settings (`WL3MPFix.ini`)
The file is optional. The one in the download has the defaults:
```ini
[WL3MPFix]
MaxPlayers=3
LogLevel=info
```
- `MaxPlayers=3` (the default) is three-player mode. `MaxPlayers=2` is two-player mode, which also works with friends
  who don't have the mod (see "Two-player mode").
- `LogLevel=info` is the default. `LogLevel=debug` writes far more detail to `WL3MPFix.log`, which helps when reporting
  a bug.
- The Mod Options settings use `1` for on and `0` for off. Their names are in the table under "Mod Options".
- Edit the file while the game is closed: the mod reads `MaxPlayers` and `LogLevel` when the game starts.

The format is strict. Keep every setting under the `[WL3MPFix]` line, one per line as `Name=value`, and put comments on
their own line, starting with `;` or `#`.
- If a line breaks that format (an empty value, a line without `=`, a value with a space in it, a comment after a
  value, or a `[` without its `]`), or `MaxPlayers` or `LogLevel` has a value the mod doesn't accept, the mod ignores
  `MaxPlayers` and `LogLevel` and uses their defaults. The log then says `Config invalid`.
- A Mod Options setting counts as on only when its value is exactly `1`, so a comment after it turns that option off.

## Playing

### Hosting
Host a co-op game the usual way (Multiplayer → Host) and invite two friends. In three-player mode the lobby has room
for three and shows an empty slot for each free seat. Direct Connect works too: the host picks Direct Connect → Host,
and the guests pick Direct Connect → Join and enter the host's IP address.

### Character creation
All three players get a ready toggle and a preview slot. In a new game each player starts with their own ranger. The
party limit is still 6, with at most 4 of them rangers you create (the rest are companions).

### Combat
Player turns go host, then the second player, then the third player, then the enemies. You can act only in your own
turn, unless the host turns on "Shared player turns" (see "Mod Options").

In three-player mode, while you aim a grenade, an aimed ability, or a shotgun, flamethrower or rocket launcher in
attack mode, the other players see your character lean out of cover too. That doesn't happen while it holds a melee
weapon or no weapon. The attack then starts at almost the same moment on every screen. Cancelling the aim
(right-click, Esc, or leaving attack mode) brings the character back into cover on every screen, which the base game
didn't always do.

### Pings
Alt + right-click a spot on the ground. Everyone sees a marker there for a few seconds, in your color and with your
name, and hears a short sound.
- The click is used only for the ping, so your character doesn't move.
- There's no ping while you're aiming an ability (Alt + right-click cancels the aim, as a plain right-click does), in
  conversations and cutscenes, or on the world map.
- Each player can ping at most 3 times every 3 seconds.
- In single player only you see them.

### Conversations
Anyone can start one. The others can join if one of their characters is within 30 m of whoever you're talking to (the
game's own range for adding another player): by clicking the same character, or through an invite. When another player
suggests a response, their Steam picture appears next to it, with a ring in their color (without a Steam picture, a
colored circle with their initial).
- While you hold control, the button at the bottom of the conversation (the base game's "Give Control") says what a
  click does: "Invite P2 …" or "Transfer to P3 …" (P2 and P3 are the second and third player).
  - With nobody else in the conversation, a click invites the player named, and Shift + click (either Shift key)
    switches to the other player.
  - With someone else in it, a click hands them control, Shift + click switches which player is named, and Ctrl +
    click invites a missing player instead.
- If an invite can't work, a short orange note on the left says why: too far away, in another conversation, no answer,
  and so on.
- With other players in a conversation, the game holds the chosen response on screen for a moment so everyone sees it.
  That's the game's own multiplayer conversation response time, under Options → Interface (at least 1 second, default
  3). The setting of whoever picks the response is the one that counts, so lower it if conversations feel slow.

### Squad screen
The squad screen (party management) gives each player their own column. "Move" goes host → second player → third
player, and every player present must accept before a change is applied.
- In three-player mode, loading a save doesn't stop on the squad screen: everyone keeps the characters they had, as if
  everyone had pressed Ready. To change who plays whom, use Esc → Manage Squad (any time outside combat and
  conversations).
- The squad screen still appears when there's something to decide, for example when three players load a two-player
  save (the third player has no ranger yet). If a player is missing, the host controls their characters as usual.
- The host can bring it back for every load with the "Show squad screen when loading (co-op host)" option.

### If a player drops out
In three-player mode the game carries on for the others, and the host controls the missing player's characters. The
missing player can rejoin at any time and gets their characters back. Rejoining reloads the current area for everyone,
which takes a few seconds:
- during character creation, everyone's edits (the returning player's included) are kept, each player returns to the
  screen they were on, and everyone has to press Ready again;
- during play, a fight in progress ends and the party goes back to the area's entrance.

### Saves
Saves remember who owns which character. A three-player save loads with two players too, and the host controls the
missing player's characters until that player returns. A three-player save loaded in single player keeps its owners
for the next co-op load.

A save with a third player's characters needs the mod. Without it, the game doesn't spawn the third player's
characters, and the next save (an autosave included) loses them and their gear. If a game patch turns the mod off,
don't load three-player saves until a version of the mod for that patch is out. Two-player and single-player saves load
without the mod.

## Mod Options
Open Options → Mod Options. Each option is saved in `WL3MPFix.ini`:

| Option | Name in `WL3MPFix.ini` | Default |
|---|---|---|
| Show squad screen when loading (co-op host) | `ShowSquadScreenOnLoad` | off |
| Free Respec | `FreeRespec` | off |
| Lone Wolf | `LoneWolf` | off |
| Party-wide skills (Weapon/Armor Modding, Barter) | `PartyWideSkills` | on |
| Leave areas without gathering the party | `ExitWithoutGathering` | off |
| Shared player turns | `SharedPlayerTurns` | off |
| Two-way line of sight | `TwoWayLineOfSight` | on |
| Recover after combat | `RecoverAfterCombat` | off |
| Shared XP | `SharedXp` | off |

- In co-op the host's settings apply to everyone. Guests see the host's values grayed out, and the tooltip says "Set
  by the host".
- In single player your own settings apply.
- For two-player mode, see "Two-player mode".
- Restoring the defaults on this tab asks first. It also clears a "Lone Wolf" set for the next campaign, but never
  turns off a campaign's Lone Wolf.

Each option below starts with its tooltip.

### Show squad screen when loading (co-op host)
> Show the squad screen when the co-op host loads a save. Three-player mode only.

### Free Respec
> Respec owned rangers and companions from their character sheet outside combat, and make the Ranger HQ retraining
> free (no cost, and the next retraining does not get dearer). Followers that need a skill may leave, as with native
> retraining.

- The Respec button is on the Skills and Attributes pages of the character sheet. Ranger HQ retraining is under Manage
  Squad / roster → Retrain; hiring new rangers costs as usual.
- A respec is the game's own retraining. Attributes go back to 1 each, and skill points (ranks from skill books
  included) and bought perks are refunded, ready to spend again. Level, XP, items, background, quirks and story choices
  stay. Buying a skill rank again can give its bonus items again.
- Finish or cancel any points you're in the middle of spending before pressing Respec. The host can respec a missing
  player's characters while controlling them.

### Lone Wolf
> With 3 or fewer rangers and companions in the squad, skill points are doubled: twice the level/Intelligence budget,
> and skill books and quest skill points received while it is active count double. Permanent for this campaign once
> turned on. While the squad has more than 3 characters it pauses (nothing new is doubled, points already given are
> kept) and it tops everyone up again at 3 or fewer.

The row's title shows its state, for example "Lone Wolf (active, permanent)" or "Lone Wolf (paused: 4 characters in
the squad)".
- Animals, summons and the Kodiak don't count toward the 3. The doubling covers levels already gained, and shows at
  once on every player's screen.
- A skill book gives +2 ranks instead of +1 (never above 10). Later level-ups don't take doubled points back.
- The setting is kept in the campaign's saves, so it doesn't matter who hosts. A save from before it was turned on
  loads with Lone Wolf as it was in that save.
- While it's paused, books read stay +1, and recruiting is never blocked. The top-up includes anyone who joined in the
  meantime.
- Turned on from the main menu or the lobby, it applies to the next campaign you load or start that doesn't have it
  yet. `LoneWolf=1` in the ini does the same, and the mod sets it back to `0` once a campaign has taken it.
- Two-player saves made with it on should still load without the mod (see "Saves"). If such a save is saved again
  without the mod, the campaign loses Lone Wolf (points already given stay), and skill-book bonuses from before then
  count as normal points.

### Party-wide skills (Weapon/Armor Modding, Barter)
> Weapon Modding, Armor Modding and Barter use the best value in the whole party, whoever's character has it.

For Barter that covers prices (buying, selling, junk), the "+X% / -X%" price text and the merchants' barter-locked
top-shelf items, and the price you see is the price you pay. The modding window's "Highest skill level" panel shows
whose skill is used. Turned off, the game's normal rule applies: only your own characters count, and the selected
character for top-shelf items.

### Leave areas without gathering the party
> Leave an area through an exit without gathering the party near it (vanilla needs everyone within about 30 m). The
> travel options at the Broadmoor secret hatch, Morningstar at Ranger HQ and the Aspen lift stop waiting for everyone
> too. Combat still blocks both, a conversation still blocks an exit, and everyone travels together.

### Shared player turns
> In combat, all players take their turns at the same time. Moves happen at once; other actions go one at a time.
> Enemies act once everyone has ended their turn.

It needs three-player mode, and works with two or three players in the game; a missing player counts as having ended
their turn. Turning it on or off takes effect from the next player turn.
- Attacks, abilities, using items, reloading, crouching, Ambush, using doors, containers and other objects, and talking
  go one at a time, in the order they were given. While your action waits, the top of the screen says "Queued behind
  <name>'s action...".
- An action that can no longer happen (its character is down, its target is gone, the fight is over) is dropped, and
  "Action cancelled: <reason>" shows over the character. The same happens to an attack, reload, crouch or Ambush that
  the character doesn't have the action points (AP) for on the host's screen. A waiting ability still goes off if its
  target moved out of range or sight in the meantime.
- You see the square each other player is pointing at, in their color. Other players' walks and their attacks on
  others don't move your camera (enemies, turrets and attacks on your own characters still do). A shot doesn't wait for
  the camera to pan to the shooter: the camera catches up while the shot plays.
- After you end your turn, "Waiting for <names>..." shows who is still acting. If one of your actions is still queued
  when you press End Turn, it runs before your turn ends. Turrets fire at the start of the shared turn.
- After every move, every screen takes the character's square and AP from the host's, and after every other action its
  AP, so two players acting at once don't see a character in different places or with different AP.

### Two-way line of sight
> In combat, both sides use one line-of-sight rule: if an enemy can see you, you can see it, and the other way round.
> You see every enemy that can shoot you or that you can shoot, and rooms you can see into are lit. Takes effect from
> the next fight.

An enemy that hits one of your characters shows for a moment, and downed characters have no sight, as in the base
game.

### Recover after combat
> After every fight you win, the characters in it get what the Ranger HQ doctor gives: everyone gets up, heals to full,
> and loses injuries and the other effects a doctor cures.

- It's free. Drug and weather effects and radiation stay, as at the doctor.
- Characters still in another fight nearby are left alone, and so is the Kodiak (the game itself gives a downed Kodiak
  1 repair point after a won fight).
- Nothing changes after a lost fight, or when the party leaves the area in the middle of one. Two fights that join
  count as one, recovered once it's won. Turning the option on during a fight applies to that fight.

### Shared XP
> Every ranger and companion has the same XP: whenever one gains XP, and when a save loads, everyone below the highest
> is raised to match.

- It covers every kind of XP: kills, quests, conversations, skill checks such as picking a lock, world map rewards and
  scripted rewards. After a kill everyone ends where the character with the best XP bonus would have.
- Characters who are raised level up as usual, with the points that come with it. Turning the option on in a game
  lines everyone up at once.
- Nobody loses XP, and XP gained this way stays if you turn the option off.
- Rangers waiting at Ranger HQ keep their own XP. Back in the squad, they catch up (like a companion who joins below
  the others) at the next XP anyone gains, or at the next load or area change.
- The Kodiak isn't affected.

## Two-player mode (`MaxPlayers=2`)
Two-player mode lets you play with a friend who doesn't have the mod. Set `MaxPlayers=2` in `WL3MPFix.ini`, and so
must every other player in the session who has the mod. The three-player changes are then off, and the lobby is the
base game's two-player lobby, so a friend without the mod can join. Players on different versions of the mod can play
together this way too.
- The fixes on the host's game still apply, and so do the Mod Options, with three exceptions. "Shared player turns" is
  grayed out, and "Show squad screen when loading (co-op host)" only matters in three-player mode. "Two-way line of
  sight" is off for the session unless both players have the same version of the mod (the tab says so).
- What the host does (respecs, free retraining, Lone Wolf points, leaving areas) reaches the other player through the
  game itself. A player without the mod keeps the game's own menus, costs and prices on their side. "Shared XP" and
  "Recover after combat" should work even if the other player doesn't have the mod, but haven't been tried in a real
  game yet. With "Leave areas without gathering the party" on and a friend who doesn't have this version of the mod,
  the travel options work when the host does the talking.
- Some things need the same version of the mod on both PCs, and stay as in the base game otherwise: pings, "Two-way
  line of sight", keeping characters' positions and doors in step between the two screens, two players looting
  different containers at once, and refilling a grenade slot from the inventory when End Turn is pressed while its
  last grenade is still in the air.
- Fixes for what happens on one player's own PC, such as the out-of-ammo freeze and the bugs a guest sees only on their
  own screen, help only the players who have the mod.
- Loading a save shows the squad screen as in the base game, and a guest who drops out can't rejoin a running game.

A three-player save loaded in two-player mode gives the host control of the third player's characters, with all their
gear. Every save still records them as the third player's, so they go back to that player the next time all three of
you play in three-player mode.

## Known limitations
- After every use of a door, every screen is set to match the host's, but now and then a door can still end up open on
  one player's screen and shut on another's. Using the door again puts it right on every screen.
- While a turret takes your turn because all your characters in that fight are down, the game may select one of your
  characters somewhere else and move the camera to it, once a round.
- Joining a game in progress for the first time, rather than rejoining, hasn't been tried (for rejoining, see "If a
  player drops out").
- A character whose path is blocked, for example by someone standing in a doorway, keeps trying for up to about 5
  seconds before it stops.
- Players can occasionally be disconnected, and the cause isn't known yet. The mod log records each disconnect, so
  please send everyone's logs when it happens (see "Reporting a problem").
- Steam voice chat for the third player hasn't been tried.
- The mod's own text (the Mod Options tab and its messages) is in English, whatever language the game is set to.
- Not every part of the campaign has been played with three players. If something breaks in a story scene, please
  report it.

## Troubleshooting
- The mod doesn't seem to run, and there's no `WL3MPFix.log` next to `WL3.exe`: `winhttp.dll` isn't in the folder that
  holds `WL3.exe`, or another mod's `winhttp.dll` has replaced it. Version 2.0.0 (`version.dll`) doesn't run at all on
  some Windows 11 builds, which load Windows' own `version.dll` for Wasteland 3: use 2.0.1 or later.
- The mod has turned itself off, and the log has `GameAssembly image gate FAIL: SHA256=… (… ms); unsupported image`
  and `unsupported GameAssembly image: all … features refused; the game runs without the mod`: the game's
  `GameAssembly.dll` isn't Steam 1.6.9's. The game may have been patched or come from another store, or another mod has
  changed the file or it's damaged.
  - A changed or damaged file: Steam's "Verify integrity of game files" puts the original back.
  - After a game patch: look for a new version of the mod (see "Update"), and don't load three-player saves until then
    (see "Saves").
  - `GameAssembly image gate FAIL: cannot hash module file` instead means the mod couldn't read the file at all. Try
    Steam's file check, and report it if that doesn't help.
- The lobby only has room for two, and the log has `!!! THREE-PLAYER DISABLED: effective MaxPlayers=2: …`: the
  three-player changes are off for this launch, for the reason the line gives. If the reason names the `GameAssembly`
  image, see the entry above; otherwise please report it.
- You can't host or join a three-player game, and the game shows "Three-player co-op is unavailable after an
  initialization error. Restart Wasteland 3 and check WL3MPFix.log.", or the log has `!!! THREE-PLAYER FAILED CLOSED:
  host/join refused for this process; restart required: …`: something failed, at start-up or while playing, and until
  the game is restarted it refuses three-player connections. Restart the game on the PC whose log has the line, and
  please report it.
- Friends can't find your lobby, or a guest is refused: everyone needs the same version of the mod and the same
  `MaxPlayers`. In three-player mode each player's `WL3MPFix.log` has a line containing `lobby_capacity MP version=`,
  and the text after `version=` must be the same for every player. Also check whether the host's log has
  `THREE-PLAYER FAILED CLOSED` (see the entry above).
- The log says `Config invalid`: see the format rules under "Settings".
- The log has `Unknown config key: … (ignored)` lines for the Mod Options settings: these are normal
  and can be ignored; those settings still apply.
- The game crashes or won't start: run CollectLogs and report it (see "Reporting a problem"). To play meanwhile, move
  `winhttp.dll` out of the game folder.

## Reporting a problem
1. After the problem, every player double-clicks `CollectLogs.bat` in the game folder before anything else. Each start
   of the game moves the last log to `WL3MPFix-prev.log` and drops the one before, so the log of the problem is gone
   after two more starts. CollectLogs puts `WL3MPFix-logs-<date>-<time>.zip` on your Desktop.
2. If you can, set `LogLevel=debug` in `WL3MPFix.ini`, make the problem happen again, and collect again.
3. Send every player's zips to the same GitHub page (open an issue there and attach them), with who was host, second
   and third player, what you were doing and roughly what time it happened (the logs use each PC's clock). For a story
   or quest problem, add a save from just before it.

What's in the zip:
- the mod's logs from this launch and the previous one, `WL3MPFix.ini` and `WL3MPFix.players.ini`, which hold the Steam
  IDs of the players in your sessions (the number that identifies a Steam account), and possibly their Steam names;
- the game's own `Player.log` and `Player-prev.log`;
- the two newest crash reports in the game's crash folder, whatever their age. They include `crash.dmp`, a dump of the
  game's memory at the crash, which can hold more about you than anything else in the zip;
- the size, date and checksum of `winhttp.dll`, `version.dll`, `GameAssembly.dll` and `UnityPlayer.dll`, the game
  folder's path and your Windows version and build.

Files over 200 MB are left out. File paths in the logs include your Windows user name. Keep all of this in mind before
posting a zip publicly.

## Fixes
These are bugs in the base game that the mod fixes. Some only show up in co-op; the others are fixed in single player
too. For two-player mode with a friend who doesn't have the mod, see "Two-player mode".

### Saves and loading
- Saves grew a little with every load and save. Existing saves shrink the next time they're saved.
- A door that was open when the game was saved kept the room behind it hidden after loading, while enemies inside
  could still see and shoot through it.
- Finster's experiment sensor plates (Sans Luxe Apartments) read wrong after loading a save made with someone on a
  plate.

### Combat turns and AP
- The co-op "out of ammo" freeze: a character who emptied a small magazine (a rocket launcher, crossbow or sniper rifle,
  for example) froze, and you couldn't move, reload, swap or end the turn.
- An enemy turn could freeze for good after a lobbed attack fired from right against a wall.
- A turret went idle while its owner's characters in the fight were down. It now takes its owner's turn and fires on
  its own, as long as someone in the party still stands in the fight.
- A turn was skipped when a player's last character that still had AP went down in their own turn.
- In a two-player game, a fight could stall while all of one player's characters in it were down (with another of
  their characters elsewhere), and downed characters bled out a turn early.
- A player lost AP after another player's turn was skipped.
- AP was lost around End Turn: the carried-over AP, and the AP of an attack or move still running when the turn
  changed.
- A character in a fight who attacked someone outside it paid for that attack again at their next turn start.
- A quick double click to move a character in combat made it run back and forth and pay its AP twice. A second move
  click for that character is now ignored until the move starts (at most about a second); outside combat you can still
  click again to change course.
- The AP bar didn't show the cost of a MedHypo on yourself, or of a melee attack on someone out of reach, right after a
  load or after joining a fight.
- Draw!'s free attack lasted past a weapon switch on a guest's screen.
- The End Turn button stayed on screen after a fight.
- The turn banner faded too early after a quick End Turn.
- A character froze on the host after their Chain Ambush shot ended a fight.

### Enemy attacks
- Enemies hit you through walls with lobbed abilities (the Razorback's poison spine at Ranger HQ, for example). They
  now need real line of sight, and can still move into view and attack in the same turn.
- Enemies shot through a destroyed doorway obstacle (such as the ice walls in the Warrens) while staying hidden.
- Scorpitron's Lock On and some enemy mortar and rocket strikes landed far from their marker.

### Moving and the Kodiak
- Characters were left behind on one player's screen after a ramp, a doorway or a crowd briefly slowed them down.
- Characters could end up in different places on different screens after walking. When a player's character stops
  outside combat, the other screens now put it where its owner's game has it.
- The Kodiak was pulled into fights far away, which left the turn waiting on a Kodiak nobody could control. It now
  joins a running fight on its own only when a player's character in that fight is within 30 m of it, and not while one
  of the host's characters is fighting somewhere else; scripted joins and fights that merge work as in the base game.
  If none of the host's characters are in a fight the Kodiak joins, the host still gets its turn: the camera jumps to
  it and End Turn works as usual.
- The Kodiak refused to drive next to someone wandering by, and someone it pushed out of its way stayed on their old
  spot on the other players' screens.
- The Kodiak froze on the world map after a window was closed while all of the host's characters were down.

### Items, trading and looting
- Weapon mods failed or vanished after swapping weapons and opening the inventory.
- Items were lost when End Turn was pressed while an item was still being equipped or a thrown grenade was still in
  the air.
- A guest saw an extra grenade, MedHypo or other usable item after its slot refilled from the inventory.
- Armor, trinkets and implants bought in a fight by dropping them on a character in the merchant window were lost along
  with the money. The drop is now refused with the game's "Cannot equip in combat" message.
- Two players couldn't loot different containers at the same time.

### Doctors, story and squad
- Doctors healed and raised only the characters of the player talking to them. Now everyone's are healed.
- Angela Deth's first radio call played twice.
- Manage Squad acted on the wrong character after the screen closed while the retrain question was open.

### Co-op sessions
- Guests couldn't join the host's next lobby after a session until the host restarted the game.
- After an enemy hit with Conductive Beams died, a guest's game could miss the end of the fight or a revive that came
  with it, and that guest was left unable to move.
- The host's screen could stop showing what anyone did, and saving or exiting never finished.
- Attacks from cover started about 2 seconds late on a guest's screen after a character had crouched shortly before a
  fight.

## Source and licence
The mod is open source under the MIT licence (`LICENSE.txt` in the download, `LICENSE` on GitHub). The source is on the
mod's GitHub page, and `BUILDING.md` there says how to build it.
The mod isn't affiliated with or endorsed by inXile Entertainment or Deep Silver. Wasteland 3 belongs to its owners,
and neither the download nor the source holds any of the game's files.
