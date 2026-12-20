@echo off
cd /d "%~dp0"

gcc -O2 -shared -s -fvisibility=hidden -fno-ident ^
    -ffunction-sections -Wl,--gc-sections -Wl,--strip-all ^
    mapper.c -o CRMapper.dll
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%

python embed.py "CRMapper.dll" "payload.h"
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%

gcc -O2 -s -municode -fno-ident -ffunction-sections -Wl,--gc-sections -Wl,--strip-all ^
    main.c -lbcrypt -o CRMapper.exe
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%

echo Done: CRMapper.exe
