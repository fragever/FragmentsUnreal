@echo off
setlocal
rem Use only the packaged runtime and ignore host Node preload/module settings.
set "NODE_OPTIONS="
set "NODE_PATH="
"%~dp0node.exe" "%~dp0app\launch.mjs" %*
exit /b %ERRORLEVEL%
