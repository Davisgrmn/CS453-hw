ifneq ($(KERNELRELEASE),)
obj-m := Scanner.o
Scanner-y := scanner_driver.o scanner_core.o
else
KDIR ?= /lib/modules/$(shell uname -r)/build
.PHONY: all modules clean install uninstall
all: modules
modules:
	@test -d "$(KDIR)" || { echo "Missing kernel development tree: $(KDIR)" >&2; exit 1; }
	$(MAKE) -C "$(KDIR)" M="$(CURDIR)" modules
clean:
	rm -f *.o *.ko *.mod *.mod.c .*.cmd Module.symvers modules.order
	rm -rf .tmp_versions
install: modules
	../scripts/module-control.sh install
uninstall:
	../scripts/module-control.sh uninstall
endif
