@echo off
REM ESP-IDF idf.py launcher template (works from cmd.exe, PowerShell, Git Bash).
REM
REM INSTALL: copy this file to <IDF_ROOT>\bin\idf.py.cmd (default D:\esp\bin\)
REM          and keep that dir on PATH via activate-esp-idf.ps1.
REM REASON:  idf-exe ships an idf.py.exe (v1.0.3) that otherwise shadows the
REM          real idf.py. Putting this .cmd first on PATH wins resolution.
setlocal
if "%IDF_ROOT%"=="" set "IDF_ROOT=D:\esp"
set "IDF_PATH=%IDF_ROOT%\esp-idf"
set "IDF_TOOLS_PATH=%IDF_ROOT%\tools"
set "IDF_PYTHON_ENV_PATH=%IDF_TOOLS_PATH%\python_env\idf5.5_py3.13_env"
"%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" "%IDF_PATH%\tools\idf.py" %*
exit /b %ERRORLEVEL%
