@echo off
setlocal

set "BISON_CMD=bison"
where bison >nul 2>nul || set "BISON_CMD=win_bison"
set "FLEX_CMD=flex"
where flex >nul 2>nul || set "FLEX_CMD=win_flex"

where "%BISON_CMD%" >nul 2>nul
if errorlevel 1 (
    echo Error: Bison or win_bison was not found in PATH.
    exit /b 1
)
where "%FLEX_CMD%" >nul 2>nul
if errorlevel 1 (
    echo Error: Flex or win_flex was not found in PATH.
    exit /b 1
)
where gcc >nul 2>nul
if errorlevel 1 (
    echo Error: gcc was not found in PATH.
    exit /b 1
)

"%BISON_CMD%" -d -o src\parser.tab.c src\parser.y
if errorlevel 1 exit /b 1
"%FLEX_CMD%" -o src\lex.yy.c src\lexer.l
if errorlevel 1 exit /b 1
gcc -Wall -Wextra -std=gnu11 -o compiler.exe src\parser.tab.c src\lex.yy.c src\compiler.c src\types.c src\semantics.c src\control.c src\classes.c
if errorlevel 1 exit /b 1

echo Build successful: compiler.exe
exit /b 0
