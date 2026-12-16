# Cross-build on Linux, or build locally in an MSYS2 UCRT64 shell with CROSS=.
CROSS ?= x86_64-w64-mingw32-
WINCXX ?= $(CROSS)g++
WINCC ?= $(CROSS)gcc
WINDRES ?= $(CROSS)windres
HOSTCXX ?= g++
CXXFLAGS := -std=c++17 -Os -Wall -Wextra -Werror -ffunction-sections -fdata-sections -fno-rtti -fno-ident -finput-charset=UTF-8
LDFLAGS := -static -s -Wl,--gc-sections,--no-insert-timestamp,--dynamicbase,--nxcompat,--high-entropy-va
LIBS := -lshell32 -luser32 -lgdi32 -lole32 -lcomctl32 -lshcore -ladvapi32 -lhid -lcfgmgr32 -lsetupapi -lbthprops -lbluetoothapis -lws2_32 -liphlpapi -lbcrypt -lcrypt32 -lwinmm
HEADERS := $(wildcard src/*.hpp) res/ids.h
COMMON := out/resource.o out/panel.o out/config.o out/bluetooth.o out/hid.o out/mobile.o out/transport.o out/audio.o

.PHONY: all test windows-test clean icon
all: out/WirelessTray.exe
out:
	mkdir -p out
out/%.o: src/%.cpp $(HEADERS) Makefile | out
	$(WINCXX) $(CXXFLAGS) -c $< -o $@
out/resource.o: res/app.rc res/app.manifest res/ids.h res/app.ico Makefile | out
	cd res && $(WINDRES) --preprocessor=$(WINCC) --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED -c 65001 app.rc -O coff -o ../$@
out/WirelessTray.exe: out/main.o $(COMMON)
	$(WINCXX) $(LDFLAGS) -mwindows -municode -o $@ $^ $(LIBS)
out/core-tests.exe: tests/core_tests.cpp src/core.hpp src/art.hpp src/mobile.hpp | out
	$(HOSTCXX) -std=c++17 -O2 -Wall -Wextra -Werror -finput-charset=UTF-8 $< -o $@
test: out/core-tests.exe
	./out/core-tests.exe
out/windows-smoke.exe: tests/windows_smoke.cpp src/main.cpp $(HEADERS) $(COMMON)
	$(WINCXX) $(CXXFLAGS) $(LDFLAGS) -mconsole -o $@ $< $(COMMON) $(LIBS)
out/crypto-tests.exe: tests/transport_tests.cpp out/transport.o out/audio.o $(HEADERS)
	$(WINCXX) $(CXXFLAGS) $(LDFLAGS) -mconsole -o $@ $< out/transport.o out/audio.o -lbcrypt -lws2_32
windows-test: out/windows-smoke.exe out/crypto-tests.exe
	./out/crypto-tests.exe
	./out/windows-smoke.exe
icon: | out
	$(HOSTCXX) -std=c++17 tools/icon.cpp -o out/icon.exe
	./out/icon.exe res/app.ico
clean:
	rm -rf out
