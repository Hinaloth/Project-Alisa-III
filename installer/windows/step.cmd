@echo off
rem One step of compiling the game, run by the installer in the folder that
rem holds game\, zig\ and sdl\. Writes its output to log-NAME.txt, and its
rem exit code to done-NAME.txt when it has finished.
rem   step.cmd warm | jobN (jobN.txt lists source files) | link
setlocal
set ZIG_GLOBAL_CACHE_DIR=%CD%\cache
set ZIG_LOCAL_CACHE_DIR=%CD%\cache
set T=-target x86_64-windows-gnu
set F=%T% -std=c11 -O2 -DNDEBUG -fno-sanitize=undefined -include game/alisa3_config.h -Igame/runtime -Igame/src -Igame/src/game -Igame/src/data -Isdl/include
set E=0
call :%1 %1 > log-%1.txt 2>&1
rem Redirection first: "echo 0> file" would mean something else.
>done-%1.tmp echo %E%
ren done-%1.tmp done-%1.txt
exit /b %E%

:warm
rem The first link also builds the C library: the slow part. The same options
rem as the final link, or that one would build it all again.
echo int main(void) { return 0; }> obj\warm.c
zig\zig.exe cc %T% -O2 -s -Wl,--subsystem,windows obj/warm.c -o obj/warm.exe
call :check
goto :eof

:job1
:job2
:job3
:job4
for /f "tokens=1,2" %%a in (%1.txt) do call :compile %%a %%b
goto :eof

:link
zig\zig.exe cc %T% -std=c23 -O2 -include game/alisa3_config.h -c game/src/rom_image.c -o obj/rom_image.o
call :check
if %E%==1 goto :eof
zig\zig.exe cc %T% -O2 -s -Wl,--subsystem,windows @objects.txt obj/rom_image.o game/installer/windows/alisa3.res sdl/libSDL3.dll.a -o out/alisa3.exe
call :check
goto :eof

:compile
zig\zig.exe cc %F% -c %1 -o obj/%2.o
:check
if not %ERRORLEVEL%==0 set E=1
goto :eof
