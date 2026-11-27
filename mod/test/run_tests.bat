@echo off
rem Runs the regression suite against the binaries in bin\ (or %WL3_OUT%\bin when WL3_OUT is set), with the tests of
rem the build mode build.bat wrote to bin\build-mode.txt (WL3_PUBLIC's when there is none).
setlocal
cd /d "%~dp0.."
if "%WL3_OUT%"=="" (set "BIN=%CD%\bin") else (set "BIN=%WL3_OUT%\bin")
set "ASKED=default"
if "%WL3_PUBLIC%"=="1" set "ASKED=public"
if "%WL3_PUBLIC%"=="twin" set "ASKED=twin"
if defined WL3_PUBLIC if "%ASKED%"=="default" (echo run_tests.bat: WL3_PUBLIC must be 1 or twin, not %WL3_PUBLIC%& exit /b 1)
set "MODE="
if exist "%BIN%\build-mode.txt" set /p MODE=<"%BIN%\build-mode.txt"
if not defined MODE set "MODE=%ASKED%"
if defined WL3_PUBLIC if not "%ASKED%"=="%MODE%" (echo run_tests.bat: WL3_PUBLIC=%WL3_PUBLIC% contradicts %BIN%\build-mode.txt, which says %MODE%& exit /b 1)
if not "%MODE%"=="default" if not "%MODE%"=="public" if not "%MODE%"=="twin" (echo run_tests.bat: unknown build mode "%MODE%" in %BIN%\build-mode.txt& exit /b 1)
echo run_tests.bat: %MODE% build
set "NET_TESTS=1"
set "DEBUG_TESTS=1"
if not "%MODE%"=="default" set "NET_TESTS="
if "%MODE%"=="public" set "DEBUG_TESTS="
set "CAPSTONE_PY=%WL3_CAPSTONE_PY%"
if not defined CAPSTONE_PY set "CAPSTONE_PY=python"
set GAME=..\re\GameAssembly.dll
if defined WL3_RE_DATA set "GAME=%WL3_RE_DATA%\re\GameAssembly.dll"
if not "%~1"=="" set "GAME=%~1"
"%BIN%\test_patch.exe" "%GAME%" || exit /b 1
"%BIN%\test_patch_scan.exe" "%GAME%" || exit /b 1
"%BIN%\test_proxy.exe" "%BIN%\version.dll" || exit /b 1
"%BIN%\test_hook.exe" || exit /b 1
"%BIN%\test_gate_unwind.exe" || exit /b 1
"%BIN%\test_il2cpp_rva.exe" || exit /b 1
"%BIN%\test_il2cpp_list.exe" || exit /b 1
python test\test_framework_h1.py || exit /b 1
"%BIN%\test_netmsg.exe" || exit /b 1
"%BIN%\test_ai_los.exe" || exit /b 1
"%BIN%\test_two_way_los.exe" "%GAME%" || exit /b 1
"%BIN%\test_two_way_los_net.exe" || exit /b 1
"%BIN%\test_two_way_los_net.exe" --guest-collision || exit /b 1
"%BIN%\test_two_way_los_net.exe" --refused || exit /b 1
"%BIN%\test_unet_public.exe" || exit /b 1
for %%s in (offsets no-field donor missing flush optional) do "%BIN%\test_unet_public.exe" --bind %%s || exit /b 1
"%BIN%\test_pos_sync_2p.exe" || exit /b 1
"%BIN%\test_pos_sync_2p.exe" --offsets || exit /b 1
"%BIN%\test_pos_sync_2p.exe" --refused || exit /b 1
"%BIN%\test_loot_heal_net.exe" || exit /b 1
"%BIN%\test_loot_heal_net.exe" --refused || exit /b 1
"%BIN%\test_ping_net.exe" || exit /b 1
"%BIN%\test_ping_net.exe" --refused || exit /b 1
"%BIN%\test_ping_net.exe" --late-uptime || exit /b 1
for %%s in (host-first host-late guest-late) do "%BIN%\test_ping_net.exe" --collision %%s || exit /b 1
"%BIN%\test_two_way_los_units.exe" "%GAME%" || exit /b 1
"%BIN%\test_two_way_los_rooms.exe" "%GAME%" || exit /b 1
"%BIN%\test_arc_fix.exe" || exit /b 1
"%BIN%\test_ai_search_end.exe" "%GAME%" || exit /b 1
"%BIN%\test_npc_turn_guard.exe" "%GAME%" || exit /b 1
"%BIN%\test_path_preview_guard.exe" "%GAME%" || exit /b 1
"%BIN%\test_merchant_equip_guard.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_refill.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_endlog.exe" "%GAME%" || exit /b 1
"%BIN%\test_recover_after_combat.exe" "%GAME%" || exit /b 1
"%BIN%\test_doctor.exe" || exit /b 1
"%BIN%\test_shared_xp.exe" "%GAME%" || exit /b 1
"%BIN%\test_consumable_log.exe" "%GAME%" || exit /b 1
"%BIN%\test_refill_return_fix.exe" "%GAME%" || exit /b 1
"%BIN%\test_statusfx.exe" || exit /b 1
"%BIN%\test_plate_resync.exe" || exit /b 1
"%BIN%\test_compat2p.exe" || exit /b 1
"%BIN%\test_squad_load.exe" || exit /b 1
"%BIN%\test_squad_load_skip.exe" || exit /b 1
"%BIN%\test_retrain_guard.exe" || exit /b 1
"%BIN%\test_own_trade_remember.exe" || exit /b 1
"%BIN%\test_own_trade_removal.exe" || exit /b 1
"%BIN%\test_mod_skill.exe" || exit /b 1
"%BIN%\test_ping.exe" || exit /b 1
"%BIN%\test_conv.exe" || exit /b 1
"%BIN%\test_conv_runtime.exe" || exit /b 1
"%BIN%\test_combat.exe" || exit /b 1
"%BIN%\test_combat_runtime.exe" || exit /b 1
"%BIN%\test_combat_aplog.exe" || exit /b 1
"%BIN%\test_combat_turnlog.exe" || exit /b 1
"%BIN%\test_combat_equip_wait.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_turnstart.exe" || exit /b 1
"%BIN%\test_combat_allyturn.exe" || exit /b 1
"%BIN%\test_combat_deathturn.exe" || exit /b 1
"%BIN%\test_combat_prepare.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_turnflow.exe" || exit /b 1
"%BIN%\test_combat_phase.exe" || exit /b 1
"%BIN%\test_combat_phase_race.exe" || exit /b 1
"%BIN%\test_combat_phase_callers.exe" || exit /b 1
"%BIN%\test_combat_phase_runtime.exe" || exit /b 1
"%BIN%\test_combat_phase_hud.exe" || exit /b 1
"%BIN%\test_combat_phase_hover.exe" || exit /b 1
"%BIN%\test_combat_phase_hover_runtime.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_aim_pose.exe" || exit /b 1
"%BIN%\test_combat_aim_pose_runtime.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_phase_camera.exe" || exit /b 1
"%BIN%\test_combat_phase_camera_sites.exe" || exit /b 1
"%BIN%\test_combat_queue.exe" || exit /b 1
"%BIN%\test_combat_queue_args.exe" || exit /b 1
"%BIN%\test_combat_queue_sites.exe" || exit /b 1
"%BIN%\test_combat_queue_race.exe" || exit /b 1
"%BIN%\test_combat_queue_runtime.exe" "%GAME%" || exit /b 1
set "WL3_BIN=%BIN%"
"%CAPSTONE_PY%" tools\verify_command_sites.py "%GAME%" --self-test || (echo run_tests.bat: the command queue's site scan self-test failed with "%CAPSTONE_PY%"& exit /b 1)
"%BIN%\test_combat_move_sync.exe" || exit /b 1
"%BIN%\test_combat_move_sync_race.exe" || exit /b 1
"%BIN%\test_combat_move_sync_runtime.exe" "%GAME%" || exit /b 1
"%BIN%\test_ap_trace.exe" "%GAME%" || exit /b 1
"%BIN%\test_free_attack_swap.exe" "%GAME%" || exit /b 1
"%BIN%\test_delayed_strike_line.exe" || exit /b 1
"%BIN%\test_delayed_strike_line_runtime.exe" "%GAME%" || exit /b 1
"%BIN%\test_pos_sync_runtime.exe" || exit /b 1
"%CAPSTONE_PY%" tools\verify_move_sync_sites.py "%GAME%" --self-test || (echo run_tests.bat: the move correction's site scan self-test failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_camera_sites.py "%GAME%" --self-test || (echo run_tests.bat: the camera's site scan self-test failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_equip_wait_sites.py "%GAME%" --self-test || (echo run_tests.bat: the End Turn equip wait's site scan self-test failed with "%CAPSTONE_PY%"& exit /b 1)
"%CAPSTONE_PY%" tools\verify_manifest.py --self-test || (echo run_tests.bat: the manifest audit's stolen-call self-test failed with "%CAPSTONE_PY%"& exit /b 1)
python tools\test_feature_list.py || (echo run_tests.bat: feature_list tests failed& exit /b 1)
"%BIN%\test_combat_hud.exe" || exit /b 1
"%BIN%\test_combat_car.exe" || exit /b 1
"%BIN%\test_ui_waiting.exe" || exit /b 1
"%BIN%\test_ui.exe" || exit /b 1
"%BIN%\test_revive_portrait.exe" || exit /b 1
"%BIN%\test_identity.exe" || exit /b 1
"%BIN%\test_identity_transport.exe" || exit /b 1
"%BIN%\test_identity_admission.exe" || exit /b 1
"%BIN%\test_identity_rejoin.exe" || exit /b 1
"%BIN%\test_identity_events.exe" || exit /b 1
"%BIN%\test_identity_creation.exe" || exit /b 1
"%BIN%\test_identity_creation_nav.exe" || exit /b 1
"%BIN%\test_identity_factionfail.exe" || exit /b 1
"%BIN%\test_net.exe" || exit /b 1
"%BIN%\test_net_echo.exe" || exit /b 1
"%BIN%\test_net_echo_runtime.exe" || exit /b 1
"%BIN%\test_net_runtime.exe" || exit /b 1
"%BIN%\test_exit.exe" || exit /b 1
"%BIN%\test_exit_runtime.exe" || exit /b 1
"%BIN%\test_exit_wait.exe" || exit /b 1
"%BIN%\test_harness.exe" || exit /b 1
"%BIN%\test_harness_input.exe" || exit /b 1
"%BIN%\test_own.exe" || exit /b 1
"%BIN%\test_script.exe" || exit /b 1
"%BIN%\test_script_staging.exe" || exit /b 1
"%BIN%\test_quest.exe" || exit /b 1
for %%s in (atomic overlap fallback gating dependency postorder postfail offsetfail cycle preexisting unsupported) do (
  "%BIN%\test_registry.exe" %%s || exit /b 1
)
"%CAPSTONE_PY%" tools\test_hookgen.py || (echo run_tests.bat: hookgen tests failed with "%CAPSTONE_PY%"& exit /b 1)
"%BIN%\test_verify.exe" "%GAME%" || exit /b 1
"%BIN%\test_verify.exe" "%GAME%" --turnflow-fails || exit /b 1
"%BIN%\test_verify.exe" --dependency-flags || exit /b 1
"%BIN%\test_save_dedupe.exe" || exit /b 1
"%BIN%\test_save_dedupe_runtime.exe" || exit /b 1
"%BIN%\test_loot_heal.exe" || exit /b 1
"%BIN%\test_loot_guard.exe" || exit /b 1
"%BIN%\test_worldmap_gate.exe" || exit /b 1
"%BIN%\test_angela_repeat.exe" || exit /b 1
"%BIN%\test_combat_join_fix.exe" || exit /b 1
"%BIN%\test_combat_ooc_ap_fix.exe" "%GAME%" || exit /b 1
"%BIN%\test_combat_end_pc_guard.exe" || exit /b 1
"%BIN%\test_combat_banner.exe" || exit /b 1
"%BIN%\test_combat_waiting_label.exe" || exit /b 1
"%BIN%\test_ui_profile.exe" || exit /b 1
"%BIN%\test_move_range_guard.exe" || exit /b 1
"%BIN%\test_car_path_guard.exe" "%GAME%" || exit /b 1
"%BIN%\test_car_path_push.exe" "%GAME%" || exit /b 1
"%BIN%\test_shot_timing.exe" "%GAME%" || exit /b 1
"%BIN%\test_deferred_crouch_guard.exe" "%GAME%" || exit /b 1
"%BIN%\test_door_log.exe" "%GAME%" || exit /b 1
"%BIN%\test_door_vision_scene.exe" || exit /b 1
"%BIN%\test_door_sync.exe" "%GAME%" || exit /b 1
"%BIN%\test_door_sync_net.exe" || exit /b 1
"%BIN%\test_door_sync_net.exe" --guest-collision || exit /b 1
"%BIN%\test_door_sync_net.exe" --tick-taken || exit /b 1
"%BIN%\test_door_sync_net.exe" --init-fails || exit /b 1
"%BIN%\test_mob_destroy_finish.exe" "%GAME%" || exit /b 1
"%BIN%\test_hazard_expire_fix.exe" "%GAME%" || exit /b 1
"%BIN%\test_ambush_end_fix.exe" "%GAME%" || exit /b 1
"%BIN%\test_local_queue_isolate.exe" "%GAME%" || exit /b 1
"%BIN%\test_packet_isolate.exe" "%GAME%" || exit /b 1
"%BIN%\test_netmsg_reader.exe" "%GAME%" || exit /b 1
"%BIN%\test_managed_exception.exe" || exit /b 1
"%BIN%\test_invoke_failure.exe" || exit /b 1
"%BIN%\test_drop_diagnostics.exe" "%GAME%" || exit /b 1
"%BIN%\test_mod_options.exe" || exit /b 1
"%BIN%\test_conv_travel.exe" || exit /b 1
"%BIN%\test_mod_options_runtime.exe" || exit /b 1
"%BIN%\test_mod_options_settings.exe" || exit /b 1
"%BIN%\test_mod_options_transport.exe" || exit /b 1
"%BIN%\test_mod_options_transport.exe" --refused || exit /b 1
"%BIN%\test_mod_options_ui.exe" || exit /b 1
"%BIN%\test_mod_options_campaign.exe" || exit /b 1
echo ALL REGRESSION TESTS PASSED
