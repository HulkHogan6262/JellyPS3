# JellyPS3
#   make            PS3 executable          build/ps3/JellyPS3.self
#   make pkg        installable package     build/JellyPS3-vX.Y.Z.pkg (+ .sha256)
#   make desktop    Linux development build build/desktop/jellyps3
#   make test       unit tests on this machine, with ASan and UBSan
#   make test-ps3   the same tests as a PS3 program, run in RPCS3 (big-endian)
#   make test-net   HTTP and TLS client against a local server, on this machine
#   make test-net-ps3  the same as a PS3 program, run in RPCS3
#   make test-online(-ps3)  the same client against public servers
#   make test-api(-ps3)  sign-in against a real Jellyfin server started in a container
#   make test-tls-ps3  mbedTLS self-tests as a PS3 program, run in RPCS3
#   make run-rpcs3  installs the package content in a private RPCS3 and starts it
VERSION  := 0.9.8
TITLE    := JellyPS3
TITLE_ID := JFPS30001
CONTENT_ID := UP0001-$(TITLE_ID)_00-0000000000000000
# PARAM.SFO wants XX.YY: 0.3.0 -> 00.30
SFO_VERSION := $(shell echo $(VERSION) | awk -F. '{printf "%02d.%d%d", $$1, $$2, $$3}')
ifneq ($(words $(subst ., ,$(VERSION)))$(shell echo $(SFO_VERSION) | wc -c),36)
$(error VERSION $(VERSION) does not fit XX.YY: minor and patch go up to 9)
endif

PS3DEV  ?= /usr/local/ps3dev
PSL1GHT ?= $(PS3DEV)
export PS3DEV PSL1GHT
export PATH := $(PS3DEV)/bin:$(PS3DEV)/ppu/bin:$(PS3DEV)/spu/bin:$(PATH)

B := build
COMMON_SRC := $(wildcard src/core/*.cpp src/config/*.cpp src/input/*.cpp src/renderer/*.cpp src/ui/*.cpp src/utils/*.cpp \
  src/network/*.cpp src/tls/*.cpp src/jellyfin/*.cpp src/player/*.cpp src/cache/*.cpp)
CJSON := third_party/cjson/cJSON
# Far below cJSON's default: the network thread has a 256 KB stack.
C_FLAGS := -std=gnu99 -O2 -Wall -DCJSON_NESTING_LIMIT=64
PS3_SRC := $(COMMON_SRC) $(wildcard src/platform/ps3/*.cpp)
DESKTOP_SRC := $(COMMON_SRC) $(wildcard src/platform/desktop/*.cpp)
TEST_SRC := $(wildcard tests/*.cpp)

WARN := -Wall -Wextra
DEFS := -DJELLYPS3_VERSION='"$(VERSION)"' -DJELLYPS3_TITLE_ID='"$(TITLE_ID)"'
CXXSTD := -std=gnu++14 -fno-exceptions -fno-rtti
INCLUDES := -Isrc -isystem third_party/stb -isystem third_party/cjson
# mbedTLS and curl, built by scripts/build-deps.sh with the same options for both targets.
NET_DEFS := -DCURL_STATICLIB -isystem third_party/mbedtls \
  -DMBEDTLS_USER_CONFIG_FILE='"tls_user_config.h"' -DTF_PSA_CRYPTO_USER_CONFIG_FILE='"crypto_user_config.h"'
NET_LIBS := -lcurl -lmbedtls
AUDIO_LIBS := -lavcodec -lswresample -lavutil

.PHONY: all ps3 pkg desktop test test-ps3 test-net test-net-ps3 test-online test-online-ps3 test-api test-api-ps3 test-tls-ps3 test-all deps-ps3 deps-host run-rpcs3 assets clean
.SECONDARY:
.DELETE_ON_ERROR:
all: ps3

# ---- PS3 --------------------------------------------------------------------
PS3_CXXFLAGS := $(CXXSTD) -O2 -mcpu=cell -mhard-float -fmodulo-sched -ffunction-sections \
  -fdata-sections $(WARN) $(DEFS) $(INCLUDES) -I$(B)/ps3/gen -isystem $(PSL1GHT)/ppu/include \
  -D_GLIBCXX11_USE_C99_STDIO $(NET_DEFS) -isystem $(B)/deps/ps3/include -isystem $(B)/deps/ffmpeg-ps3/include
PS3_LIBS := -L$(B)/deps/ps3/lib $(NET_LIBS) -L$(B)/deps/ffmpeg-ps3/lib $(AUDIO_LIBS) -L$(PSL1GHT)/ppu/lib -lnet -lnetctl -laudio -lvdec -lrsx -lgcm_sys -lio -lsysutil -lsysmodule -lsysfs -lrt -llv2 -lm
PS3_LDFLAGS := -mhard-float -Wl,--gc-sections
FONT_OBJ := $(B)/ps3/gen/NotoSans_Regular_ttf.o $(B)/ps3/gen/NotoSans_SemiBold_ttf.o
SHADER_OBJ := $(B)/ps3/gen/ui_vpo.o $(B)/ps3/gen/ui_fpo.o $(B)/ps3/gen/video_fpo.o $(B)/ps3/gen/image_fpo.o
GEN_OBJ := $(FONT_OBJ) $(SHADER_OBJ)
PS3_PLATFORM_OBJ := $(B)/ps3/src/platform/ps3/platform_ps3.o $(B)/ps3/src/platform/ps3/video_decoder.o \
  $(B)/ps3/src/platform/ps3/audio_output.o
PS3_OBJ := $(PS3_SRC:%.cpp=$(B)/ps3/%.o) $(B)/ps3/$(CJSON).o
$(B)/ps3/$(CJSON).o: $(CJSON).c Makefile
	@mkdir -p $(@D)
	ppu-gcc $(C_FLAGS) -mcpu=cell -mhard-float -ffunction-sections -fdata-sections -c $< -o $@

ps3: $(B)/ps3/JellyPS3.self

deps-ps3 deps-host: deps-%:
	@scripts/build-deps.sh $*
	@scripts/build-ffmpeg.sh $*
$(B)/ps3/%.o: %.cpp Makefile | $(GEN_OBJ) deps-ps3
	@mkdir -p $(@D)
	ppu-g++ $(PS3_CXXFLAGS) -MMD -MP -c $< -o $@

# Embeds a file as `extern const u8 name[]`, 64-byte aligned.
define embed
	@mkdir -p $(B)/ps3/gen
	cp $< $(@:.o=)
	cd $(@D) && bin2s -a 64 $(notdir $(@:.o=)) | ppu-as -o $(@F)
	printf '#pragma once\n#include <ppu-types.h>\nextern "C" const u8 $(notdir $(@:.o=))[];\n' > $(@:.o=.h)
endef
$(B)/ps3/gen/NotoSans_%_ttf.o: assets/fonts/NotoSans-%.ttf
	$(embed)
$(B)/ps3/gen/%_vpo.o: $(B)/ps3/shaders/%.vpo
	$(embed)
$(B)/ps3/gen/%_fpo.o: $(B)/ps3/shaders/%.fpo
	$(embed)
$(B)/ps3/shaders/%.vpo: shaders/%.vcg
	@mkdir -p $(@D)
	rsx-cgc -quiet -profile rsx_vp -bin -o $@ $<
$(B)/ps3/shaders/%.fpo: shaders/%.fcg
	@mkdir -p $(@D)
	rsx-cgc -quiet -profile rsx_fp -bin -o $@ $<

$(B)/ps3/JellyPS3.elf: $(PS3_OBJ) $(GEN_OBJ)
	ppu-g++ $(PS3_LDFLAGS) -Wl,-Map,$(@:.elf=.map) $^ $(PS3_LIBS) -o $@
# Stripped, with its import stubs fixed: the input of every signing tool.
$(B)/ps3/%.sprx.elf: $(B)/ps3/%.elf
	ppu-strip $< -o $@
	sprxlinker $@
$(B)/ps3/%.self: $(B)/ps3/%.sprx.elf
	fself $< $@

# ---- Package ----------------------------------------------------------------
PKG := $(B)/$(TITLE)-v$(VERSION).pkg
PKG_ROOT := $(B)/pkg
pkg: $(PKG)

$(PKG): $(B)/ps3/JellyPS3.sprx.elf assets/sfo.xml.in assets/images/ICON0.PNG assets/images/PIC1.PNG assets/certificates/cacert.pem LICENSE THIRD_PARTY.md $(wildcard licenses/*) $(wildcard assets/video/*.ts)
	rm -rf $(PKG_ROOT) && mkdir -p $(PKG_ROOT)/USRDIR
	make_self_npdrm $< $(PKG_ROOT)/USRDIR/EBOOT.BIN $(CONTENT_ID) > /dev/null
	sed 's/@VERSION@/$(SFO_VERSION)/' assets/sfo.xml.in > $(B)/sfo.xml
	sfo --title "$(TITLE)" --appid "$(TITLE_ID)" -f $(B)/sfo.xml $(PKG_ROOT)/PARAM.SFO
	cp assets/images/ICON0.PNG assets/images/PIC1.PNG $(PKG_ROOT)/
	cp LICENSE $(PKG_ROOT)/USRDIR/LICENSE.txt
	cp -r licenses $(PKG_ROOT)/USRDIR/licenses
	cp THIRD_PARTY.md $(PKG_ROOT)/USRDIR/THIRD_PARTY.md
	cp assets/certificates/cacert.pem $(PKG_ROOT)/USRDIR/cacert.pem
	cp assets/video/*.ts $(PKG_ROOT)/USRDIR/
	pkg --contentid $(CONTENT_ID) $(PKG_ROOT)/ $@ > /dev/null
	package_finalize $@
	cd $(@D) && sha256sum $(@F) > $(@F).sha256
	@ls -l $@

RPCS3_USRDIR := $(B)/rpcs3$(if $(RPCS3_INSTANCE),-$(RPCS3_INSTANCE))/config/rpcs3/dev_hdd0/game/$(TITLE_ID)/USRDIR
# RPCS3 gets the fake-signed EBOOT in the same place as on a console.
run-rpcs3: $(PKG) $(B)/ps3/JellyPS3.self
	scripts/install-rpcs3.sh $(TITLE_ID)
	scripts/run-rpcs3.sh -i $(RPCS3_USRDIR)/EBOOT.BIN

# ---- Desktop ----------------------------------------------------------------
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null && echo -DHAVE_SDL)
SDL_LIBS := $(shell pkg-config --libs sdl2 2>/dev/null)
HOST_CXXFLAGS := $(CXXSTD) -O2 -g $(WARN) $(DEFS) $(INCLUDES) -pthread \
  $(NET_DEFS) -isystem $(B)/deps/host/include -isystem $(B)/deps/ffmpeg-host/include
HOST_LIBS := -L$(B)/deps/host/lib $(NET_LIBS) -L$(B)/deps/ffmpeg-host/lib $(AUDIO_LIBS) -pthread
desktop: $(B)/desktop/jellyps3
$(B)/desktop/jellyps3: $(DESKTOP_SRC:%.cpp=$(B)/desktop/%.o) $(B)/test/$(CJSON).o
	$(CXX) $^ $(SDL_LIBS) $(HOST_LIBS) -o $@
$(B)/desktop/%.o: %.cpp Makefile | deps-host
	@mkdir -p $(@D)
	$(CXX) $(HOST_CXXFLAGS) $(SDL_CFLAGS) -MMD -MP -c $< -o $@

# ---- Tests ------------------------------------------------------------------
ifneq ($(filter test test-net test-online test-api $(B)/test/%,$(MAKECMDGOALS)),)
# Whichever compiler has the sanitizer runtimes; without them the tests still
# run, but say so.
SAN_FLAGS := -fsanitize=address,undefined -fno-sanitize-recover=all
can_sanitize = $(shell echo 'int main(){}' | $(1) $(SAN_FLAGS) -x c++ - -o /dev/null 2>/dev/null && echo $(1))
TEST_CXX := $(firstword $(call can_sanitize,g++) $(call can_sanitize,clang++))
ifeq ($(TEST_CXX),)
TEST_CXX := $(CXX)
SAN :=
else
SAN := $(SAN_FLAGS)
endif
endif
HOST_TEST_SRC := $(COMMON_SRC) $(TEST_SRC) src/platform/desktop/platform_desktop.cpp
test: $(B)/test/run-tests
	@echo "compiler: $(TEST_CXX), sanitizers: $(if $(SAN),on,NOT AVAILABLE)"
	rm -rf $(B)/test/data
	JELLYPS3_DATA=$(B)/test/data $(B)/test/run-tests
$(B)/test/run-tests: $(HOST_TEST_SRC:%.cpp=$(B)/test/%.o) $(B)/test/$(CJSON).o
	$(TEST_CXX) $(SAN) $^ $(HOST_LIBS) -o $@
NET_TEST_SRC := $(COMMON_SRC) tests/main.cpp $(wildcard tests/net/*.cpp)
# The script starts the servers, then the program.
test-net: $(B)/test/run-net-tests
	tests/net/run.py $(B)/test/net-data -- env JELLYPS3_DATA=$(B)/test/net-data $<
$(B)/test/run-net-tests: $(NET_TEST_SRC:%.cpp=$(B)/test/%.o) $(B)/test/src/platform/desktop/platform_desktop.o $(B)/test/$(CJSON).o
	$(TEST_CXX) $(SAN) $^ $(HOST_LIBS) -o $@
$(B)/test/$(CJSON).o: $(CJSON).c Makefile
	@mkdir -p $(@D)
	$(CC) $(C_FLAGS) -g -c $< -o $@
$(B)/test/%.o: %.cpp Makefile | deps-host
	@mkdir -p $(@D)
	$(TEST_CXX) $(HOST_CXXFLAGS) $(SAN) -MMD -MP -c $< -o $@

API_TEST_SRC := $(COMMON_SRC) tests/main.cpp tests/jellyfin/test_api.cpp
test-api: $(B)/test/run-api-tests
	tests/jellyfin/run.py $(B)/test/api-data -- env JELLYPS3_DATA=$(B)/test/api-data $<
$(B)/test/run-api-tests: $(API_TEST_SRC:%.cpp=$(B)/test/%.o) $(B)/test/src/platform/desktop/platform_desktop.o $(B)/test/$(CJSON).o
	$(TEST_CXX) $(SAN) $^ $(HOST_LIBS) -o $@

PROBE_SRC := $(COMMON_SRC) tests/main.cpp tests/online/probe.cpp
test-online: $(B)/test/run-probe
	JELLYPS3_DATA=$(B)/test/net-data $<
$(B)/test/run-probe: $(PROBE_SRC:%.cpp=$(B)/test/%.o) $(B)/test/src/platform/desktop/platform_desktop.o $(B)/test/$(CJSON).o
	$(TEST_CXX) $(SAN) $^ $(HOST_LIBS) -o $@

PS3_TEST_OBJ := $(patsubst %.cpp,$(B)/ps3/%.o,$(COMMON_SRC) $(TEST_SRC) src/platform/ps3/platform_ps3.cpp src/platform/ps3/video_decoder.cpp \
  src/platform/ps3/audio_output.cpp)
$(B)/ps3/tests.elf: $(PS3_TEST_OBJ) $(B)/ps3/$(CJSON).o $(FONT_OBJ)
	ppu-g++ $(PS3_LDFLAGS) $^ $(PS3_LIBS) -o $@
# The program can only write inside an installed title: run it from there.
test-ps3: $(B)/ps3/tests.self $(PKG) $(B)/ps3/JellyPS3.self
	scripts/install-rpcs3.sh $(TITLE_ID)
	cp $< $(RPCS3_USRDIR)/tests.self
	scripts/run-rpcs3.sh -t 120 -m 'TESTS (PASSED|FAILED)' $(RPCS3_USRDIR)/tests.self | tee $(B)/ps3/tests.log
	@grep -q 'TESTS PASSED' $(B)/ps3/tests.log

$(B)/ps3/net-tests.elf: $(NET_TEST_SRC:%.cpp=$(B)/ps3/%.o) $(PS3_PLATFORM_OBJ) $(B)/ps3/$(CJSON).o $(FONT_OBJ)
	ppu-g++ $(PS3_LDFLAGS) $^ $(PS3_LIBS) -o $@
test-net-ps3: $(B)/ps3/net-tests.self $(PKG) $(B)/ps3/JellyPS3.self
	scripts/install-rpcs3.sh $(TITLE_ID)
	cp $< $(RPCS3_USRDIR)/net-tests.self
	tests/net/run.py $(RPCS3_USRDIR) -- scripts/run-rpcs3.sh -t 120 \
	  -m 'TESTS (PASSED|FAILED)' $(RPCS3_USRDIR)/net-tests.self | tee $(B)/ps3/net-tests.log
	@grep -q 'TESTS PASSED' $(B)/ps3/net-tests.log

$(B)/ps3/probe.elf: $(PROBE_SRC:%.cpp=$(B)/ps3/%.o) $(PS3_PLATFORM_OBJ) $(B)/ps3/$(CJSON).o $(FONT_OBJ)
	ppu-g++ $(PS3_LDFLAGS) $^ $(PS3_LIBS) -o $@
test-online-ps3: $(B)/ps3/probe.self $(PKG) $(B)/ps3/JellyPS3.self
	scripts/install-rpcs3.sh $(TITLE_ID)
	cp $< $(RPCS3_USRDIR)/probe.self
	scripts/run-rpcs3.sh -t 90 -m 'TESTS (PASSED|FAILED)' $(RPCS3_USRDIR)/probe.self | tee $(B)/ps3/probe.log
	@grep -q 'TESTS PASSED' $(B)/ps3/probe.log

$(B)/ps3/api-tests.elf: $(API_TEST_SRC:%.cpp=$(B)/ps3/%.o) $(PS3_PLATFORM_OBJ) $(B)/ps3/$(CJSON).o $(FONT_OBJ)
	ppu-g++ $(PS3_LDFLAGS) $^ $(PS3_LIBS) -o $@
# In four parts at the same time: a film is played at its real speed.
test-api-ps3: $(B)/ps3/api-tests.self $(PKG) $(B)/ps3/JellyPS3.self
	@for p in 0 1 2 3; do $(MAKE) --no-print-directory api-ps3-part RPCS3_INSTANCE=api$$p PART=$$p & done; wait
	@for p in 0 1 2 3; do grep -q 'TESTS PASSED' $(B)/ps3/api-tests-$$p.log || exit 1; done
.PHONY: api-ps3-part
api-ps3-part:
	RPCS3_INSTANCE=$(RPCS3_INSTANCE) scripts/install-rpcs3.sh $(TITLE_ID)
	cp $(B)/ps3/api-tests.self $(RPCS3_USRDIR)/api-tests.self
	TEST_PART=$(PART)/4 RPCS3_INSTANCE=$(RPCS3_INSTANCE) tests/jellyfin/run.py $(RPCS3_USRDIR) -- scripts/run-rpcs3.sh -t 240 \
	  -m 'TESTS (PASSED|FAILED)' $(RPCS3_USRDIR)/api-tests.self > $(B)/ps3/api-tests-$(PART).log
	@grep -E '^(ok|FAIL|TESTS)|^ +FAILED' $(B)/ps3/api-tests-$(PART).log

$(B)/ps3/tls-selftest.elf: $(B)/ps3/tests/tls/crypto_selftest.o $(B)/ps3/src/tls/mbedtls_platform.o $(B)/ps3/src/platform/ps3/platform_ps3.o
	ppu-g++ $(PS3_LDFLAGS) $^ $(PS3_LIBS) -o $@
test-tls-ps3: $(B)/ps3/tls-selftest.self
	scripts/run-rpcs3.sh -t 40 -m 'TESTS (PASSED|FAILED)' $< | tee $(B)/ps3/tls.log
	@grep -q 'TESTS PASSED' $(B)/ps3/tls.log

# Before a release.
test-all:
	scripts/test-all.sh

assets:
	python3 scripts/gen-assets.py

clean:
	rm -rf $(B)/ps3 $(B)/desktop $(B)/test $(B)/pkg $(B)/desktop-data $(B)/*.pkg $(B)/*.sha256 $(B)/sfo.xml

-include $(shell find $(B)/ps3 $(B)/desktop $(B)/test -name '*.d' 2>/dev/null)
