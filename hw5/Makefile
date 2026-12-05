CC = gcc
CPPFLAGS += -D_GNU_SOURCE -IScanner
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Werror
BUILD ?= build
.PHONY: all userspace test test-device modules install uninstall clean valgrind sanitize vm-start vm-stop vm-ssh vm-test submission
all: userspace
userspace: $(BUILD)/TryScanner $(BUILD)/scanner_test
$(BUILD):
	mkdir -p $@
$(BUILD)/TryScanner: TryScanner.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@
$(BUILD)/scanner_test: tests/scanner_test.c Scanner/scanner_core.c Scanner/scanner_core.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/scanner_test.c Scanner/scanner_core.c -pthread -o $@
test: userspace
	$(BUILD)/scanner_test
test-device: userspace
	$(BUILD)/scanner_test --device /dev/Scanner
modules:
	$(MAKE) -C Scanner modules
install:
	$(MAKE) -C Scanner install
uninstall:
	$(MAKE) -C Scanner uninstall
valgrind: userspace
	valgrind --leak-check=full --show-leak-kinds=all --error-exitcode=1 $(BUILD)/scanner_test
sanitize:
	$(MAKE) BUILD=build/sanitize CFLAGS='-std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer' test
vm-start:
	./scripts/vm.sh start
vm-stop:
	./scripts/vm.sh stop
vm-ssh:
	./scripts/vm.sh ssh
vm-test:
	./scripts/vm.sh test
submission: | $(BUILD)
	@grep -q '^VM verification passed:' vm-transcript.txt || { echo 'A passing VM transcript is required; run make vm-test first.' >&2; exit 1; }
	tar --exclude='*.o' --exclude='*.ko' --exclude='*.mod' --exclude='*.mod.c' --exclude='.*.cmd' --exclude='Module.symvers' --exclude='modules.order' --exclude='.tmp_versions' -czf $(BUILD)/hw5-submission.tar.gz .gitignore Makefile README.md TryScanner.c Scanner scripts tests Hello vm-transcript.txt
clean:
	rm -rf build
	$(MAKE) -C Scanner clean
