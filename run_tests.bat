@echo off
setlocal EnableDelayedExpansion

set "PROJECT_DIR=%~dp0"
pushd "%PROJECT_DIR%" || exit /b 1

call "%PROJECT_DIR%build.bat"
if errorlevel 1 goto :build_failed

gcc -Wall -Wextra -std=c11 -Isrc -o infrastructure_test.exe tests\phase2\infrastructure.c src\compiler.c
if errorlevel 1 goto :build_failed
.\infrastructure_test.exe
if errorlevel 1 goto :tests_failed
gcc -Wall -Wextra -std=gnu11 -Isrc -o types_test.exe tests\phase2\types.c src\types.c src\compiler.c
if errorlevel 1 goto :build_failed
.\types_test.exe 2>nul
if errorlevel 1 goto :tests_failed
gcc -Wall -Wextra -std=gnu11 -Isrc -o classes_test.exe tests\phase2\classes.c src\classes.c src\control.c src\semantics.c src\types.c src\compiler.c
if errorlevel 1 goto :build_failed
.\classes_test.exe 2>nul
if errorlevel 1 goto :tests_failed
set "report=%TEMP%\compiler-test-%RANDOM%.txt"
.\compiler.exe tests\phase2\recovery.txt >"%report%" 2>&1
if not "!errorlevel!"=="1" goto :tests_failed
for %%P in ("line 1: syntax error" "line 3: syntax error" "line 4: syntax error" "Syntax errors: 3") do (
    findstr /L /C:%%P "%report%" >nul || goto :tests_failed
)
del "%report%"

set /a passed=0
set /a failed=0

rem Phase I fixtures check syntax only: they are not written to be free
rem of semantic errors (e.g. names that later sections will resolve).
for %%F in (tests\valid\*.txt) do (
    "%PROJECT_DIR%compiler.exe" < "%%F" >"%report%" 2>nul
    findstr /L /C:"Syntax errors: 0" "%report%" >nul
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
    if "!errorlevel!"=="1" (
        echo PASS ^(invalid^): %%F
        set /a passed+=1
    ) else (
        echo FAIL ^(invalid^): %%F
        set /a failed+=1
    )
)

rem Phase II golden tests: diagnostics, quadruples and symbol table
rem must match NAME.expected exactly (fc ignores CRLF vs LF).
for %%F in (tests\phase2\golden\*.txt) do (
    set "want=0"
    findstr /R /B /C:"Syntax errors: [1-9]" /C:"Semantic errors: [1-9]" "%%~dpnF.expected" >nul && set "want=1"
    "%PROJECT_DIR%compiler.exe" "%%F" >"%report%" 2>&1
    set "actual=!errorlevel!"
    fc "%report%" "%%~dpnF.expected" >nul
    if not "!actual!"=="!want!" (
        echo FAIL ^(golden^): %%F ^(expected exit !want!, got !actual!^)
        set /a failed+=1
    ) else if errorlevel 1 (
        echo FAIL ^(golden^): %%F
        set /a failed+=1
    ) else (
        echo PASS ^(golden^): %%F
        set /a passed+=1
    )
)
del "%report%" 2>nul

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
