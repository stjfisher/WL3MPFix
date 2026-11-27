@echo off
rem Builds the mod and its tests. Output goes to bin\ and obj\ next to this file, or to %WL3_OUT%\bin and
rem %WL3_OUT%\obj when WL3_OUT is set (absolute path). Agents working in parallel must each set their own
rem WL3_OUT, e.g. set WL3_OUT=<repo>\build\t03-lobby
rem WL3_FEATURES (optional): space-separated feature sources to compile instead of every src\features\*.c, so an
rem agent can iterate without being broken by another agent's unfinished file. A full build (WL3_FEATURES unset)
rem must pass before an agent reports its task done.
rem WL3_PUBLIC (optional): 1 builds the public release, twin the same features plus the debug and harness ones. Both
rem refuse the variables below that change what cl and link build, so the two differ only by those features.
setlocal
set "CAPSTONE_PY=%WL3_CAPSTONE_PY%"
if not defined CAPSTONE_PY set "CAPSTONE_PY=python"
if not defined WL3_PUBLIC goto :public_checked
if not "%WL3_PUBLIC%"=="1" if not "%WL3_PUBLIC%"=="twin" (echo build.bat: WL3_PUBLIC must be 1 or twin, not %WL3_PUBLIC%& exit /b 1)
for %%v in (CL _CL_ LINK _LINK_ WL3_FEATURES WL3_AUTOUPDATE_TEST) do if defined %%v (echo build.bat: WL3_PUBLIC builds refuse %%v; clear it& exit /b 1)
if "%WL3_PUBLIC%"=="1" if not "%WL3_RELEASE%"=="1" (echo build.bat: WL3_PUBLIC=1 needs WL3_RELEASE=1& exit /b 1)
if "%WL3_PUBLIC%"=="1" if not defined WL3_VERSION_STR (echo build.bat: WL3_PUBLIC=1 needs WL3_VERSION_STR& exit /b 1)
if not exist "%CAPSTONE_PY%" (echo build.bat: WL3_PUBLIC builds need the capstone Python, WL3_CAPSTONE_PY& exit /b 1)
if defined WL3_VERSION_STR "%CAPSTONE_PY%" -c "import os,re,sys;sys.exit(0 if re.fullmatch('[0-9A-Za-z.+-]+',os.environ['WL3_VERSION_STR']) else 1)" || (echo build.bat: WL3_VERSION_STR may hold only letters, digits, '.', '+' and '-'& exit /b 1)
if not defined WL3_OUT (echo build.bat: WL3_PUBLIC builds need WL3_OUT, a folder outside mod\& exit /b 1)
"%CAPSTONE_PY%" -c "import os,sys;o,m=(os.path.normcase(os.path.realpath(p)) for p in sys.argv[1:]);sys.exit(o==m or o.startswith(m+os.sep))" "%WL3_OUT%" "%~dp0." || (echo build.bat: WL3_PUBLIC builds need a WL3_OUT outside mod\& exit /b 1)
:public_checked
call "%~dp0..\tools\msvc_env.bat" || exit /b 1
cd /d "%~dp0"
set "GAME_DLL=..\re\GameAssembly.dll"
if defined WL3_RE_DATA set "GAME_DLL=%WL3_RE_DATA%\re\GameAssembly.dll"
if "%WL3_OUT%"=="" (set "OUT=%~dp0.") else (set "OUT=%WL3_OUT%")
set "BIN=%OUT%\bin"
set "OBJ=%OUT%\obj"
for %%m in ("%BIN%\build-mode.txt" "%OUT%\build-source.txt") do if exist %%m del %%m
for %%m in ("%BIN%\build-mode.txt" "%OUT%\build-source.txt") do if exist %%m (echo build.bat: could not delete %%~m& exit /b 1)
if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"
if not exist "%OBJ%\scan" mkdir "%OBJ%\scan"
set FLAGS=/nologo /std:c17 /O2 /W4 /WX /we4062 /MT /GS
if "%WL3_PUBLIC%"=="1" set "FLAGS=%FLAGS% /DWL3_PUBLIC=1"
set CORE=src\core\image.c src\core\engine.c src\core\registry.c src\core\config_log.c src\core\il2cpp.c src\core\early.c
set GAMESRC=
if exist src\game\*.c set GAMESRC=src\game\*.c
if "%WL3_FEATURES%"=="" (set "FEATURES=src\features\*.c") else (set "FEATURES=%WL3_FEATURES%")
set "PUBLIC_BUILD="
if "%WL3_PUBLIC%"=="1" set "PUBLIC_BUILD=public"
if "%WL3_PUBLIC%"=="twin" set "PUBLIC_BUILD=twin"
set "BUILD_MODE=default"
if defined PUBLIC_BUILD set "BUILD_MODE=%PUBLIC_BUILD%"
if defined PUBLIC_BUILD ("%CAPSTONE_PY%" tools\buildinfo.py %PUBLIC_BUILD% "%OBJ%\build-source.txt" || exit /b 1)
if defined PUBLIC_BUILD ("%CAPSTONE_PY%" tools\feature_list.py %PUBLIC_BUILD% "%OBJ%\features.rsp" || exit /b 1)
if defined PUBLIC_BUILD set "FEATURES=@"%OBJ%\features.rsp""
rem A test that compiles a source public_exclude.txt leaves out takes its scope's guard (both: NET_TESTS, public:
rem DEBUG_TESTS) here and in test\run_tests.bat.
set "NET_TESTS=1"
set "DEBUG_TESTS=1"
if defined WL3_PUBLIC set "NET_TESTS="
if "%WL3_PUBLIC%"=="1" set "DEBUG_TESTS="
rem Release packaging: WL3_RELEASE=1 adds symbols (version.pdb next to version.dll) with the same /OPT:REF,ICF code
rem layout as a normal build; WL3_VERSION_STR (e.g. 2.0.0-rc1) sets the version shown in WL3MPFix.log. /PDBALTPATH
rem keeps the builder's folder out of the DLL's debug directory.
set RELFLAGS=
set RELLINK=
if "%WL3_RELEASE%"=="1" set "RELFLAGS=/Zi /Fd"%OBJ%\\""
if "%WL3_RELEASE%"=="1" set "RELLINK=/DEBUG:FULL /OPT:REF /OPT:ICF /INCREMENTAL:NO /PDB:"%BIN%\version.pdb" /PDBALTPATH:version.pdb"
if not "%WL3_VERSION_STR%"=="" set "RELFLAGS=%RELFLAGS% /DWL3_VERSION_RAW=%WL3_VERSION_STR%"
rem t37-autoupdate: WL3_UPDATE_SERIAL (decimal) is the release serial compiled into version.dll; auto-update installs only
rem higher serials and publish.py reads it back from the DLL. A release build (WL3_RELEASE=1) without it gets the UTC
rem minutes since 2026-01-01, so later builds always have higher serials. Other builds default to serial 0.
rem WL3_AUTOUPDATE_TEST=1 adds the TEST key (local tests only); 2 / 3 also break start-up on purpose. Never for a release.
if defined WL3_PUBLIC goto :serial_done
if "%WL3_RELEASE%"=="1" if "%WL3_UPDATE_SERIAL%"=="" for /f %%s in ('call "%CAPSTONE_PY%" -c "import time;print((int(time.time())-1767225600)//60)"') do set "WL3_UPDATE_SERIAL=%%s"
if "%WL3_RELEASE%"=="1" if "%WL3_UPDATE_SERIAL%"=="" (echo build.bat: no release serial from "%CAPSTONE_PY%"& exit /b 1)
if not "%WL3_UPDATE_SERIAL%"=="" set "RELFLAGS=%RELFLAGS% /DWL3_UPDATE_SERIAL_RAW=%WL3_UPDATE_SERIAL%"
if not "%WL3_AUTOUPDATE_TEST%"=="" set "RELFLAGS=%RELFLAGS% /DWL3_AUTOUPDATE_TEST=%WL3_AUTOUPDATE_TEST%"
if not "%WL3_UPDATE_SERIAL%%WL3_AUTOUPDATE_TEST%"=="" echo autoupdate: serial=%WL3_UPDATE_SERIAL% test=%WL3_AUTOUPDATE_TEST%
:serial_done
cl %FLAGS% %RELFLAGS% /Fo"%OBJ%\\" /LD src\core\proxy.c %CORE% %GAMESRC% %FEATURES% /link /DEF:src\version.def /OUT:"%BIN%\version.dll" /IMPLIB:"%OBJ%\version.lib" %RELLINK% kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_patch.c src\patch.c src\core\engine.c src\features\ammo_fix.c /link /OUT:"%BIN%\test_patch.exe" kernel32.lib || exit /b 1
cl %FLAGS% /DWL3_TEST_FORCE_SCAN /Fo"%OBJ%\scan\\" test\test_patch.c src\patch.c src\core\engine.c src\features\ammo_fix.c /link /OUT:"%BIN%\test_patch_scan.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_proxy.c /link /OUT:"%BIN%\test_proxy.exe" kernel32.lib || exit /b 1
if not exist "%OUT%\config-test" mkdir "%OUT%\config-test"
cl %FLAGS% /Fo"%OBJ%\\" test\test_config.c src\core\config_log.c src\core\early.c /link /OUT:"%OUT%\config-test\test_config.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_fail_closed.c src\core\config_log.c src\core\early.c /link /OUT:"%BIN%\test_fail_closed.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_image_gate.c %CORE% src\features\ammo_fix.c /link /OUT:"%BIN%\test_image_gate.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_hook.c src\core\engine.c /link /OUT:"%BIN%\test_hook.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_gate_unwind.c src\core\engine.c src\features\combat_gate.c /link /OUT:"%BIN%\test_gate_unwind.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_il2cpp_rva.c src\core\il2cpp.c /link /OUT:"%BIN%\test_il2cpp_rva.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_il2cpp_list.c src\core\il2cpp.c /link /OUT:"%BIN%\test_il2cpp_list.exe" /IMPLIB:"%OBJ%\test_il2cpp_list.lib" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat.c /link /OUT:"%BIN%\test_combat.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_runtime.c /link /OUT:"%BIN%\test_combat_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_aplog.c /link /OUT:"%BIN%\test_combat_aplog.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_turnlog.c src\features\combat_turnlog_logic.c src\features\combat_allyturn_logic.c src\features\combat_policy.c /link /OUT:"%BIN%\test_combat_turnlog.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_equip_wait.c src\features\combat_equip_wait_logic.c src\features\combat_move_sync_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_equip_wait.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_turnstart.c /link /OUT:"%BIN%\test_combat_turnstart.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_allyturn.c src\features\combat_allyturn_logic.c /link /OUT:"%BIN%\test_combat_allyturn.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_deathturn.c src\features\combat_deathturn_logic.c /link /OUT:"%BIN%\test_combat_deathturn.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_prepare.c src\features\combat_prepare_logic.c /link /OUT:"%BIN%\test_combat_prepare.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_turnflow.c src\features\combat_allyturn_logic.c src\features\combat_policy.c /link /OUT:"%BIN%\test_combat_turnflow.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_phase.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_race.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_phase_race.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_callers.c src\features\combat_phase_callers.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_phase_callers.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_runtime.c src\features\combat_phase_callers.c src\features\combat_phase_logic.c src\features\combat_turnlog_logic.c src\features\combat_gate.c src\features\combat_policy.c src\features\combat_queue_logic.c /link /OUT:"%BIN%\test_combat_phase_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_hud.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_phase_hud.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_hover.c src\features\combat_phase_hover_logic.c src\features\combat_phase_logic.c src\features\ping_logic.c /link /OUT:"%BIN%\test_combat_phase_hover.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_hover_runtime.c src\features\combat_phase_hover_logic.c src\features\combat_phase_logic.c src\features\ping_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_phase_hover_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_aim_pose.c src\features\combat_aim_pose_logic.c src\features\combat_phase_logic.c src\features\ping_logic.c /link /OUT:"%BIN%\test_combat_aim_pose.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_aim_pose_runtime.c src\features\combat_aim_pose_logic.c src\features\combat_phase_logic.c src\features\ping_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_aim_pose_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_camera.c src\features\combat_phase_camera_logic.c /link /OUT:"%BIN%\test_combat_phase_camera.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_phase_camera_sites.c test\combat_phase_camera_sites.c /link /OUT:"%BIN%\test_combat_phase_camera_sites.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_queue.c src\features\combat_queue_logic.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_queue.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_queue_args.c src\features\combat_queue_args.c src\features\combat_queue_logic.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_queue_args.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_queue_sites.c src\features\combat_queue_sites.c src\features\combat_queue_args.c src\features\combat_queue_logic.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_queue_sites.exe" kernel32.lib || exit /b 1
rem The exhaustive model compiles the core with small capacities, in its own object directory.
if not exist "%OBJ%\race" mkdir "%OBJ%\race"
cl %FLAGS% /DWL3_CQ_RECORDS=6u /DWL3_CQ_HOLDS=4u /DWL3_CQ_COUNTED=8u /DWL3_CQ_OPEN=4u /DWL3_CQ_BLOCKS=4u /DWL3_CQ_HELD=4u /Fo"%OBJ%\race\\" test\test_combat_queue_race.c src\features\combat_queue_logic.c src\features\combat_phase_logic.c /link /OUT:"%BIN%\test_combat_queue_race.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_queue_runtime.c src\features\combat_queue_logic.c src\features\combat_queue_args.c src\features\combat_queue_sites.c src\features\combat_phase_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_queue_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_move_sync.c src\features\combat_move_sync_logic.c /link /OUT:"%BIN%\test_combat_move_sync.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_move_sync_race.c src\features\combat_move_sync_logic.c /link /OUT:"%BIN%\test_combat_move_sync_race.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_move_sync_runtime.c src\features\combat_move_sync_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_move_sync_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ap_trace.c src\features\ap_trace_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_ap_trace.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_free_attack_swap.c src\features\free_attack_swap_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_free_attack_swap.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_delayed_strike_line.c src\features\delayed_strike_line_logic.c /link /OUT:"%BIN%\test_delayed_strike_line.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_delayed_strike_line_runtime.c src\features\delayed_strike_line_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_delayed_strike_line_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_pos_sync_runtime.c src\features\pos_sync_logic.c /link /OUT:"%BIN%\test_pos_sync_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_hud.c src\features\combat_policy.c /link /OUT:"%BIN%\test_combat_hud.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_car.c src\features\combat_policy.c /link /OUT:"%BIN%\test_combat_car.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ui_waiting.c src\features\ui_logic.c /link /OUT:"%BIN%\test_ui_waiting.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_net.c /link /OUT:"%BIN%\test_net.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_net_echo.c /link /OUT:"%BIN%\test_net_echo.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_net_echo_runtime.c src\features\net_echo_logic.c /link /OUT:"%BIN%\test_net_echo_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_net_runtime.c /link /OUT:"%BIN%\test_net_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_exit.c /link /OUT:"%BIN%\test_exit.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_exit_runtime.c /link /OUT:"%BIN%\test_exit_runtime.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_exit_wait.c /link /OUT:"%BIN%\test_exit_wait.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_registry.c src\core\registry.c src\core\engine.c src\core\config_log.c src\core\early.c /link /OUT:"%BIN%\test_registry.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_harness.c src\core\early.c /link /OUT:"%BIN%\test_harness.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_harness_input.c src\core\early.c /link /OUT:"%BIN%\test_harness_input.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_own.c src\features\own_logic.c /link /OUT:"%BIN%\test_own.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_script.c /link /OUT:"%BIN%\test_script.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_script_staging.c /link /OUT:"%BIN%\test_script_staging.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_quest.c /link /OUT:"%BIN%\test_quest.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_verify.c %CORE% %GAMESRC% %FEATURES% /link /OUT:"%BIN%\test_verify.exe" kernel32.lib || exit /b 1
if "%WL3_PUBLIC%"=="1" "%BIN%\test_verify.exe" --public-registry || exit /b 1
if "%WL3_PUBLIC%"=="twin" "%BIN%\test_verify.exe" --public-registry >nul && (echo build.bat: test_verify --public-registry passes on the twin, whose debug features it should refuse& exit /b 1)
if not defined WL3_PUBLIC if not defined WL3_FEATURES "%BIN%\test_verify.exe" --public-registry > "%OBJ%\public-registry.txt" && (echo build.bat: test_verify --public-registry passes on a default build, which links auto-update and log upload& exit /b 1)
if not defined WL3_PUBLIC if not defined WL3_FEATURES for %%f in (autoupdate autoupdate_menu logstream logstream_quit) do findstr /b /c:"FAIL public registry: %%f (" "%OBJ%\public-registry.txt" >nul || (echo build.bat: test_verify --public-registry doesn't refuse %%f on a default build& exit /b 1)
set "WL3_BIN=%BIN%"
cl %FLAGS% /Fo"%OBJ%\\" test\test_conv.c /link /OUT:"%BIN%\test_conv.exe" kernel32.lib || exit /b 1
"%BIN%\test_conv.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_conv_runtime.c /link /OUT:"%BIN%\test_conv_runtime.exe" kernel32.lib || exit /b 1
"%BIN%\test_conv_runtime.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity.c src\game\players.c /link /OUT:"%BIN%\test_identity.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_transport.c src\game\players.c /link /OUT:"%BIN%\test_identity_transport.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_transport.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_admission.c src\game\players.c /link /OUT:"%BIN%\test_identity_admission.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_admission.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_rejoin.c /link /OUT:"%BIN%\test_identity_rejoin.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_rejoin.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_events.c /link /OUT:"%BIN%\test_identity_events.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_events.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_creation.c /link /OUT:"%BIN%\test_identity_creation.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_creation.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_creation_nav.c src\features\own_logic.c /link /OUT:"%BIN%\test_identity_creation_nav.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_creation_nav.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_identity_factionfail.c /link /OUT:"%BIN%\test_identity_factionfail.exe" kernel32.lib || exit /b 1
"%BIN%\test_identity_factionfail.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_lobby.c /link /OUT:"%BIN%\test_lobby.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ui.c src\features\ui_logic.c /link /OUT:"%BIN%\test_ui.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_revive_portrait.c src\features\ui_logic.c /link /OUT:"%BIN%\test_revive_portrait.exe" kernel32.lib || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_netmsg.c /link /OUT:"%BIN%\test_netmsg.exe" kernel32.lib || exit /b 1
"%BIN%\test_netmsg.exe" || exit /b 1
"%BIN%\test_lobby.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ai_los.c /link /OUT:"%BIN%\test_ai_los.exe" kernel32.lib || exit /b 1
"%BIN%\test_ai_los.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_two_way_los.c /link /OUT:"%BIN%\test_two_way_los.exe" kernel32.lib || exit /b 1
"%BIN%\test_two_way_los.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_two_way_los_net.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_two_way_los_net.exe" kernel32.lib || exit /b 1
"%BIN%\test_two_way_los_net.exe" || exit /b 1
"%BIN%\test_two_way_los_net.exe" --guest-collision || exit /b 1
"%BIN%\test_two_way_los_net.exe" --refused || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_unet_public.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_unet_public.exe" kernel32.lib || exit /b 1
"%BIN%\test_unet_public.exe" || exit /b 1
for %%s in (offsets no-field donor missing flush optional) do "%BIN%\test_unet_public.exe" --bind %%s || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_pos_sync_2p.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_pos_sync_2p.exe" kernel32.lib || exit /b 1
"%BIN%\test_pos_sync_2p.exe" || exit /b 1
"%BIN%\test_pos_sync_2p.exe" --offsets || exit /b 1
"%BIN%\test_pos_sync_2p.exe" --refused || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_loot_heal_net.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_loot_heal_net.exe" kernel32.lib || exit /b 1
"%BIN%\test_loot_heal_net.exe" || exit /b 1
"%BIN%\test_loot_heal_net.exe" --refused || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ping_net.c src\features\ping_logic.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_ping_net.exe" kernel32.lib || exit /b 1
"%BIN%\test_ping_net.exe" || exit /b 1
"%BIN%\test_ping_net.exe" --refused || exit /b 1
"%BIN%\test_ping_net.exe" --late-uptime || exit /b 1
for %%s in (host-first host-late guest-late) do "%BIN%\test_ping_net.exe" --collision %%s || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_two_way_los_units.c /link /OUT:"%BIN%\test_two_way_los_units.exe" kernel32.lib || exit /b 1
"%BIN%\test_two_way_los_units.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_two_way_los_rooms.c /link /OUT:"%BIN%\test_two_way_los_rooms.exe" kernel32.lib || exit /b 1
"%BIN%\test_two_way_los_rooms.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_arc_fix.c /link /OUT:"%BIN%\test_arc_fix.exe" kernel32.lib || exit /b 1
"%BIN%\test_arc_fix.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ai_search_end.c /link /OUT:"%BIN%\test_ai_search_end.exe" kernel32.lib || exit /b 1
"%BIN%\test_ai_search_end.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_npc_turn_guard.c /link /OUT:"%BIN%\test_npc_turn_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_npc_turn_guard.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_path_preview_guard.c src\core\engine.c src\features\combat_gate.c /link /OUT:"%BIN%\test_path_preview_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_path_preview_guard.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_merchant_equip_guard.c src\features\merchant_equip_guard_logic.c /link /OUT:"%BIN%\test_merchant_equip_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_merchant_equip_guard.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_refill.c src\features\combat_refill_logic.c /link /OUT:"%BIN%\test_combat_refill.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_refill.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_endlog.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_endlog.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_endlog.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_recover_after_combat.c /link /OUT:"%BIN%\test_recover_after_combat.exe" kernel32.lib || exit /b 1
"%BIN%\test_recover_after_combat.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_doctor.c src\features\loot_logic.c /link /OUT:"%BIN%\test_doctor.exe" kernel32.lib || exit /b 1
"%BIN%\test_doctor.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_shared_xp.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_shared_xp.exe" kernel32.lib || exit /b 1
"%BIN%\test_shared_xp.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_consumable_log.c /link /OUT:"%BIN%\test_consumable_log.exe" kernel32.lib || exit /b 1
"%BIN%\test_consumable_log.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_refill_return_fix.c src\features\consumable_log_logic.c /link /OUT:"%BIN%\test_refill_return_fix.exe" kernel32.lib || exit /b 1
"%BIN%\test_refill_return_fix.exe" "%GAME_DLL%" || exit /b 1
if not exist "%OBJ%\csl-reset" mkdir "%OBJ%\csl-reset"
cl %FLAGS% /Fo"%OBJ%\\" test\test_statusfx.c /link /OUT:"%BIN%\test_statusfx.exe" kernel32.lib || exit /b 1
"%BIN%\test_statusfx.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_plate_resync.c /link /OUT:"%BIN%\test_plate_resync.exe" kernel32.lib || exit /b 1
"%BIN%\test_plate_resync.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_compat2p.c src\features\own_compat2p_logic.c /link /OUT:"%BIN%\test_compat2p.exe" kernel32.lib || exit /b 1
"%BIN%\test_compat2p.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_squad_load.c src\features\squad_load_logic.c /link /OUT:"%BIN%\test_squad_load.exe" kernel32.lib || exit /b 1
"%BIN%\test_squad_load.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_squad_load_skip.c src\features\squad_load_logic.c /link /OUT:"%BIN%\test_squad_load_skip.exe" kernel32.lib || exit /b 1
"%BIN%\test_squad_load_skip.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_retrain_guard.c src\features\retrain_guard_logic.c /link /OUT:"%BIN%\test_retrain_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_retrain_guard.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_own_trade_remember.c src\features\own_logic.c /link /OUT:"%BIN%\test_own_trade_remember.exe" kernel32.lib || exit /b 1
"%BIN%\test_own_trade_remember.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_own_trade_removal.c src\features\own_logic.c /link /OUT:"%BIN%\test_own_trade_removal.exe" kernel32.lib || exit /b 1
"%BIN%\test_own_trade_removal.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_skill.c src\features\mod_skill_logic.c /link /OUT:"%BIN%\test_mod_skill.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_skill.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ping.c /link /OUT:"%BIN%\test_ping.exe" kernel32.lib || exit /b 1
"%BIN%\test_ping.exe" || exit /b 1
if not exist "%OBJ%\autoupdate-test" mkdir "%OBJ%\autoupdate-test"
cl %FLAGS% /Fo"%OBJ%\\" test\test_save_dedupe.c /link /OUT:"%BIN%\test_save_dedupe.exe" kernel32.lib || exit /b 1
"%BIN%\test_save_dedupe.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_save_dedupe_runtime.c /link /OUT:"%BIN%\test_save_dedupe_runtime.exe" kernel32.lib || exit /b 1
"%BIN%\test_save_dedupe_runtime.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_worldmap_gate.c /link /OUT:"%BIN%\test_worldmap_gate.exe" kernel32.lib || exit /b 1
"%BIN%\test_worldmap_gate.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_angela_repeat.c /link /OUT:"%BIN%\test_angela_repeat.exe" kernel32.lib || exit /b 1
"%BIN%\test_angela_repeat.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_join_fix.c /link /OUT:"%BIN%\test_combat_join_fix.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_join_fix.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_ooc_ap_fix.c src\features\combat_ooc_ap_fix_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_combat_ooc_ap_fix.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_ooc_ap_fix.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_end_pc_guard.c /link /OUT:"%BIN%\test_combat_end_pc_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_end_pc_guard.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_banner.c /link /OUT:"%BIN%\test_combat_banner.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_banner.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_combat_waiting_label.c /link /OUT:"%BIN%\test_combat_waiting_label.exe" kernel32.lib || exit /b 1
"%BIN%\test_combat_waiting_label.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ui_profile.c src\features\managed_exception.c src\features\managed_exception_logic.c /link /OUT:"%BIN%\test_ui_profile.exe" kernel32.lib || exit /b 1
"%BIN%\test_ui_profile.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_move_range_guard.c /link /OUT:"%BIN%\test_move_range_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_move_range_guard.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_car_path_guard.c src\features\car_path_guard_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_car_path_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_car_path_guard.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_car_path_push.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_car_path_push.exe" kernel32.lib || exit /b 1
"%BIN%\test_car_path_push.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_shot_timing.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_shot_timing.exe" kernel32.lib || exit /b 1
"%BIN%\test_shot_timing.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_deferred_crouch_guard.c src\features\deferred_crouch_guard_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_deferred_crouch_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_deferred_crouch_guard.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_door_log.c src\features\door_log_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_door_log.exe" kernel32.lib || exit /b 1
"%BIN%\test_door_log.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_door_vision_scene.c /link /OUT:"%BIN%\test_door_vision_scene.exe" kernel32.lib || exit /b 1
"%BIN%\test_door_vision_scene.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_door_sync.c src\features\door_log_logic.c src\features\door_sync_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_door_sync.exe" kernel32.lib || exit /b 1
"%BIN%\test_door_sync.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_door_sync_net.c src\features\door_sync_logic.c src\features\door_log_logic.c src\features\combat_turnlog_logic.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_door_sync_net.exe" kernel32.lib || exit /b 1
"%BIN%\test_door_sync_net.exe" || exit /b 1
"%BIN%\test_door_sync_net.exe" --guest-collision || exit /b 1
"%BIN%\test_door_sync_net.exe" --tick-taken || exit /b 1
"%BIN%\test_door_sync_net.exe" --init-fails || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mob_destroy_finish.c src\features\mob_destroy_finish_logic.c /link /OUT:"%BIN%\test_mob_destroy_finish.exe" kernel32.lib || exit /b 1
"%BIN%\test_mob_destroy_finish.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_hazard_expire_fix.c src\features\hazard_expire_fix_logic.c /link /OUT:"%BIN%\test_hazard_expire_fix.exe" kernel32.lib || exit /b 1
"%BIN%\test_hazard_expire_fix.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_ambush_end_fix.c src\features\ambush_end_fix_logic.c src\features\combat_turnlog_logic.c /link /OUT:"%BIN%\test_ambush_end_fix.exe" kernel32.lib || exit /b 1
"%BIN%\test_ambush_end_fix.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_local_queue_isolate.c src\features\handler_throw.c src\features\handler_throw_logic.c src\features\managed_exception.c src\features\managed_exception_logic.c /link /OUT:"%BIN%\test_local_queue_isolate.exe" kernel32.lib || exit /b 1
"%BIN%\test_local_queue_isolate.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_packet_isolate.c src\features\packet_isolate_logic.c src\features\handler_throw.c src\features\handler_throw_logic.c src\features\managed_exception.c src\features\managed_exception_logic.c /link /OUT:"%BIN%\test_packet_isolate.exe" kernel32.lib || exit /b 1
"%BIN%\test_packet_isolate.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_netmsg_reader.c src\game\netmsg.c src\features\packet_isolate.c src\features\packet_isolate_logic.c src\features\handler_throw.c src\features\handler_throw_logic.c src\features\managed_exception.c src\features\managed_exception_logic.c /link /OUT:"%BIN%\test_netmsg_reader.exe" kernel32.lib || exit /b 1
"%BIN%\test_netmsg_reader.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_managed_exception.c src\features\managed_exception_logic.c /link /OUT:"%BIN%\test_managed_exception.exe" kernel32.lib || exit /b 1
"%BIN%\test_managed_exception.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_invoke_failure.c src\features\managed_exception_logic.c src\features\own_runtime.c /link /OUT:"%BIN%\test_invoke_failure.exe" kernel32.lib || exit /b 1
"%BIN%\test_invoke_failure.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_drop_diagnostics.c src\features\drop_diagnostics_logic.c /link /OUT:"%BIN%\test_drop_diagnostics.exe" kernel32.lib || exit /b 1
"%BIN%\test_drop_diagnostics.exe" "%GAME_DLL%" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_loot_heal.c src\features\loot_logic.c /link /OUT:"%BIN%\test_loot_heal.exe" kernel32.lib || exit /b 1
"%BIN%\test_loot_heal.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_loot_guard.c src\features\loot_logic.c /link /OUT:"%BIN%\test_loot_guard.exe" kernel32.lib || exit /b 1
"%BIN%\test_loot_guard.exe" || exit /b 1
"%CAPSTONE_PY%" tools\verify_manifest.py || (echo build.bat: capstone manifest audit failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_phase_callers.py "%GAME_DLL%" || (echo build.bat: the shared phase's caller scan failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_command_sites.py "%GAME_DLL%" || (echo build.bat: the command queue's site scan failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_move_sync_sites.py "%GAME_DLL%" || (echo build.bat: the move correction's site scan failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_camera_sites.py "%GAME_DLL%" || (echo build.bat: the camera's site scan failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_equip_wait_sites.py "%GAME_DLL%" || (echo build.bat: the End Turn equip wait's site scan failed with "%CAPSTONE_PY%"& exit /b 1)
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_options.c src\features\mod_options_logic.c /link /OUT:"%BIN%\test_mod_options.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_options.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_conv_travel.c src\features\mod_options_logic.c /link /OUT:"%BIN%\test_conv_travel.exe" kernel32.lib || exit /b 1
"%BIN%\test_conv_travel.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_options_runtime.c src\features\mod_options_logic.c /link /OUT:"%BIN%\test_mod_options_runtime.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_options_runtime.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_options_settings.c src\features\mod_options_logic.c /link /OUT:"%BIN%\test_mod_options_settings.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_options_settings.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_options_transport.c src\features\mod_options_logic.c src\features\unet_public.c src\features\unet_public_logic.c /link /OUT:"%BIN%\test_mod_options_transport.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_options_transport.exe" || exit /b 1
"%BIN%\test_mod_options_transport.exe" --refused || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_options_ui.c src\features\mod_options_logic.c /link /OUT:"%BIN%\test_mod_options_ui.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_options_ui.exe" || exit /b 1
cl %FLAGS% /Fo"%OBJ%\\" test\test_mod_options_campaign.c src\features\mod_options_logic.c /link /OUT:"%BIN%\test_mod_options_campaign.exe" kernel32.lib || exit /b 1
"%BIN%\test_mod_options_campaign.exe" || exit /b 1
rem Only a build that passed every step gets build-mode.txt and build-source.txt (both deleted at its start):
rem test\run_tests.bat trusts them to describe bin\.
if defined PUBLIC_BUILD move /y "%OBJ%\build-source.txt" "%OUT%\build-source.txt" >nul || exit /b 1
> "%BIN%\build-mode.txt" echo %BUILD_MODE%
echo Build OK (W4 WX, capstone hook manifest audited) -^> %BIN%
