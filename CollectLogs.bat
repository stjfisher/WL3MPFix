@echo off
rem Collects Wasteland 3 + WL3MPFix logs into a zip on your Desktop for bug reports.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0CollectLogs.ps1"
pause
