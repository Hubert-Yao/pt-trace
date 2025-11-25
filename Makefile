CONFIG_MODULE_SIG=n

SRC_DIR := src
BUILD_DIR := build
INCLUDE_DIR := include

obj-m := pt_trace.o
pt_trace-objs := \
	src/pt_core.o \
	src/pt_hw.o \
	src/pt_device.o \
	src/pt_tracepoint.o

KVERSION = $(shell uname -r)
KDIR := /lib/modules/$(KVERSION)/build

PWD := $(shell pwd)

all: modules move_ko clean_tmp

modules:
	@mkdir -p $(BUILD_DIR)
	$(MAKE) -C $(KDIR) M=$(PWD) EXTRA_CFLAGS="-I$(PWD)/$(INCLUDE_DIR)" modules

move_ko:
	@echo "Moving .ko to $(BUILD_DIR)..."
	@mv pt_trace.ko $(BUILD_DIR)/

clean_tmp:
	@echo "Cleaning temporary files..."
	@rm -f *.o *.mod.* *.mod *.symvers Module.symvers modules.order
	@rm -f $(SRC_DIR)/*.o $(SRC_DIR)/*.mod.* $(SRC_DIR)/*.mod $(SRC_DIR)/*.symvers
	@rm -rf .tmp_versions
	@find . -name '*.cmd' -delete

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f $(BUILD_DIR)/pt_trace.ko
	@$(MAKE) clean_tmp

install:
	sudo insmod $(BUILD_DIR)/pt_trace.ko

uninstall:
	sudo rmmod pt_trace

info:
	modinfo $(BUILD_DIR)/pt_trace.ko

.PHONY: all modules move_ko clean_tmp clean install uninstall info
