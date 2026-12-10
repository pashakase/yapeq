CFLAGS = -Wall -Wextra -Werror -Wno-unused-parameter -std=c11 -O2
LIBS = -framework CoreAudio -framework CoreFoundation -framework AudioUnit
CONTENTS = build/WaveEQ.driver/Contents

.PHONY: all studio

all: $(CONTENTS)/MacOS/WaveEQ build/studio

$(CONTENTS)/MacOS/WaveEQ: src/driver.c src/common.h src/Info.plist Makefile
	mkdir -p $(CONTENTS)/MacOS
	plutil -lint src/Info.plist
	cp src/Info.plist $(CONTENTS)
	clang $(CFLAGS) -bundle src/driver.c $(LIBS) -o $@
	codesign --force -s - build/WaveEQ.driver
	codesign --verify build/WaveEQ.driver

build/monitor.o: src/monitor.c src/monitor.h src/audio.h src/volume.h src/eq.h src/common.h
	mkdir -p build
	clang $(CFLAGS) -c src/monitor.c -o $@

studio: build/studio

build/studio: src/Studio.swift build/monitor.o Makefile
	swiftc -parse-as-library -module-cache-path build/module-cache -O \
	    -import-objc-header src/monitor.h src/Studio.swift build/monitor.o $(LIBS) -o $@
