@echo off
setlocal EnableDelayedExpansion

set "PROJECT_DIR=%~dp0"
pushd "%PROJECT_DIR%" || exit /b 1

call "%PROJECT_DIR%build.bat"
if errorlevel 1 goto :build_failed

set /a passed=0
set /a failed=0

for %%F in (tests\valid\*.txt) do (
    "%PROJECT_DIR%compiler.exe" < "%%F" >nul 2>&1
    if errorlevel 1 (
        echo FAIL ^(valid^): %%F
        set /a failed+=1
    ) else (
        echo PASS ^(valid^): %%F
        set /a passed+=1
    )
)

for %%F in (tests\invalid\*.txt) do (
    "%PROJECT_DIR%compiler.exe" < "%%F" >nul 2>&1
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
if not "!failed!"=="0" goto :tests_failed
popd
exit /b 0

:build_failed
popd
exit /b 1

:tests_failed
popd
exit /b 1
