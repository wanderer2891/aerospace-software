@echo off
rem test_determinism.bat - Windows twin of test_determinism.sh: runs the sim
rem twice with the same seed and checks that the state hashes match at every
rem checkpoint, then once with seed 1 and checks that they differ.
rem Usage (from refs\sim\cse):  tests\test_determinism.bat [exe] [stop_s]
setlocal
set "EXE=%~1"
if "%EXE%"=="" set "EXE=build\cse.exe"
set "STOP=%~2"
if "%STOP%"=="" set "STOP=600"
set "OUT=%TEMP%\cse_det_%RANDOM%"
mkdir "%OUT%"
call :run 0 a || goto :fail_run
call :run 0 b || goto :fail_run
call :run 1 c || goto :fail_run
fc /b "%OUT%\a.csv" "%OUT%\b.csv" >nul
if errorlevel 1 (
  echo FAIL: two runs with seed 0 differ.
  fc "%OUT%\a.csv" "%OUT%\b.csv" | more +1
  exit /b 1
)
fc /b "%OUT%\a.csv" "%OUT%\c.csv" >nul
if not errorlevel 1 (
  echo FAIL: seed 0 and seed 1 give the same hashes.
  exit /b 1
)
for /f %%n in ('findstr /r /c:"^[0-9]" "%OUT%\a.csv" ^| find /c /v ""') do set N=%%n
echo PASS: %N% state hashes identical across two runs (seed 0); seed 1 differs.
rmdir /s /q "%OUT%"
exit /b 0

:run
"%EXE%" --speed 0 --stop %STOP% --overrun-log "" --no-priority --hash-every 20 --seed %1 --hash-log "%OUT%\%2.csv" --watch stMeas.valid > "%OUT%\%2.txt"
exit /b %ERRORLEVEL%

:fail_run
echo FAIL: the sim exited with an error.
exit /b 1
