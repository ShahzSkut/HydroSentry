@echo off
rem Opens the HydroSentry dashboard. Works with no internet.
rem Close the Arduino Serial Monitor first: only one program can use the USB port.

cd /d "%~dp0build\web"
if not exist index.html (
  echo The dashboard has not been built yet. Run build_dashboard.bat first.
  pause
  exit /b 1
)

rem Chrome only allows USB (Web Serial) on localhost or https, so serve it locally.
start "HydroSentry server" /min python -m http.server 8080 --bind 127.0.0.1
timeout /t 2 /nobreak >nul

rem --app opens a clean window with no address bar. Press F11 for full screen.
start "" chrome --app=http://localhost:8080 --start-maximized
