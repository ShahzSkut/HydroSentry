@echo off
rem Rebuilds the dashboard after a code change. Needs internet the first time only.
cd /d "%~dp0"
call "%USERPROFILE%\flutter\bin\flutter" build web --release --no-web-resources-cdn
pause
