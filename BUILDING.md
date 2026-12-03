# Building WL3MPFix from source

The mod is plain C (C17), built into a single proxy DLL. You don't need to build it to play: the release zip
on the GitHub Releases page has the DLL. These steps are for people who want to change it.

## What you need
- Windows with Visual Studio 2022 (Community is fine) and the **MSVC 14.44** toolset ("MSVC v143 - VS 2022 C++ x64/x86
  build tools (v14.44)" in the installer). `tools/msvc_env.bat` finds Visual Studio with vswhere. Set `WL3_VCVARS` to
  your `vcvars64.bat` to override, or `WL3_VCVARS_VER` for another toolset version.
- Python 3.10 or later with `capstone` (`pip install capstone`), as `python` on PATH or named by `WL3_CAPSTONE_PY`.
  The build runs a disassembly audit of every patch site with it.
- git, since the build records the commit it was built from.
- Wasteland 3 1.6.9 on Steam. The build checks the mod's patch sites against your own copy of the game's code, which
  this repository doesn't contain.

## Game data (once)
The build and the tests read data made from your own install. None of it is part of this repository, and none of it
may be committed (`.gitignore` keeps it out).

1. Copy `GameAssembly.dll` from the game folder to `re\GameAssembly.dll`. Its SHA-256 must be
   `CE258AAD55D18DEA2717F94E2BBA1315F87DCE67771D748EB1EDCFF587DA6E03` (Steam 1.6.9), the build the mod supports
   (`mod/src/core/image.c`).
2. Run [Il2CppDumper](https://github.com/Perfare/Il2CppDumper) v6.7.46 to write `dump\`:
   ```
   Il2CppDumper.exe re\GameAssembly.dll "<game folder>\WL3_Data\il2cpp_data\Metadata\global-metadata.dat" dump
   ```
3. `python re\make_re_tsv.py` writes the method tables under `re\` from `dump\script.json`. `re/README.md` has the
   expected hashes.

`WL3_RE_DATA` can name another folder that holds `re\` and `dump\` (an absolute path).

## Build
From a command prompt in the repository root:
```
set WL3_PUBLIC=1
set WL3_RELEASE=1
set WL3_VERSION_STR=2.0.1
set WL3_OUT=%CD%\build\public
mod\build.bat
mod\test\run_tests.bat
```
- `WL3_OUT` must be outside `mod\`. The DLL is `%WL3_OUT%\bin\version.dll`. Install it as `winhttp.dll` next to
  `WL3.exe`, as the release does: it works under either name, but some Windows 11 builds never load a `version.dll`
  placed there (`mod/src/core/proxy.c`).
- The build refuses `CL`, `LINK` and `WL3_FEATURES` in the environment, so clear them first.
- `WL3_VERSION_STR` is the version the log shows. Use letters, digits, `.`, `+` and `-` only.
- The build compiles with `/W4 /WX` and fails on any warning. It ends with `Build OK`, and the tests end with
  `ALL REGRESSION TESTS PASSED`. Some tests print `FAIL` lines on purpose (negative controls).

This source release is the public build only. It has no debug commands, test harness, auto-update or log upload, so
build it with `WL3_PUBLIC=1`; a build without it expects those files and fails.

## Where to start reading
- `mod/docs/FRAMEWORK.md`: how a feature registers, and how patches and hooks check the game's original bytes before
  writing anything (a feature applies all-or-nothing).
- `mod/docs/IDENTITY.md`: player identity and the lobby version string, which changes whenever the three-player protocol
  changes.
- `mod/docs/NETMSG.md`: the mod's own network messages.
- `mod/src/features/`: one file (or a `*_logic` pair) per feature. The comments name the game methods (`Type.Method`
  and address) each one changes, and why.

Some comments mention task ids (`t51`, `t107`, ...) and reports, decompiles or notes that aren't in this repository.
They're kept as the history of each change.
