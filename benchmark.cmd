@echo off
setlocal DisableDelayedExpansion
python -B -X utf8 "%~dp0benchmarks\run.py" %*
exit /b %errorlevel%
