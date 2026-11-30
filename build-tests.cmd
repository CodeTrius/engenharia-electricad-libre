@echo off
setlocal

set "PROJECT_ROOT=%~dp0"
set "WORKSPACE=%PROJECT_ROOT%.."
set "QT_ROOT=%WORKSPACE%\.tools\Qt\5.15.2\msvc2019_64"
set "LIBRECAD_SOURCE=%WORKSPACE%\.deps\librecad-v2.2.1.5"

call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=amd64 || exit /b 1

pushd "%PROJECT_ROOT%tests"
"%QT_ROOT%\bin\qmake.exe" tests.pro "LIBRECAD_SOURCE=%LIBRECAD_SOURCE:\=/%" || exit /b 1
nmake || exit /b 1
set "PATH=%QT_ROOT%\bin;%PATH%"
"%PROJECT_ROOT%build\tests\electricad_tests.exe"
set "RESULT=%ERRORLEVEL%"
popd

exit /b %RESULT%
