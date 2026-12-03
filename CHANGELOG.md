# Changelog

## 2.0.1
The mod is now `winhttp.dll` instead of `version.dll`. When updating, delete `version.dll` from the game folder (see
"Update" in the README).

Fixes:
- The mod didn't run at all on some Windows 11 builds: there was no `WL3MPFix.log` and the lobby had room for two.
  Windows gives Wasteland 3 a compatibility fix that loads Windows' own `version.dll` before the game's, so the mod's
  `version.dll` was never opened. That fix doesn't affect `winhttp.dll`.
- `CollectLogs` also reports `winhttp.dll` and the Windows build number.

Nothing else changed: the game changes are the same as 2.0.0's.

## 2.0.0
The first public release. For Wasteland 3 1.6.9 on Steam.

New:
- Three-player co-op: a host and two guests. The third player gets their own ranger, their own turn in combat, their
  own seat in conversations and their own portrait panel (see the README).
- Two-player mode (`MaxPlayers=2` in `WL3MPFix.ini`) for playing with a friend who doesn't have the mod, with most of
  the fixes.
- A Mod Options tab (Options → Mod Options) with nine options (see the README). "Party-wide skills" and "Two-way line
  of sight" are on by default.
- Pings: Alt + right-click on the ground shows every player a marker there.
- In three-player mode, loading a co-op save no longer stops on the squad screen unless there's something to decide.
- `CollectLogs.bat` gathers the logs for a bug report into one zip on your Desktop.

Fixes:
- The Kodiak joins a running fight on its own only when a player's character in the fight is within 30 m of it, not
  from any distance.
- A player's character that stops outside combat is put where its owner's game has it, on every screen.
- Doors are set to match the host's each time one is used, but a door can still differ now and then.
- Many base-game bugs, such as the co-op "out of ammo" freeze. The README's "Fixes" section lists each one.
