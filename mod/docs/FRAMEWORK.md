# WL3MPFix 2.0.0-dev framework

This is a native x64 C framework for the Steam Wasteland 3 build 1.6.9.420.309496. It currently contains the shipped zero-shot ammo fix and an opt-in diagnostic probe. **There are no three-player gameplay features yet.** `MaxPlayers=3` selects future features; it does not by itself increase game capacity.

## Layout and build

- `src/core/framework.h`: declarations, static feature descriptors, patch/hook plans and registry API.
- `src/core/engine.c`: signature matching, near allocation, relocation, transactions and rollback.
- `src/core/registry.c`: MSVC `wl3$a/$m/$z` registry, dependency order, activation/fallback.
- `src/core/proxy.c`: version.dll and winhttp.dll forwarding, the one-copy-per-process guard and the synchronous IL2CPP
  initialization gate. The build writes `bin\version.dll`; from 2.0.1 the release ships it as `winhttp.dll`, because
  Windows 11 (seen on build 26300) gives `WL3.exe` a compatibility shim that loads System32's version.dll first, so a
  version.dll beside the exe is never opened. The same file works under either name.
- `src/core/config_log.c`: adjacent INI and log; effective player limit.
- `src/core/il2cpp.h/.c`: small opaque-type IL2CPP bridge.
- `src/game/fields.h`: checked scalar offset access, without the 50 MB dump header.
- `src/features/*.c`: one self-registering feature per file, compiled by wildcard.
- `src/patch.h/.c`: compatibility entry point for the original ammo regression tests.
- `src/version.def`: Windows version.dll's exports (with their ordinals), then every winhttp.dll export of Windows 10
  22H2 and Windows 11 build 26300 (no fixed ordinals).
- `tools/hookgen.py`: Capstone-based hook declaration generator.
- `tools/verify_manifest.py`: audit linked declarations against decoded instructions.
- `public_exclude.txt` and `tools/feature_list.py`: the feature sources a public or twin build leaves out, and the
  script that turns them into the build's feature list (see "Public and twin builds").
- `tools/public_check.py`: the imports, key and strings check of a public DLL and its zip.
- `tools/buildinfo.py`: what a public or twin build was built from (`build-source.txt`).
- `test/`: real-image and synthetic tests. `bin/` and `obj/` are build outputs.
- `dist/`: untouched shipped 1.0.0 release; never overwrite it.

From the repository root, in a Windows command prompt or PowerShell:

```bat
mod\build.bat
mod\test\run_tests.bat
mod\bin\test_verify.exe <data>\re\GameAssembly.dll
```

`<data>` is the RE data root (`WL3_RE_DATA`, else the repo); `run_tests.bat` resolves it itself.

PowerShell can use `cmd /c mod\build.bat`. The build initializes MSVC 14.44, compiles C17 with `/W4 /WX`, links every `src\features\*.c` directly (not through a dead-strippable static library; a public or twin build links its own list), and runs the offline Capstone manifest audit with the capstone Python (`WL3_CAPSTONE_PY`, see "Per-PC settings" in the repo's `AGENTS.md`). It installs/downloads nothing. All tests are built by `build.bat`; `run_tests.bat` runs them. Optional first argument to `run_tests.bat` is an absolute DLL path.

`test_verify` maps the DLL with `DONT_RESOLVE_DLL_REFERENCES`, includes DEBUG_ONLY and REQUIRES_3P features regardless of config, uniquely scans executable sections, builds every trampoline, checks overlap, applies each verified transaction and checks its owned bytes again for idempotence. It never calls IL2CPP or `post_init` on that image. Every successful site prints PASS. A failed feature/dependency makes its process exit nonzero. Negative unit tests intentionally print engine `FAIL` diagnostics followed by PASS assertions; the final suite result and exit status are authoritative.

`test_verify --manifest` exposes the linked static tables as JSON, one row per site with its feature's name. The build-time audit detects omitted/incorrect fixups, unsupported instructions, split stolen instructions and a stolen call other than a final `call rel32`, without introducing a runtime disassembler. Do not bypass this audit. Expected patch signatures must start and end at instruction boundaries; replacement offsets can address an immediate/displacement inside that signature. `test_verify --features` lists every linked feature with its flags and site count.

### Public and twin builds

`WL3_PUBLIC=1` builds the public release from the same tree as every other build, and `WL3_PUBLIC=twin` builds its twin: the same features plus the debug and harness ones, so the harness can run what the public DLL runs. `public_exclude.txt` holds the naming rule as file-name globs, each with a scope: `both` leaves a source out of both builds (auto-update and log upload, the only code that reaches a server), `public` leaves it out of the public build only (debug, harness and local-test features), and `keep` keeps a production file that a glob would otherwise catch (`drop_diagnostics.c`), whatever the order of the lines. `tools/feature_list.py` applies the rule, fails on a rule that matches no file, and hands `cl` the remaining sources in a response file (`obj\features.rsp`), since the list is longer than cmd's command line; `tools/test_feature_list.py` tests it.

- A public build needs `WL3_RELEASE=1` and `WL3_VERSION_STR`. Both kinds need a `WL3_OUT` outside `mod\` and refuse `CL`, `_CL_`, `LINK`, `_LINK_`, `WL3_FEATURES` and `WL3_AUTOUPDATE_TEST` (cl and link read the first four from the environment), so a public build and its twin differ only by the `public` sources, and neither gets an update serial. They refuse a `WL3_VERSION_STR` with characters other than letters, digits, `.`, `+` and `-`. Their Python steps (that check, `feature_list.py`, `buildinfo.py`) run on the capstone Python, like the build's other scripts. Packaging takes a twin built with the public build's `WL3_VERSION_STR`.
- A public build compiles everything, tests included, with `/DWL3_PUBLIC=1`. That takes out the command-line parsing in `core/early.c` (`wl3_parse_local` ignores its input, so `wl3_local_test`, `wl3_local_slot`, `wl3_local_dir` and `wl3_local_path` always describe a plain launch and `wl3_early_init` can't refuse startup), `check_local_ready` in `core/proxy.c`, `DebugPlayerSlot` (`wl3_players_configure` and `wl3_debug_player_slot` in `game/players.c`), and the `DebugHooks` and `VerboseFeatureLog` keys of `wl3_config_load`, which then log as unknown keys. The twin compiles without it, so it keeps `--wl3-local-test`; it links the same `wl3_autoupdate_boot_none` default as the public DLL.
- `public_allowed` in `test/test_verify.c` is the one definition of what a public build may link: no feature flagged `WL3_DEBUG_ONLY` or `WL3_LOCAL_ONLY` or named `autoupdate*` or `logstream*`, whatever the naming rule matched. `test_verify --public-registry` fails on any other linked feature, and `--features` and `--manifest` mark each feature and site row `"public"`. A public build runs `--public-registry` on its own registry; a twin build requires it to fail, and a full default build requires it to fail naming `autoupdate`, `autoupdate_menu`, `logstream` and `logstream_quit`.
- Every build that passes all its steps writes its mode (`default`, `public` or `twin`) to `bin\build-mode.txt`, and a public or twin build also writes `build-source.txt` to `WL3_OUT` (`tools/buildinfo.py`: the mode, the version, the commit, and a digest and the git status of the uncommitted changes under `mod/`, taken when the build starts). Each build deletes both first, so a failed build leaves neither. `test\run_tests.bat` runs the marker's mode's tests and refuses a `WL3_PUBLIC` that contradicts it. `tools/wl3test.py` (`harness_refusal`) refuses to launch a DLL that doesn't hold the UTF-16LE string `--wl3-local-test`, and one whose marker says `public`. The unit tests of left-out sources carry their scope's guard in `build.bat` and `test\run_tests.bat`: `NET_TESTS` (auto-update and log upload) runs only in default builds, `DEBUG_TESTS` everywhere but a public build.
- Every `WL3_RELEASE=1` link sets `/PDBALTPATH:version.pdb`, so the DLL names its PDB without the builder's folder.

The code under `#if WL3_PUBLIC` is the one part the harness can't reach through the twin: the public-mode unit tests cover it (`test_harness`, which also starts itself with `--wl3-local-test` and an unclosed quote to check `wl3_early_init`, and `test_config`'s cases in `test/test_framework_h1.py`). The lobby fingerprint leaves out `WL3_DEBUG_ONLY` and `WL3_LOCAL_ONLY` features, so a public build and its twin share it; its inputs and when it changes are in `mod/docs/IDENTITY.md` (the lobby suffix and "How to bump").

The release checks on the finished builds, in the order `docs/HANDOVER.md` "Releases" gives:

- `tools/public_check.py <dll> [--zip <zip>] [--twin <twin>]`: the DLL imports only KERNEL32 and bcrypt, doesn't hold the release update key (`wl3_au_release_key` in `src/features/autoupdate_keys.h`), and has no string outside its code sections that matches its deny list, a drive path or, with `--twin`, the name of a feature the twin marks as not public; the zip's text files don't match the deny list (drive paths are allowed there), it holds nothing but those and `winhttp.dll`, and its `winhttp.dll` passes the DLL checks. In the DLL, `winhttp`
  is allowed only in the whole strings the pass-through needs (`PASS_THROUGH`). `--self-test` (run by `test\run_tests.bat`) checks it on synthetic images and zips.
- `agents/release/compare_twin.py`: the public build's features and manifest rows are the twin's `"public"` ones.
- `agents/release/package_public.py`: refuses when the public build's `build-source.txt` doesn't match the tree it snapshots, when the twin's differs from it (the version included), when the DLL doesn't carry the version, or when a shipped text file holds `PLACEHOLDER`; runs `compare_twin.py` and `public_check.py`; then writes the zip and the private symbols folder under temporary names of its own, checks the zip, and renames the symbols folder and then the zip into place, removing what it wrote if any step fails. The symbols folder's `BUILDINFO.txt` is the release's tracked record. `agents/release/test_package_public.py` (run by `test\run_tests.bat`) tests the write-and-clean-up part.
- `agents/release/smoke_public.ps1`: plain launches of a public DLL (its `build-mode.txt` must say `public`, and it must not hold `--wl3-local-test`) against a `-Record` run on the twin, which also saves the twin's `test_verify --features` for the debug-name check. `Test-SmokeCase` holds the pass conditions, and `-JudgeOnly` judges saved logs again. `agents/release/smoke_fixtures.py` (run by `test\run_tests.bat`) checks the judge on a good synthetic set and one mutant per pass condition.

## Adding one feature

Add exactly one uniquely named `.c` under `src/features/`. Include `../core/framework.h` and, if needed, `../game/fields.h`. Declare static immutable patch/hook/offset/dependency tables, one mutable `wl3_feature`, and `WL3_REGISTER(your_feature)`. Do not edit a registry or build list. Feature names and registration identifiers must be unique. Dependencies are feature-name strings. Missing, failed, config-disabled or cyclic dependencies prevent application.

Descriptor field order:

```c
wl3_site = {name, rva, expected, mask, length, fixups, fixup_count};
wl3_patch = {site, offset, length, kind, bytes, value, callee};
wl3_hook = {site, stolen, detour, original_storage};
wl3_feature = {name, flags, patches, patch_count, hooks, hook_count,
               offsets, offset_count, post_init, dependencies, dependency_count,
               0 /* active */, 0 /* state */};
```

`rva` is a match/start address relative to the loaded module, NOT its preferred VA. All arrays/descriptors must remain alive for the session. Names are diagnostic strings. A NULL mask means every byte is exact; otherwise each nonzero mask byte means exact equality and zero means wildcard. Wildcards require an accompanying decoded relocation operand. Prefer all-exact generated hook masks. Do not wildcard opcodes, immediates, field offsets or arbitrary changes to make a mismatch disappear.

Flags combine with `|`:

- `WL3_REQUIRES_3P`: skip with effective MaxPlayers=2; do not activate detours until post-init completes.
- `WL3_DEBUG_ONLY`: skip unless `DebugHooks=1`.
- `WL3_MANDATORY`: when also REQUIRES_3P, any installation/offset/post-init/dependency failure forces session fallback to 2. It does not have independent meaning on a bug fix.
- `WL3_LOCAL_ONLY`: skip unless the session runs with `--wl3-local-test` (offline verify includes it).

A feature carries every REQUIRES_3P, DEBUG_ONLY and LOCAL_ONLY flag of its dependencies: the registry skips a feature by its flags, but a feature whose dependency was skipped fails ("missing/failed dependency"). `test_verify --dependency-flags` checks it over the linked registry.

Every detour must declare its exact native signature and consult `wl3_feature_active(&feature)` before doing feature-specific work. On inactivity, call the original without inspecting unchecked fields. The exact typed function-pointer variable is passed by address as `original_storage`; the engine publishes it using `memcpy`, before writing any entry jumps. No cast at the call is needed, so the compiler checks arguments and return type. Keep the original pointer and trampoline for the process lifetime.

Overlap checking (below) refuses a second hook on a site another feature verifies, so a feature that needs a call at such a site takes the observer its owner offers instead: one slot each, set from `post_init` and called only while the owner is active. Examples are door_vision's scene start (`door_vision_api.h`), combat_queue's click and receipt (`combat_queue_api.h`), and door_log's answer and change (`door_log_api.h`); the last two setters return 0 when another feature holds the slot. A feature with no frame hook of its own that needs a call once a frame takes mod_options' `UpdateCache.Update` tick through `wl3_mo_add_tick_observer` (`mod_options_api.h`), which runs after mod options' own work while mod_options is active, in the order the observers were added. It has `WL3_MO_TICK_OBSERVERS` slots, one per feature, and returns 0 once they are all taken; `door_sync_2p` and `shared_xp` hold one each.

### Complete example

The following complete example uses **verified existing sites** to illustrate a patch, a hook, a typed original call, a declared offset check and a post-init class resolution. It duplicates shipped `ammo_fix`/`debug_probe` targets, so it is documentation only: **do not add it alongside those features** (overlap refusal is intentional). For a new feature, use independently audited targets and generated declarations.

```c
#include "../core/framework.h"
#include "../game/fields.h"
typedef struct WastelandNetworkManager_o WastelandNetworkManager_o;
typedef void (*stop_fn)(WastelandNetworkManager_o *, const MethodInfo *);
static stop_fn stop_original;
static wl3_feature example;
static void stop_detour(WastelandNetworkManager_o *self, const MethodInfo *method) {
    if (wl3_feature_active(&example))
        wl3_log("example localFaction=%d", WL3_FIELD(int,self,WL3_NET_LOCAL_FACTION));
    stop_original(self, method);
}
/* AIAction_Attack.Init, replacement RVA 0xEB0155, unchanged shipped fix. */
static const unsigned char before[] = {
    0x45,0x33,0xc0,0x8b,0xd6,0x41,0x8b,0xce,0xe8,0xbe,0x7f,0x3f,0x01,
    0x89,0x83,0xe4,0,0,0
};
static const unsigned char after[] = {
    0x44,0x39,0xf6,0x41,0x0f,0x4f,0xf6,0x83,0xfe,1,0x83,0xd6,0,
    0x89,0xb3,0xe4,0,0,0
};
static const wl3_patch patches[] = {
    {{"AIAction_Attack.Init ammo example",0xEB0155,before,NULL,sizeof(before),NULL,0},
     0,sizeof(after),WL3_BYTES,after,0,NULL}
};
/* WastelandNetworkManager.StopPingMeasure, generated 17-byte prologue. */
static const unsigned char stop_bytes[] = {
    0x48,0x89,0x5c,0x24,8,0x57,0x48,0x83,0xec,0x20,
    0x80,0x3d,0x2a,0x8f,0xd0,2,0
};
static const wl3_fixup stop_fixups[] = {{12,17,WL3_RIP32}};
static const wl3_hook hooks[] = {
    {{"WastelandNetworkManager.StopPingMeasure",0xEDA4F0,stop_bytes,NULL,
      sizeof(stop_bytes),stop_fixups,WL3_COUNT(stop_fixups)},
     17,(void *)stop_detour,&stop_original}
};
static const wl3_offset_check offsets[] = {
    {"","WastelandNetworkManager","localFaction",0x110}
};
static int post(void) {
    Il2CppClass *klass=wl3_class("","WastelandNetworkManager");
    if (!klass) return 0;
    wl3_log("example methods=%zu",wl3_method_count(klass));
    return 1;
}
static wl3_feature example = {
    "example",WL3_DEBUG_ONLY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),
    offsets,WL3_COUNT(offsets),post,NULL,0,0,0
};
WL3_REGISTER(example);
```

For a real 3-player feature use `WL3_REQUIRES_3P`, and `WL3_MANDATORY` if required for session correctness. Optional prerequisites look like `static const char *const deps[]={"identity"};`, then `deps,WL3_COUNT(deps)` in the feature descriptor. A prerequisite name alone does not make it mandatory; mark the essential feature explicitly.

## Generating hooks and relocation rules

PowerShell examples (single quotes prevent `$` expansion). `<capstone python>` is the Python with capstone (`WL3_CAPSTONE_PY`, see "Per-PC settings" in the repo's `AGENTS.md`).

```powershell
& <capstone python> mod/tools/hookgen.py 'WastelandNetworkManager$$StartPingMeasure' --min 17 --id ping_start
& <capstone python> mod/tools/hookgen.py 0xEDA4F0 --min 17 --id ping_stop
```

The tool reads `re/allmethods.tsv` and `re/GameAssembly.dll` under the RE data root (`WL3_RE_DATA`, else the repo); it prints method signatures/aliases, disassembly, exact expected bytes and mask, stolen length, fixups, and a ready-to-paste hook initializer. Default minimum is 5; expected verification window defaults to at least 16 bytes. Increase `--min` to include full instructions as needed. `--expect` controls additional exact verification context. Replace the placeholder `<id>_detour`/`<id>_original` with exactly typed definitions before the table. For multiple hooks copy the initializer bodies into one static array (as `debug_probe.c` does).

A fixup is `{operand_offset, next_instruction_offset, kind}` relative to the signature start. `WL3_RIP32` covers RIP-relative memory displacement; `WL3_REL32` covers direct CALL/JMP/near Jcc; `WL3_REL8` permits internal short JMP/Jcc only. Relative branch targets within the stolen region are remapped to the same offset within the trampoline. External rel8, loop/jrcxz/xbegin, truncated instructions, embedded overwritten RIP data and branch targets inside an instruction are refused by the offline audit. Runtime rechecks descriptors, mask coverage, actual source bytes and displacement range. There is no runtime decoder: trustworthy audited tables are part of the build contract.

Each hook allocates one nearby 4 KB page using `VirtualQuery`/`VirtualAlloc`. Its relay uses `FF 25 00 00 00 00` plus the 64-bit detour address (no registers clobbered). Its trampoline begins at allocation+32, copies/relocates stolen instructions, then uses the same absolute jump encoding back to the original tail. When the last stolen instruction is a `call rel32` (its REL32 fixup ends at `stolen`), the trampoline instead pushes the address after the stolen bytes and jumps to the callee through two stored addresses (no register or flag changes), so the callee returns into the game function, whose `.pdata` describes the frame an exception unwinds through (`test_gate_unwind`). That is the one call form stolen bytes may hold: `mod/tools/verify_manifest.py` fails the build on any other call in them (a `call` through memory or a register, or a call before the last stolen instruction), whose callee would return into the trampoline. A pushed return address breaks a hardware shadow stack, so this relies on the game's images not being marked CET-compatible (`WL3.exe`, `UnityPlayer.dll` and `GameAssembly.dll` 1.6.9 aren't). The target receives `E9 rel32` and NOP padding through `stolen`. Executable allocations are written RW, then sealed RX and instruction-cache flushed. Allocation or any out-of-range relocation fails the whole feature.

Compiler-folded methods can share one RVA, including unrelated trivial faction getters. The generator reports aliases; inspect callers and `docs/3P_DESIGN.md` before choosing a target. No detour can distinguish identical entry points unless caller/context information actually exists. Generic shared methods need the correct final `MethodInfo*`, not an invented NULL.

## Byte patches, immediates, displacement and inlined copies

Every patch verifies the complete `wl3_site` and writes only `[offset, offset+length)`. Use a full instruction/context signature even for a one-byte replacement. All numbers refer to bytes, not instructions.

- `WL3_BYTES`: copy `length` bytes from `bytes` (same-sized short-sequence replacement).
- `WL3_NOP`: fill `length` with `0x90`; ensure replacement removes whole instructions.
- `WL3_VALUE`: copy low `length` bytes of `value` in little endian; allowed widths 1,2,4,8. `offset` points at a previously decoded immediate or displacement. For example, exact `83 F8 02` (`cmp eax,2`), offset 2, length 1, value 3 changes only the immediate. This example is illustrative, not a claimed game address. Preserve signed displacement interpretation when supplying the encoded value.
- `WL3_CALL`: requires an expected `E8` at `offset`, length 5, non-NULL `callee`. It allocates a near absolute relay so a C function can be anywhere in the process. Match/verify the full call instruction and surrounding context. It does not produce a trampoline: call the audited original callee via its typed RVA/MethodInfo or bridge-resolved pointer. An inactive redirected callee must delegate to that original. Do not substitute a function with a different ABI.

Every feature needs the complete module file to pass the supported-image SHA-256 gate below first. A locally matching or relocated signature does **not** authorize use on another build; on the supported image every feature keeps its signature fallback.

The known-RVA fast path is tried first. On mismatch, all executable PE sections (including `il2cpp`) are scanned; zero or multiple matches fail. Strict offline mode always scans even when the known RVA matches. For byte/NOP/value patches the replacement form is also recognized, including a changed first byte. Hooks and redirected calls are idempotent through their owned runtime plans, not by accepting arbitrary E9/E8 from another mod.

A pre-existing 3P byte patch is refused: its original overwritten relocation bytes cannot necessarily be reconstructed for reliable fallback. The legacy ammo fix still accepts its pre-existing replacement. Existing foreign detours do not count as originals.

For inlined copies, patch the relevant instruction sequence at **every verified caller/copy**, preferably in one feature so it applies all-or-nothing. A hook on the non-inlined method will miss them. `re/xrefs.py` finds candidate direct CALL/JMP sites; inspect each with `re/disasm.py` and existing Ghidra outputs. Its byte scan is a candidate list, not proof of instruction boundaries. `hookgen.py` deliberately does not provide a heuristic call-site list.

Overlap checking conservatively reserves the **whole verification window**, not only overwritten bytes. This prevents one feature invalidating another's signature evidence. Overlap inside one feature also fails. Consolidate same-instruction changes into one patch, or use narrower independently meaningful signatures; do not disable conflict checks.

## IL2CPP and typed access

Headers use opaque `Il2CppClass`, `MethodInfo`, `FieldInfo`, object/string/array/thread types. Exports resolve by name only when needed; absent exports and missing/ambiguous metadata log failures. The bridge does not include the dump header.

- `wl3_class("", "Mob")` searches all loaded assembly images; most game types have an empty namespace. `wl3_class("", "WastelandNetworkManager.NetManState")` also supports nested classes (dot or slash between nesting components). Supply the namespace separately. First matching assembly wins, so duplicate fully qualified types need an explicit image-level export lookup.
- `wl3_method(c,"Name",argc)` enumerates the class's declared methods, returning a unique `const MethodInfo*`. `argc=-1` accepts any count but still refuses ambiguity. Overloads with equal parameter count require inspecting exact types or a verified metadata usage global. Inherited methods require locating the declaring class.
- `wl3_method_pointer(m)` reads the first pointer field, verified against `dump/il2cpp.h` lines 116ff. Cast once to an exact function-pointer typedef. Preserve `m` as the final argument when invoking a method, especially generic shared bodies.
- To use a `Method$...` metadata-usage global from `dump/script.json`, subtract `0x180000000` from its VA, obtain the address with `wl3_rva(rva)`, and read `*(const MethodInfo **)slot` **only after the game has initialized that metadata usage**. A lazy/uninitialized slot is not a valid MethodInfo. Prefer bridge resolution for ordinary methods; fully inflated generic context may require the game's existing MethodInfo or original incoming argument. Do not manually create MethodInfo structs.
- `wl3_field_offset` returns `-1` on failure. Declare all scalar access assumptions in `wl3_offset_check` arrays; framework checks them before `post_init` and before activation. A failed offset means you must never use that field from the detour.
- `WL3_FIELD(int,self,WL3_NET_LOCAL_FACTION)` is a typed scalar lvalue. Object offsets include the IL2CPP object header. Add small shared constants only with dump/decompile evidence and matching runtime checks. Struct inheritance is intentionally not reproduced.
- `wl3_static_get/set` find the field and explicitly run `il2cpp_runtime_class_init` before access. Caller supplies correctly typed, adequately sized storage and must name a static field. Class initialization can run managed code and throw; perform no static reads in DllMain or before IL2CPP initialization.
- `wl3_object_new` allocates without calling the managed instance constructor. Use a resolved constructor or `il2cpp_runtime_invoke` when appropriate. Strings accept UTF-8. Arrays take the element class, not an array class. All allocation helpers return NULL when unavailable.
- Game detours and `post_init` are already on managed/attached threads. A native worker must attach first; `wl3_thread_attach` returns the existing attachment when present. Detach only a thread your code attached, never a game thread. The bridge does not auto-attach on every helper or hide thread ownership.
- Use `wl3_store_reference(owner,slot,value)` for references stored into managed objects or reference-array slots; it uses `il2cpp_gc_wbarrier_set_field`. Direct `WL3_FIELD` reference writes bypass the write barrier and are forbidden. Static fields use the runtime field setter.
- A pointer retained only in native static/heap memory is not automatically a safe managed GC root. Keep `wl3_gc_handle`/`wl3_gc_target`/`wl3_gc_free` ownership explicit, use non-pinned handles unless pinning is required, and release handles when no longer needed. Do not retain unrooted managed pointers across arbitrary allocations/frames.
- Extra exports can be obtained through `wl3_il2cpp_export`. Declare the correct C ABI/prototype from local runtime evidence; a FARPROC cast alone does not validate it.

`post_init` returns nonzero on success, zero on failure, and runs at most once. Keep it for metadata resolution, validation and reversible initialization. It must not leave gameplay mutations/irreversible side effects if it fails. Dependencies run first. Do not assume `wl3_feature_active` is true inside a post callback: activation follows all callbacks. Data-dependent gameplay initialization belongs in an appropriate checked method detour.

### A managed exception caught and raised again

A detour that has to run the base game's later steps after a managed call that can throw calls that method through `il2cpp_runtime_invoke`, which calls the `MethodInfo`'s own method pointer (not the virtual slot) and returns a managed exception through its last argument instead of unwinding. Catch only inside a frame the feature itself owns, and raise the exception again from that frame with `il2cpp_raise_exception` once the hooked original has returned; anywhere else the call stays direct, so nothing swallows an exception. Never raise or call managed code from a `__finally` or a filter, which run while a C++ exception unwinds: a `__finally` around the original only pops the frame, frees the caught exception's GC handle (held while managed code runs) and writes native-only lines. When a later step throws its own exception, that one goes on and the caught one is dropped, as it would have been without the first. `il2cpp_raise_exception` keeps the first throw's trace only because `Exception::PrepareExceptionForThrow` skips the capture when `_stackTrace` is already set, so a feature that relies on it checks that code at load and fails `post_init` on any other. `src/features/mob_destroy_finish.c` does all of this (`destroy_in_frame`, `mob_destroy_call`, `raise_keeps_trace`). `src/features/local_queue_isolate.c` and `src/features/packet_isolate.c` are the deliberate exceptions: each logs a throwing handler's exception and drops that message instead of raising it again (`docs/NETFIX.md`, "The host's local-client queue" and "A received packet's messages").

### A managed call's exception in the log

`src/features/managed_exception.c` reads a caught managed exception for a log line. `wl3_exception_class` gives its class (`Namespace.Name`), `wl3_exception_text` the text `il2cpp_format_exception` builds (`Namespace.Type: message`), and `wl3_exception_stack` the managed stack as one line: its frames joined by ` | `, ending with `...` when cut to fit a log line (`WL3_LOG_MESSAGE_CHARS`, `src/core/framework.h`). The stack comes from the managed `Exception.get_StackTrace`, since `il2cpp_format_stack_trace` reads only `Exception._stackTraceString`, which IL2CPP's throw leaves unset. The getter is called through `wl3_ui_invoke_quiet`, so a getter that throws in turn writes no failure line of its own. `wl3_exception_bind` resolves the exports and the getter (`ui_api`'s `post_init` calls it); until then each part reads empty.

`wl3_ui_invoke_checked` (`src/features/ui_api.c`) and `own_invoke` (`src/features/own_runtime.c`) report every call that throws through `wl3_invoke_failed`:

- `ui managed invocation failed method=<MethodInfo> name=<method> exception=<object>: <Namespace.Type: message>`, and for a kind's first failure `ui managed invocation: its stack: <frames>`.
- `ownership managed invocation failed method=<MethodInfo> exception=<object>: <Namespace.Type: message>`, and for a kind's first failure `ownership managed invocation: its stack: <frames>`.

Each failure writes its line, with its own timestamp, so a grep for `managed invocation failed` finds every failure. In that line the exception's text has its control characters (a message's line breaks among them) written as spaces, so one failure stays one log record; `local_queue_isolate`'s lines keep the text as it is. Only the stack line is budgeted: it is written for the first failure of each kind (the method and the exception's class), up to `WL3_INVOKE_STACK_KINDS` kinds a session for each caller (`src/features/managed_exception_logic.h`), and later failures of a kind, or of a kind past that total, write no stack line.

When a part can't be read, the line leaves it out: without `il2cpp_format_exception`, or before the reader is bound, the failure line is the text before the colon (the addresses and, for `ui_api`, the method's name); without the getter or the string exports there is no stack line; a getter that throws or gives no text gives `its stack: ?`. `ui_api` writes `ui_api: some details of the ui and ownership managed invocation failure lines can't be read (...)` at load when a part is missing. `own_invoke` given no method keeps its `ownership managed invocation failed method=0000000000000000 exception=0000000000000000` line.

`local_queue_isolate` and `packet_isolate` read their throwing handlers' exceptions with the same three functions, through `src/features/handler_throw.c` (their shared throw lines and per-kind budget). A `WL3_FEATURES` build that lists `ui_api.c`, `own_runtime.c`, `local_queue_isolate.c` or `netmsg_core.c` must also list `managed_exception.c` and `managed_exception_logic.c`, one that lists `local_queue_isolate.c` or `netmsg_core.c` also `handler_throw.c`, `handler_throw_logic.c`, `ui_api.c` and `identity_api.c` (both depend on the `ui_api` feature, which depends on `identity_api`), and `netmsg_core.c` also `packet_isolate.c` and `packet_isolate_logic.c`, and one that lists `own_runtime.c` must also list `ui_api.c` (the reader calls `wl3_ui_method_rva` and `wl3_ui_invoke_quiet`). The `invoke_throw [own] [count]` test assist (`src/features/managed_exception_debugcmd.c`, LOCAL TEST with DebugHooks) makes either caller's calls throw (`docs/TEST_HARNESS.md`, test-assist commands).

## Initialization timing and failure model

In proxy DllMain, after loader import snapping, only UnityPlayer's resolved `GetProcAddress` IAT entry is exchanged. The original pointer must exactly equal this process's `GetProcAddress`; the exchange uses pointer-sized compare/exchange with checked protection changes. No GameAssembly code or IL2CPP runtime call occurs under the loader lock. The gate is scoped to a process that has UnityPlayer: UnityCrashHandler64 also loads the local proxy but must only forward exports and must not truncate the game log.
Only one copy of the mod starts per process: one from 2.0.1 on holds the event `Local\WL3MPFix-active-<pid>`, and a
2.0.0 copy (a `version.dll` left beside the new `winhttp.dll`) is found by its log line in a version.dll or winhttp.dll
loaded from the same folder. A copy that finds another only forwards, and appends a line naming the file to delete to
the running copy's log without starting a new one (`wl3_log_attach`).

When Unity looks up `il2cpp_init` or `il2cpp_init_utf16`, the gate returns an ABI-compatible wrapper. Both exports return int in this game (verified native export disassembly at RVAs 0x276F90/0x276FC0). The first wrapper invocation loads config, installs features synchronously, then calls real initialization. On successful return it checks offsets and runs post-init on the same thread, before Unity gets control back. Probe fields/classes are therefore available without polling the domain too early.

This deliberately installs immediately **before `il2cpp_init`**, rather than literally in the DLL mapping callback: the DLL is already mapped and its native loader entry has run, but no managed initialization has started. This avoids both the former 5 ms race and unsafe work inside a loader-notification callback. Native DLL initialization is outside the framework's hook-before-managed guarantee. This Steam UnityPlayer lookup path was observed in the smoke test. If the IAT is absent/conflicted, initialization fails closed and logs MaxPlayers=2; there is no late thread that patches live executing code. A future engine build that bypasses UnityPlayer's GetProcAddress import needs a newly verified gate. Loading this DLL into an already initialized game is unsupported.

Before registry installation, `core/image.c` resolves the loaded GameAssembly file path and computes SHA-256 through Windows CNG. Required digest: `CE258AAD55D18DEA2717F94E2BBA1315F87DCE67771D748EB1EDCFF587DA6E03` (verified against `re/GameAssembly.dll`). A mismatch, unreadable path or hash failure refuses **every** feature before preparing/writing its sites, so the game runs unmodded behind the forwarding proxy, and sets startup effective MaxPlayers=2. Bug fixes are refused too: on another game build a site can still match at a moved address while the feature calls this build's fixed RVAs. The log gets the gate line and one `unsupported GameAssembly image: all N features refused` line; each feature's skip line goes to `wl3_debug`. The registry returns failure for an unsupported image; include-all/offline verification cannot bypass the gate. Unit registry-policy tests substitute a hash result only in their separate synthetic test executable; `test_image_gate` exercises the real gate on supported and checksum-modified DLL copies.

Hashing is invoked from `wl3_features_install` at the synchronous init call boundary, **not** from proxy DllMain, import interception or a loader notification. The file is mapped read-only and opened without write/delete sharing during hashing. The log includes digest and QueryPerformanceCounter elapsed milliseconds. On this machine the targeted h1 runs measured about 51?53 ms including file open/map/provider work. This verifies the file build, not arbitrary foreign in-memory modifications outside site windows; existing exact site verification remains in force. No success is cached across different modules and no production whitelist override exists.

Installation is startup-only and single-threaded. For each feature, the engine resolves and checks **all** sites, builds **all** relays/trampolines, reserves overlap ranges, and obtains write protections and rechecks saved overwritten bytes before making any changes. Failed preflight writes nothing. A write/cache/protection failure triggers snapshot rollback and error logging. Protection restoration is reversed to handle multiple sites on one page. Trampolines are published before jumps. This is not an atomic hot-patching or thread-suspension mechanism: callers must not execute target sites concurrently.

A failed dependency or check disables the feature. Post-init failures restore this feature's owned code patches/hooks while still inside the init gate. Other dependent features are disabled/restored too. Failed mandatory REQUIRES_3P features set the effective limit to 2 and restore every already installed 3P feature; independent bug fixes remain. 3P detour logic remains inactive until the entire post-init pass succeeds. Offset-bearing/post-callback features also remain inactive until then. Feature state is framework-owned; only read `wl3_feature_active`/`wl3_max_players`.

For a runtime failure, call `void wl3_fail_closed(const char *reason)` and have admission code consult `int wl3_failed_closed(void)`. The atomic flag is sticky for the entire process, has no reset API, and emits one loud ?restart required? line on the first call. Repeated/concurrent calls are idempotent. **It does not change MaxPlayers, disable detours, restore patches, disconnect peers or itself enforce host/join refusal.** Admission owners must refuse host/join when it is set, and runtime fault owners must stop the failed operation. Preserving installed mode prevents falsely advertising a vanilla-compatible session while raw 3P patches remain. Do not replace this flag with an effective-player-limit check.

`wl3_fallback` is a **startup-only** framework primitive, **not a live uninstaller**. It lowers the effective limit; registry propagation at the safe initialization boundary performs restoration. Do not call it from arbitrary gameplay threads expecting live byte rollback. Do not implement raw 3P byte patches that mutate persistent game data during `il2cpp_init`/class constructors: a later rollback cannot undo such side effects. Prefer inactive, checked detours for initialization behavior.

If a third party modifies a site between install and rollback, exact rollback validation refuses to overwrite those foreign bytes and logs failure. Persistent OS protection/cache failures cannot be made magically transactional; rollback is best effort and prominently logged. External code injectors and concurrent mutations are outside the supported startup contract.

Trampolines are retained for the process lifetime (one 4 KB allocation per hook/redirect). There is no runtime unload API, no hook chaining, no unwind-table synthesis and no guarantee for exceptions/stack unwinding while executing relocated prologues or a call a feature's own stub makes into game code. `combat_turnstart`'s stub is one: on its normal path it calls `CombatZone.SwitchToNextGroup_Server` with `call rax` from the mod's page, so that callee returns into the mod's code. It can't be handed a game return address instead with the same behaviour: the function (one `.pdata` function) has no `ret`, and its only exit is the tail jump to `CallRpcSelectNextGroup` after its register restores, so returning to the recursion's continuation would run the second turn start the stub exists to prevent, and returning to the epilogue would send `RpcSelectNextGroup` twice. Audit throwing calls and avoid stealing them where practical. Unwinding through a stolen last call is tested (`test_gate_unwind`); other unwind paths and other injectors haven't been. Do not claim multiplayer/long-session correctness from the menu smoke alone.

## Logging and config

`WL3MPFix.ini` and `WL3MPFix.log` live next to the host executable. Example:

```ini
[WL3MPFix]
MaxPlayers=3
DebugHooks=0
LogLevel=info
VerboseFeatureLog=0
```

Flat keys or a section header are accepted. Full-line `;`/`#` comments and blank lines are accepted; inline comments are not. Values are case-sensitive. MaxPlayers must be 2 or 3; booleans must be 0 or 1; LogLevel is error/info/debug. Missing/unreadable file or any invalid recognized value/syntax uses the complete defaults above and logs why. Unknown keys are logged and ignored; last duplicate key wins. A public build doesn't read DebugHooks or VerboseFeatureLog, so they are unknown keys there and stay 0.

`wl3_log` always records essential audit/status lines, even with LogLevel=error, because installation outcomes cannot be hidden. `wl3_debug` records optional details only for LogLevel=debug or VerboseFeatureLog=1. Feature authors should use `wl3_debug` for per-call traces and keep `wl3_log` for concise state/failure lines. DebugHooks controls feature eligibility independently of log verbosity. The debug probe logs its two hooked methods when they run; main-menu smoke does not require joining a lobby or invoking them.

The fresh game log starts with `2.0.0-dev` and the PID. Each feature reports applied, skipped or failed with a reason; successful post-init has its own status. Config does not persist a fallback to disk.

## Public API

The authoritative, compact API is `src/core/framework.h` plus `src/core/il2cpp.h` (all function signatures reproduced below). `wl3_plan`/engine functions are mainly for the registry and tests; feature authors normally use tables, logging, active/max-player queries and bridge helpers. Plans must be zero-initialized or produced by prepare/build, checked for success, and not discarded while installed. A successful restore permits discard only when no thread can use the trampoline. Installer/bridge binding are one-module, one-session operations.

### mod/src/core/framework.h

```c
#pragma once
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#define WL3_VERSION "2.0.0-dev"
#define WL3_COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define WL3_MAX_BYTES 128
#define WL3_MAX_SITES 1024
#define WL3_REQUIRES_3P 1u
#define WL3_DEBUG_ONLY 2u
#define WL3_MANDATORY 4u

typedef void (*wl3_log_fn)(const char *, ...);
/* offset is the encoded operand, end is the next instruction offset. */
typedef enum { WL3_RIP32, WL3_REL32, WL3_REL8, WL3_UNSUPPORTED } wl3_fix_kind;
typedef struct { unsigned offset, end; wl3_fix_kind kind; } wl3_fixup;
typedef struct {
    const char *name;
    DWORD rva;
    const unsigned char *expected, *mask; /* NULL mask means all exact */
    size_t length;
    const wl3_fixup *fixups; size_t fixup_count; /* also explains mask wildcards */
} wl3_site;
typedef enum { WL3_BYTES, WL3_NOP, WL3_VALUE, WL3_CALL } wl3_patch_kind;
typedef struct {
    wl3_site site;
    size_t offset, length;
    wl3_patch_kind kind;
    const unsigned char *bytes;
    uint64_t value; /* little endian immediate/displacement, width 1/2/4/8 */
    void *callee;
} wl3_patch;
typedef struct {
    wl3_site site;
    size_t stolen;
    void *detour;
    void *original_storage; /* address of an EXACTLY typed function pointer; published by memcpy */
} wl3_hook;
typedef struct {
    const char *namespaze, *klass, *field;
    size_t expected;
} wl3_offset_check;
typedef struct wl3_feature {
    const char *name; unsigned flags;
    const wl3_patch *patches; size_t patch_count;
    const wl3_hook *hooks; size_t hook_count;
    const wl3_offset_check *offsets; size_t offset_count;
    int (*post_init)(void);
    const char *const *dependencies; size_t dependency_count;
    volatile LONG active; /* use wl3_feature_active, never write */
    int state; /* framework-owned */
} wl3_feature;
#pragma section("wl3$a", read)
#pragma section("wl3$m", read)
#pragma section("wl3$z", read)
#define WL3_REGISTER(id) __declspec(allocate("wl3$m")) wl3_feature *const wl3_reg_##id = &(id)

typedef struct { int max_players, debug_hooks, log_level, verbose; } wl3_config;
void wl3_log(const char *fmt, ...);
#define WL3_LOG_MESSAGE_CHARS 1599u
void wl3_debug(const char *fmt, ...);
void wl3_log_init(void);
void wl3_config_load(void);
const wl3_config *wl3_settings(void);
int wl3_max_players(void);
/* STARTUP ONLY: not a live uninstaller. */
void wl3_fallback(const char *why);
void wl3_fail_closed(const char *reason);
int wl3_failed_closed(void);
int wl3_feature_active(const wl3_feature *feature);
/* Startup only: no threads may be executing the target sites. strict scans all code. */
int wl3_features_install(HMODULE module, int include_all, int strict, wl3_log_fn log);
void wl3_features_post_init(void);
int wl3_features_verify_applied(wl3_log_fn log);
wl3_feature *const *wl3_registry_begin(void);
wl3_feature *const *wl3_registry_end(void);

/* Engine API, also usable in synthetic tests. Prepared plans own their allocation. */
typedef struct {
    const wl3_site *site;
    unsigned char *match, *target;
    size_t length;
    unsigned char before[WL3_MAX_BYTES], after[WL3_MAX_BYTES];
    void *allocation, *trampoline, *original_storage;
    int already, applied;
    int match_count; /* locator diagnostics: 0, 1, or 2 (at least two) */
    DWORD protection;
    wl3_feature *owner;
} wl3_plan;
int wl3_prepare_patch(HMODULE module, const wl3_patch *patch, int strict, wl3_plan *plan, wl3_log_fn log);
int wl3_prepare_hook(HMODULE module, const wl3_hook *hook, int strict, wl3_plan *plan, wl3_log_fn log);
int wl3_build_hook_at(unsigned char *target, const wl3_hook *hook, wl3_plan *plan, wl3_log_fn log);
int wl3_plans_overlap(const wl3_plan *a, const wl3_plan *b);
int wl3_commit(wl3_plan *plans, size_t count, wl3_log_fn log);
int wl3_restore(wl3_plan *plan, wl3_log_fn log);
void wl3_plan_discard(wl3_plan *plan);
void *wl3_alloc_near(const void *target, size_t size);

```

### mod/src/core/il2cpp.h

```c
#pragma once
#include "framework.h"
typedef struct Il2CppClass Il2CppClass;
typedef struct MethodInfo MethodInfo;
typedef struct FieldInfo FieldInfo;
typedef struct Il2CppObject Il2CppObject;
typedef struct Il2CppString Il2CppString;
typedef struct Il2CppArray Il2CppArray;
typedef struct Il2CppThread Il2CppThread;
void wl3_il2cpp_bind(HMODULE module);
FARPROC wl3_il2cpp_export(const char *name);
void *wl3_rva(DWORD rva);
Il2CppThread *wl3_thread_attach(void);
void wl3_thread_detach(Il2CppThread *thread);
Il2CppClass *wl3_class(const char *namespaze,const char *name); /* Outer.Inner or Outer/Inner */
const MethodInfo *wl3_method(Il2CppClass *klass,const char *name,int argc);
void *wl3_method_pointer(const MethodInfo *method);
size_t wl3_method_count(Il2CppClass *klass);
ptrdiff_t wl3_field_offset(Il2CppClass *klass,const char *name);
int wl3_static_get(Il2CppClass *klass,const char *name,void *out);
int wl3_static_set(Il2CppClass *klass,const char *name,void *value);
Il2CppObject *wl3_object_new(Il2CppClass *klass);
Il2CppString *wl3_string_new(const char *utf8);
Il2CppArray *wl3_array_new(Il2CppClass *element,size_t count);
int wl3_check_offsets(const wl3_offset_check *checks,size_t count);
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value);
uint32_t wl3_gc_handle(Il2CppObject *object,int pinned);
Il2CppObject *wl3_gc_target(uint32_t handle);
void wl3_gc_free(uint32_t handle);

```

### mod/src/patch.h

```c
// Locating and applying the Wasteland 3 multiplayer fixes inside a loaded GameAssembly.dll image.
#pragma once
#include "core/framework.h"



typedef enum {
    WL3_PATCH_APPLIED = 0,
    WL3_PATCH_ALREADY_APPLIED,
    WL3_PATCH_NOT_FOUND,      // code doesn't match this game build; nothing was changed
    WL3_PATCH_AMBIGUOUS,      // pattern matched more than once; nothing was changed
    WL3_PATCH_PROTECT_FAILED,
} wl3_patch_result;

// Applies every fix to the module mapped at `base`. Returns the worst result.
wl3_patch_result wl3_apply_patches(HMODULE base, wl3_log_fn log);

```

### Hardening h1 regression tests

`build.bat` also builds `test_config`, `test_fail_closed` and `test_image_gate`. `run_tests.bat` invokes `test/test_framework_h1.py`, which uses the same `WL3_OUT` and keeps config fixtures and a checksum-modified game-DLL copy there. Both duplicate orders, repeated overrides, invalid recognized values, missing config, 32-thread fail-closed calls, the real supported image and both normal/strict mismatched-image installation paths are checked. The source `re/GameAssembly.dll` is never modified.
