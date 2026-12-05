@echo off
rem make.bat - lets you type "make", "make run", "make clean" on Windows like on Linux.
rem Puts MinGW 8.1 on PATH for this call only (setlocal), then runs mingw32-make.exe.
rem Override the location with:  set MINGW_BIN=D:\other\mingw\bin
setlocal
if not defined MINGW_BIN set "MINGW_BIN=C:\mingw81\bin"
if not exist "%MINGW_BIN%\mingw32-make.exe" (
  echo make.bat: mingw32-make.exe not found in "%MINGW_BIN%". Set MINGW_BIN. 1>&2
  exit /b 1
)
set "PATH=%MINGW_BIN%;%PATH%"
"%MINGW_BIN%\mingw32-make.exe" %*
exit /b %ERRORLEVEL%
 