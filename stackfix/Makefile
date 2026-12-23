# stackfix: the PS5 browser's Error.stack, as WebKit has written it since 2021.
#
#   make                       build stackfix.elf (needs PS5_PAYLOAD_SDK)
#   make send PS5_HOST=<ip>    send it to the console's ELF loader (port 9021)
#   make test                  the tests, on a computer
#   make sanitize              the tests with ASan and UBSan
#   make mutants               check that the tests notice broken code
#   make engines DUMPS=<dir>   run the code on decrypted engines of your own
#   make examples              build the examples
#
# See README.md for the toolchain.

BUILD    := build
ELF      := stackfix.elf
PS5_HOST ?= ps5
PS5_PORT ?= 9021
WARN     := -Wall -Wextra -Werror
LIB      := src/stackfix.c src/stackfix_ps5.c
HEADERS  := src/stackfix.h src/stackfix_ps5.h
ROUNDS   ?= 1000
COMMA    := ,
SEED     ?= 1
HOST_CC  ?= cc

# The SDK finds clang through llvm-config; Homebrew keeps it off PATH.
ifeq ($(origin LLVM_CONFIG),undefined)
    LLVM_CONFIG := $(firstword $(wildcard /opt/homebrew/opt/llvm/bin/llvm-config \
                                          /usr/local/opt/llvm/bin/llvm-config))
endif
ifneq ($(LLVM_CONFIG),)
    export LLVM_CONFIG
endif

ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
endif

all: $(ELF)

sdk:
	@test -n "$(PS5_PAYLOAD_SDK)" || { echo "error: set PS5_PAYLOAD_SDK, see README.md"; exit 1; }

$(ELF): payload/main.c $(LIB) $(HEADERS) Makefile | sdk
	$(CC) $(WARN) -O2 -Isrc -o $@ payload/main.c $(LIB)
	$(STRIP) $@

examples: examples/threaded.c $(LIB) $(HEADERS) | sdk
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -O2 -Isrc -o $(BUILD)/threaded.elf examples/threaded.c $(LIB)

$(BUILD)/test_stackfix: tests/test_stackfix.c src/stackfix.c src/stackfix.h Makefile
	@mkdir -p $(BUILD)
	$(HOST_CC) -std=c99 -pedantic $(WARN) -O2 -g -o $@ tests/test_stackfix.c src/stackfix.c

PS5_TEST := -std=gnu99 $(WARN) -Dgetpid=test_getpid -Itests/stub -Itests/stub_bsd \
            tests/test_ps5.c src/stackfix_ps5.c

$(BUILD)/test_ps5: tests/test_ps5.c $(wildcard tests/stub*/*/*.h) $(LIB) $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(HOST_CC) -O2 -g -o $@ $(PS5_TEST)

# The payload itself on a computer: a made-up browser, and sockets that break.
# (With _FORTIFY_SOURCE, glibc's headers would call its own poll() after all.)
PAYLOAD_TEST = $(HOST_CC) -std=gnu99 $(WARN) -g $(1) -U_FORTIFY_SOURCE -Itests/stub -Isrc -Dpoll=test_poll \
                 -Daccept=test_accept -Dsocket=test_socket -Dbind=test_bind \
                 -Dconnect=test_connect -c -o $(2).o payload/main.c && \
               $(HOST_CC) -std=gnu99 $(WARN) -g $(1) -o $(2) $(2).o tests/test_payload.c src/stackfix.c

$(BUILD)/test_payload: payload/main.c tests/test_payload.c $(wildcard tests/stub*/*/*.h) $(LIB) $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(call PAYLOAD_TEST,-O2,$@)

$(BUILD)/engine_check: tests/engine_check.c src/stackfix.c src/stackfix.h Makefile
	@mkdir -p $(BUILD)
	$(HOST_CC) -std=c99 -pedantic $(WARN) -O2 -g -o $@ tests/engine_check.c src/stackfix.c

test: $(BUILD)/test_stackfix $(BUILD)/test_ps5 $(BUILD)/test_payload $(BUILD)/engine_check
	$(BUILD)/test_stackfix $(SEED) $(ROUNDS)
	$(BUILD)/test_ps5
	python3 tests/test_payload.py $(BUILD)/test_payload
	python3 tests/test_find_sites.py $(BUILD)/engine_check

sanitize:
	@mkdir -p $(BUILD)
	$(HOST_CC) -std=c99 -pedantic $(WARN) -O1 -g -fsanitize=address,undefined \
	  -fno-sanitize-recover=all -o $(BUILD)/test_stackfix-san \
	  tests/test_stackfix.c src/stackfix.c
	$(BUILD)/test_stackfix-san $(SEED) $(ROUNDS)
	$(HOST_CC) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
	  -o $(BUILD)/test_ps5-san $(PS5_TEST)
	$(BUILD)/test_ps5-san
	$(call PAYLOAD_TEST,-O1 -fsanitize=address$(COMMA)undefined -fno-sanitize-recover=all,$(BUILD)/test_payload-san)
	python3 tests/test_payload.py $(BUILD)/test_payload-san

mutants:
	python3 tests/mutants.py $(HOST_CC)

engines: $(BUILD)/engine_check
	@test -n "$(DUMPS)" || { echo "error: DUMPS=<folder>, see tests/test_engines.py"; exit 1; }
	python3 tests/test_engines.py $(BUILD)/engine_check "$(DUMPS)"

# Sends the ELF built by the last `make`; it does not rebuild.
send: | sdk
	@test -f $(ELF) || { echo "error: run make first"; exit 1; }
	$(PS5_DEPLOY) -h $(PS5_HOST) -p $(PS5_PORT) $(ELF)

clean:
	rm -rf $(BUILD) $(ELF)

.PHONY: all sdk examples test sanitize mutants engines send clean
