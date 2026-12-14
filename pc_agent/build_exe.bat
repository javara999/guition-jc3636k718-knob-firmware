@echo off
rem Build desk_agent.exe with PyInstaller in a temporary venv (deleted afterwards).
rem   build_exe.bat          -> dist\desk_agent\desk_agent.exe   (folder; recommended)
rem   build_exe.bat onefile  -> dist\desk_agent.exe              (single file)
rem Versions are pinned so a later release cannot silently change the build.
setlocal
cd /d "%~dp0"
set BUILD=%TEMP%\desk_agent_build
if exist "%BUILD%" rmdir /s /q "%BUILD%"
set ONEFILE=
if /i "%~1"=="onefile" set ONEFILE=1
py -3.12 -m venv "%BUILD%\venv" || goto :fail
"%BUILD%\venv\Scripts\python" -m pip install -q pillow==13.0.0 hidapi==0.15.0 pywebview==6.2.1 pythonnet==3.2.1 pyinstaller==6.22.3 || goto :fail
rem The exe keeps the user's files next to itself (paths.py DATA_DIR) and pyinstaller wipes dist\desk_agent:
rem move them out first and back after (otherwise a rebuild loses config.json / usage_log.csv).
set KEEP=%BUILD%\keep
mkdir "%KEEP%"
for %%f in (dist\desk_agent\config.json dist\desk_agent\config.json.* dist\desk_agent\usage_log.csv dist\desk_agent\agent.log dist\desk_agent\state.json) do if exist "%%f" move /y "%%f" "%KEEP%\" >nul
"%BUILD%\venv\Scripts\pyinstaller" --noconfirm --distpath dist --workpath "%BUILD%\work" desk_agent.spec || goto :restore_fail
call :restore
rmdir /s /q "%BUILD%"
if defined ONEFILE (echo done: %~dp0dist\desk_agent.exe) else (echo done: %~dp0dist\desk_agent\desk_agent.exe)
exit /b 0
:restore
if not exist dist\desk_agent mkdir dist\desk_agent
for %%f in ("%KEEP%\*") do move /y "%%f" dist\desk_agent\ >nul
exit /b 0
:restore_fail
call :restore
:fail
echo build failed
exit /b 1
