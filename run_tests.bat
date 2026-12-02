@echo off
setlocal EnableDelayedExpansion

call build.bat
if errorlevel 1 exit /b 1

set /a passed=0
set /a failed=0

for %%F in (tests\valid\*.txt) do (
    compiler.exe < "%%F" >nul 2>&1
    if errorlevel 1 (
        echo FAIL ^(valid^): %%F
        set /a failed+=1
    ) else (
        echo PASS ^(valid^): %%F
        set /a passed+=1
    )
)

for %%F in (tests\invalid\*.txt) do (
    compiler.exe < "%%F" >nul 2>&1
    if errorlevel 1 (
        echo PASS ^(invalid^): %%F
        set /a passed+=1
    ) else (
        echo FAIL ^(invalid^): %%F
        set /a failed+=1
    )
)

echo.
echo Passed: !passed!  Failed: !failed!
if not "!failed!"=="0" exit /b 1
exit /b 0
