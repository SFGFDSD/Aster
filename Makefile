# All transient products stay off the source tree.
WORK ?= /var/tmp/aster-0.12.0-dev.1
LW ?= $(WORK)/lwip/src
O = $(WORK)/obj
TRACE ?= 0
CC = gcc
KFLAGS = -fmacro-prefix-map=$(WORK)=/aster-build -Wall -Wno-misleading-indentation -g -O2 -ffreestanding -mcmodel=kernel -fno-pie -fno-stack-protector -mno-red-zone -mgeneral-regs-only -fno-strict-aliasing -fno-asynchronous-unwind-tables -Ikernel -I$(LW)/include -DTRACE=$(TRACE)
LW_SRC = $(wildcard $(LW)/core/*.c $(LW)/core/ipv4/*.c) $(LW)/netif/ethernet.c
LW_OBJS = $(patsubst $(LW)/%.c,$(O)/lw/%.o,$(LW_SRC))
K_OBJS = $(patsubst kernel/%.c,$(O)/%.o,$(wildcard kernel/*.c)) $(O)/entry.o
.PHONY: kernel all clean
all: kernel
kernel: $(WORK)/kernel.bin
$(O)/lw/%.o: $(LW)/%.c kernel/lwipopts.h kernel/arch/cc.h
	@mkdir -p $(dir $@)
	@$(CC) $(KFLAGS) -c $< -o $@
$(O)/%.o: kernel/%.c kernel/core.h kernel/lwipopts.h api.h
	@mkdir -p $(O)
	@$(CC) $(KFLAGS) -c $< -o $@
$(O)/entry.o: kernel/entry.asm
	@mkdir -p $(O)
	@nasm -felf64 $< -o $@
$(WORK)/kernel.bin: $(K_OBJS) $(LW_OBJS) kernel/layout.ld
	@ld -T kernel/layout.ld -o $(WORK)/kernel.elf $(K_OBJS) $(LW_OBJS)
	@objcopy -O binary $(WORK)/kernel.elf $@
	@size $(WORK)/kernel.elf
clean:
	rm -rf $(O) $(WORK)/kernel.bin $(WORK)/kernel.elf
