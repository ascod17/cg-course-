@echo off
rem Бір басумен: WSL ішінде құрастырып, іске қосады
cd /d "%~dp0"
wsl bash -lc "[ -f /usr/include/stb/stb_image.h ] || sudo apt install -y libstb-dev; cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j && cd build && ./stand"
if errorlevel 1 pause
