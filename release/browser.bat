@echo off
rem Starts TALOS without its own window, and opens its page in the browser. Closing this window stops TALOS.
title TALOS
set ELECTRON_RUN_AS_NODE=1
"%~dp0..\app\TALOS.exe" "%~dp0..\app\resources\app\start.js" %*
if errorlevel 1 pause
