@echo off
rem Build DAQ Viewer. Can gcc, windres, mingw32-make (MinGW-w64) trong PATH.
rem Vi du: set PATH=C:\Strawberry\c\bin;%PATH%
cd /d "%~dp0"
mingw32-make %*
