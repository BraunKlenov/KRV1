
@echo off
setlocal
cd /d "%~dp0"

call tests\run_tests.bat
exit /b %errorlevel%
