#!/bin/sh
# needs gcc-mingw-w64-i686.  Output: GT3AdaptiveAI.dll (NEVER install as ksuser.dll: that is the PP module)
i686-w64-mingw32-gcc -std=gnu99 -O2 -Wall -Wno-misleading-indentation -msse2 -mfpmath=sse -mstackrealign -shared -static-libgcc \
  -o GT3AdaptiveAI.dll src/ksuser_proxy.c src/hooks.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c \
  src/ksuser.def -Wl,--enable-stdcall-fixup -Wl,--kill-at -s
# offline tests:
#   gcc -std=gnu99 -O2 test/sim.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c -lm -o sim && ./sim
#   gcc -std=gnu99 -O2 test/character_test.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c -lm -o ct && ./ct
#   gcc -std=gnu99 -O2 -include stdarg.h test/new_features_test.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c -lm -o nf && ./nf
#   gcc -std=gnu99 -O2 test/reward_test.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c -lm -o rw && ./rw
#   gcc -std=gnu99 -O2 test/lock_test.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c -lm -o lk && ./lk   (LEAD=1: you lead, NODIR=1: no attacks)
#   gcc -std=gnu99 -O2 test/tyres_test.c src/core.c src/character.c src/director.c src/dive.c src/mirror.c src/track.c src/reward.c src/lock.c src/tyres.c -lm -o ty && ./ty   (VERBOSE=1 per lap)
#   gcc -m32 -std=gnu99 -O2 test/courses_check.c src/track.c -lm -o cc && ./cc 1.85 1.2 0.2 <bin>/data_US/courses/US/*
#   gcc -std=gnu99 -O2 test/hunt_test.c src/*.c(minus hooks/proxy) -lm -o hunt && ./hunt      (hunt, anti-gloat, trend)
#   courses_check also reshapes the drawn course and builds the kerb paint (OBJ=seattle writes /tmp/paint.obj)
