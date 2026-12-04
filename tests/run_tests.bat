
@echo off
setlocal
cd /d "%~dp0.."

set "EXE=x64\Debug\Project1.exe"

if not exist "%EXE%" (
    echo ERROR: Project1.exe not found.
    echo Build the project in Visual Studio first.
    exit /b 2
)

if not exist output mkdir output

set /a PASS=0
set /a FAIL=0

echo Using: %EXE%
echo.

echo === Valid input tests ===

for %%F in (
    tests\comments.conf
    tests\numbers.conf
    tests\arrays.conf
    tests\dictionaries.conf
    tests\constants.conf
    tests\nested.conf
) do call :valid "%%F"

echo.
echo === Invalid input tests ===

for %%F in (
    tests\invalid_number.conf
    tests\invalid_reference.conf
    tests\invalid_trailing_comma.conf
    tests\invalid_duplicate_key.conf
    tests\invalid_duplicate_constant.conf
) do call :invalid "%%F"

echo.
echo === Examples ===

call :valid "examples\game_config.conf"
call :valid "examples\network_config.conf"
call :valid "examples\application_config.conf"

echo.
echo ==============================
echo Passed: %PASS%
echo Failed: %FAIL%
echo ==============================

if not "%FAIL%"=="0" exit /b 1
exit /b 0


:valid
"%EXE%" "output\test.xml" < "%~1" >nul 2>"output\error.txt"

if errorlevel 1 (
    echo [FAIL] %~1
    type "output\error.txt"
    set /a FAIL+=1
) else (
    if exist "output\test.xml" (
        echo [ OK ] %~1
        set /a PASS+=1
    ) else (
        echo [FAIL] %~1 - output file missing
        set /a FAIL+=1
    )
)
goto :eof


:invalid
"%EXE%" "output\test.xml" < "%~1" >nul 2>nul

if errorlevel 1 (
    echo [ OK ] %~1
    set /a PASS+=1
) else (
    echo [FAIL] %~1 - error expected
    set /a FAIL+=1
)
goto :eof
