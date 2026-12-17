@echo off
rem test_scheduler.bat - Windows twin of test_scheduler.sh: no heap in the
rem loop, budget overruns and frame overruns detected, no false alarm.
rem Usage (from refs\sim\cse):  tests\test_scheduler.bat [exe]
setlocal
set "EXE=%~1"
if "%EXE%"=="" set "EXE=build\cse.exe"
set "OUT=%TEMP%\cse_sched_%RANDOM%.txt"

"%EXE%" --speed 0 --stop 10 --overrun-log "" --watch stMeas.valid --no-priority --burn 1500 > "%OUT%" 2>&1
findstr /c:"heap allocations in loop: 0" "%OUT%" >nul || (set "WHY=heap allocations in the loop" & goto :fail)
findstr /c:"task burn" "%OUT%" | findstr /c:" 0 budget overruns" >nul && (set "WHY=budget overrun not detected" & goto :fail)

"%EXE%" --speed 0 --stop 10 --overrun-log "" --watch stMeas.valid --no-priority --burn 100 > "%OUT%" 2>&1
findstr /c:"task burn" "%OUT%" | findstr /c:" 0 budget overruns" >nul || (set "WHY=budget overrun reported for a task within budget" & goto :fail)

"%EXE%" --speed 1 --stop 2 --overrun-log "" --watch stMeas.valid --burn 60000 > "%OUT%" 2>&1
findstr /b /c:"  0 overruns" "%OUT%" >nul && (set "WHY=frame overrun not detected" & goto :fail)

echo PASS: 0 heap allocations in loop; budget and frame overruns detected; no false alarm.
del "%OUT%"
exit /b 0

:fail
echo FAIL: %WHY%
type "%OUT%"
del "%OUT%"
exit /b 1
