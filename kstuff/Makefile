# make         fself_touch.o for a payload (needs ps5-payload-sdk)
# make test    the test, on a computer
#
#   export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk

WARN    := -Wall -Wextra -Werror
HOST_CC ?= cc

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

fself_touch.o: fself_touch.c fself_touch.h Makefile
	@test -n "$(PS5_PAYLOAD_SDK)" || { echo "error: set PS5_PAYLOAD_SDK"; exit 1; }
	$(CC) $(WARN) -O2 -c -o $@ fself_touch.c

test:
	@mkdir -p build
	$(HOST_CC) -std=gnu99 $(WARN) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
	  -Itests/stub -Dsyscall=test_syscall -o build/test_fself_touch tests/test_fself_touch.c fself_touch.c
	build/test_fself_touch

clean:
	rm -rf build fself_touch.o

.PHONY: test clean
