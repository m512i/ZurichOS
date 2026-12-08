
ifeq ($(OS),Windows_NT)
    DETECTED_OS := Windows
    MKDIR := mkdir -p
    RM := rm -rf
    QEMU := qemu-system-i386
else
    DETECTED_OS := $(shell uname -s)
    MKDIR := mkdir -p
    RM := rm -rf
    QEMU := qemu-system-i386
endif

# QEMU frontends.  GTK + SB16 DMA freezes the whole QEMU UI/guest while audio
# plays (https://bugs.launchpad.net/qemu/+bug/1873769).  SDL avoids the GTK
# main-loop starvation.  Override on the command line:
#   make run QEMU_DISPLAY=gtk QEMU_AUDIODEV=sdl
QEMU_DISPLAY ?= sdl
QEMU_AUDIODEV ?= sdl

ifeq ($(OS),Windows_NT)
    CROSS_PREFIX ?= D:/i686/bin/i686-elf-
else
    CROSS_PREFIX ?= i686-elf-
endif
CC := $(CROSS_PREFIX)gcc
AS := $(CROSS_PREFIX)as
LD := $(CROSS_PREFIX)ld
AR := $(CROSS_PREFIX)ar
OBJCOPY := $(CROSS_PREFIX)objcopy
OBJDUMP := $(CROSS_PREFIX)objdump

NASM := nasm

SRC_DIR := .
BUILD_DIR := build
ISO_DIR := iso
KERNEL_DIR := kernel
BOOT_DIR := boot
LIBC_DIR := libc
INCLUDE_DIR := include

KERNEL_BIN := $(BUILD_DIR)/zurichos.bin
KERNEL_ELF := $(BUILD_DIR)/zurichos.elf
ISO_FILE := $(BUILD_DIR)/zurichos.iso

CFLAGS := -ffreestanding \
          -nostdlib \
          -nostdinc \
          -fno-builtin \
          -fstack-protector \
          -fno-pic \
          -m32 \
          -march=i686 \
          -Wall \
          -Wextra \
          -Werror \
          -g \
          -I$(INCLUDE_DIR) \
          -I$(KERNEL_DIR)/include \
          -I$(LIBC_DIR)/include

NASMFLAGS := -f elf32 -g -F dwarf

LDFLAGS := -T config/linker.ld \
           -nostdlib \
           -ffreestanding \
           -m32

LIBS := -lgcc

# iso_boot.asm is assembled as a flat binary (not an ELF32 object), so it is
# excluded from the multiboot/boot-object glob.
BOOT_ASM_SRC := $(filter-out $(BOOT_DIR)/iso_boot.asm,$(wildcard $(BOOT_DIR)/*.asm))
KERNEL_C_SRC := $(wildcard $(KERNEL_DIR)/*.c) \
                $(wildcard $(KERNEL_DIR)/arch/x86/*.c) \
                $(wildcard $(KERNEL_DIR)/drivers/*/*.c) \
                $(wildcard $(KERNEL_DIR)/mm/*.c) \
                $(wildcard $(KERNEL_DIR)/sync/*.c) \
                $(wildcard $(KERNEL_DIR)/acpi/*.c) \
                $(wildcard $(KERNEL_DIR)/apic/*.c) \
                $(wildcard $(KERNEL_DIR)/syscall/*.c) \
                $(wildcard $(KERNEL_DIR)/shell/*.c) \
                $(wildcard $(KERNEL_DIR)/shell/cmds/*.c) \
                $(wildcard $(KERNEL_DIR)/net/*.c) \
                $(wildcard $(KERNEL_DIR)/fs/*.c) \
                $(wildcard $(KERNEL_DIR)/sched/*.c) \
                $(wildcard $(KERNEL_DIR)/smp/*.c) \
                $(wildcard $(KERNEL_DIR)/elf/*.c) \
                $(wildcard $(KERNEL_DIR)/signal/*.c) \
                $(wildcard $(KERNEL_DIR)/ipc/*.c) \
                $(wildcard $(KERNEL_DIR)/process/*.c) \
                $(wildcard $(KERNEL_DIR)/core/*.c) \
                $(wildcard $(KERNEL_DIR)/security/*.c) \
                $(wildcard $(KERNEL_DIR)/gui/*.c) \
                $(wildcard $(KERNEL_DIR)/browser/*.c) \
                $(wildcard $(KERNEL_DIR)/kernel/*.c)
KERNEL_ASM_SRC := $(wildcard $(KERNEL_DIR)/arch/x86/*.asm) \
                  $(wildcard $(KERNEL_DIR)/sched/*.asm) \
                  $(wildcard $(KERNEL_DIR)/smp/*.asm)
LIBC_C_SRC := $(wildcard $(LIBC_DIR)/string/*.c) \
              $(wildcard $(LIBC_DIR)/stdio/*.c) \
              $(wildcard $(LIBC_DIR)/stdlib/*.c)

BOOT_OBJ := $(patsubst $(BOOT_DIR)/%.asm,$(BUILD_DIR)/boot/%.o,$(BOOT_ASM_SRC))
KERNEL_C_OBJ := $(patsubst %.c,$(BUILD_DIR)/%.o,$(KERNEL_C_SRC))
KERNEL_ASM_OBJ := $(patsubst %.asm,$(BUILD_DIR)/%.o,$(KERNEL_ASM_SRC))
LIBC_OBJ := $(patsubst %.c,$(BUILD_DIR)/%.o,$(LIBC_C_SRC))

ALL_OBJ := $(BOOT_OBJ) $(KERNEL_C_OBJ) $(KERNEL_ASM_OBJ) $(LIBC_OBJ)

USER_UTILS := hello counter fibonacci primes banner memtest filetest isolate ctortest ipctest vmtest nettest sectest seccrash
USER_SERVICES :=
USER_INIT := init
USER_SHELL := shell
USER_BIN := echo cat ls uname whoami pid ps true false hostname clear yes sleep head wc pwd mkdir rm rmdir stat touch browser youtube music
USER_DESKTOP := desktop
USER_DOOM := doom

USER_UTILS_ELF := $(patsubst %,usermode/test/%.elf,$(USER_UTILS))
USER_SERVICES_ELF := $(patsubst %,usermode/services/%.elf,$(USER_SERVICES))
USER_INIT_ELF := $(patsubst %,usermode/init/%.elf,$(USER_INIT))
USER_SHELL_ELF := $(patsubst %,usermode/shell/%.elf,$(USER_SHELL))
USER_BIN_ELF := $(patsubst %,usermode/bin/%.elf,$(USER_BIN))
USER_DESKTOP_ELF := $(patsubst %,usermode/desktop/%.elf,$(USER_DESKTOP))
USER_DOOM_ELF := usermode/bin/doom.elf

USER_ELFS := $(USER_UTILS_ELF) $(USER_SERVICES_ELF) $(USER_INIT_ELF) $(USER_SHELL_ELF) $(USER_BIN_ELF) $(USER_DESKTOP_ELF) $(USER_DOOM_ELF)

ULIBC_CFLAGS := -m32 -ffreestanding -nostdlib -fno-stack-protector -fno-builtin -Wall -Wextra
ULIBC_SRC := usermode/lib/libc/stdio.c usermode/lib/libc/stdio_file.c usermode/lib/libc/string.c usermode/lib/libc/stdlib.c usermode/lib/libc/ctype.c usermode/lib/libc/math.c usermode/lib/libc/unistd.c
ULIBC_OBJ := $(patsubst %.c,$(BUILD_DIR)/%.o,$(ULIBC_SRC))
ULIBC_LIB := $(BUILD_DIR)/usermode/lib/libulibc.a
UCRT0_OBJ := $(BUILD_DIR)/usermode/crt/crt0.o
LIBGCC := $(shell $(CC) -print-libgcc-file-name)

DOOM_DIR := disks/games/doomgeneric/doomgeneric
DOOM_CFLAGS := -m32 -ffreestanding -nostdlib -fno-stack-protector -fno-builtin \
               -Wall -Wextra -g -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE \
               -Iusermode/lib/libc -I$(DOOM_DIR)
DOOM_SRC := $(DOOM_DIR)/dummy.c $(DOOM_DIR)/am_map.c $(DOOM_DIR)/doomdef.c \
            $(DOOM_DIR)/doomstat.c $(DOOM_DIR)/dstrings.c $(DOOM_DIR)/d_event.c \
            $(DOOM_DIR)/d_items.c $(DOOM_DIR)/d_iwad.c $(DOOM_DIR)/d_loop.c \
            $(DOOM_DIR)/d_main.c $(DOOM_DIR)/d_mode.c $(DOOM_DIR)/d_net.c \
            $(DOOM_DIR)/f_finale.c $(DOOM_DIR)/f_wipe.c $(DOOM_DIR)/g_game.c \
            $(DOOM_DIR)/hu_lib.c $(DOOM_DIR)/hu_stuff.c $(DOOM_DIR)/info.c \
            $(DOOM_DIR)/i_cdmus.c $(DOOM_DIR)/i_endoom.c $(DOOM_DIR)/i_joystick.c \
            $(DOOM_DIR)/i_scale.c $(DOOM_DIR)/i_sound.c $(DOOM_DIR)/i_system.c \
            $(DOOM_DIR)/i_timer.c $(DOOM_DIR)/memio.c $(DOOM_DIR)/m_argv.c \
            $(DOOM_DIR)/m_bbox.c $(DOOM_DIR)/m_cheat.c $(DOOM_DIR)/m_config.c \
            $(DOOM_DIR)/m_controls.c $(DOOM_DIR)/m_fixed.c $(DOOM_DIR)/m_menu.c \
            $(DOOM_DIR)/m_misc.c $(DOOM_DIR)/m_random.c $(DOOM_DIR)/p_ceilng.c \
            $(DOOM_DIR)/p_doors.c $(DOOM_DIR)/p_enemy.c $(DOOM_DIR)/p_floor.c \
            $(DOOM_DIR)/p_inter.c $(DOOM_DIR)/p_lights.c $(DOOM_DIR)/p_map.c \
            $(DOOM_DIR)/p_maputl.c $(DOOM_DIR)/p_mobj.c $(DOOM_DIR)/p_plats.c \
            $(DOOM_DIR)/p_pspr.c $(DOOM_DIR)/p_saveg.c $(DOOM_DIR)/p_setup.c \
            $(DOOM_DIR)/p_sight.c $(DOOM_DIR)/p_spec.c $(DOOM_DIR)/p_switch.c \
            $(DOOM_DIR)/p_telept.c $(DOOM_DIR)/p_tick.c $(DOOM_DIR)/p_user.c \
            $(DOOM_DIR)/r_bsp.c $(DOOM_DIR)/r_data.c $(DOOM_DIR)/r_draw.c \
            $(DOOM_DIR)/r_main.c $(DOOM_DIR)/r_plane.c $(DOOM_DIR)/r_segs.c \
            $(DOOM_DIR)/r_sky.c $(DOOM_DIR)/r_things.c $(DOOM_DIR)/sha1.c \
            $(DOOM_DIR)/sounds.c $(DOOM_DIR)/statdump.c $(DOOM_DIR)/st_lib.c \
            $(DOOM_DIR)/st_stuff.c $(DOOM_DIR)/s_sound.c $(DOOM_DIR)/tables.c \
            $(DOOM_DIR)/v_video.c $(DOOM_DIR)/wi_stuff.c $(DOOM_DIR)/w_checksum.c \
            $(DOOM_DIR)/w_file.c $(DOOM_DIR)/w_main.c $(DOOM_DIR)/w_wad.c \
            $(DOOM_DIR)/z_zone.c $(DOOM_DIR)/w_file_stdc.c $(DOOM_DIR)/i_input.c \
            $(DOOM_DIR)/i_video.c $(DOOM_DIR)/doomgeneric.c
DOOM_OBJ := $(patsubst $(DOOM_DIR)/%.c,$(BUILD_DIR)/doom/%.o,$(DOOM_SRC))
DOOM_PORT_SRC := usermode/bin/doomgeneric_zurichos.c
DOOM_PORT_OBJ := $(BUILD_DIR)/usermode/bin/doomgeneric_zurichos.o

.PHONY: all clean run debug iso dirs toolchain-check user-progs copy-progs video-disk

all: dirs toolchain-check $(KERNEL_ELF) user-progs
	@echo "Build complete: $(KERNEL_ELF)"

user-progs: $(USER_ELFS) copy-progs

$(BUILD_DIR)/usermode/lib/libc/%.o: usermode/lib/libc/%.c
	@mkdir -p $(dir $@)
	@echo "ULIBC $<"
	@$(CC) $(ULIBC_CFLAGS) -c -o $@ $<

$(UCRT0_OBJ): usermode/crt/crt0.asm
	@mkdir -p $(dir $@)
	@echo "NASM $<"
	@$(NASM) -f elf32 -o $@ $<

$(ULIBC_LIB): $(ULIBC_OBJ)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@$(AR) rcs $@ $^

usermode/bin/%.elf: usermode/bin/%.c $(UCRT0_OBJ) $(ULIBC_LIB)
	@echo "BIN $<"
	@$(CC) $(ULIBC_CFLAGS) -c -o $(BUILD_DIR)/usermode/bin/$*.o $<
	@$(LD) -m elf_i386 -T usermode/link.ld -o $@ $(UCRT0_OBJ) $(BUILD_DIR)/usermode/bin/$*.o $(ULIBC_LIB) $(LIBGCC)

usermode/test/%.elf: usermode/test/%.c
	@echo "CC $<"
	@$(CC) -m32 -ffreestanding -nostdlib -fno-stack-protector -o $@ $< -T usermode/link.ld

usermode/services/%.elf: usermode/services/%.c
	@echo "CC $<"
	@$(CC) -m32 -ffreestanding -nostdlib -fno-stack-protector -o $@ $< -T usermode/link.ld

usermode/init/%.elf: usermode/init/%.c
	@echo "CC $<"
	@$(CC) -m32 -ffreestanding -nostdlib -fno-stack-protector -o $@ $< -T usermode/link.ld

usermode/shell/%.elf: usermode/shell/%.c
	@echo "CC $<"
	@$(CC) -m32 -ffreestanding -nostdlib -fno-stack-protector -o $@ $< -T usermode/link.ld

usermode/desktop/%.elf: usermode/desktop/%.c $(UCRT0_OBJ) $(ULIBC_LIB)
	@echo "DESKTOP $<"
	@mkdir -p $(BUILD_DIR)/usermode/desktop
	@$(CC) $(ULIBC_CFLAGS) -c -o $(BUILD_DIR)/usermode/desktop/$*.o $<
	@$(LD) -m elf_i386 -T usermode/link.ld -o $@ $(UCRT0_OBJ) $(BUILD_DIR)/usermode/desktop/$*.o $(ULIBC_LIB) $(LIBGCC)

$(BUILD_DIR)/doom/%.o: $(DOOM_DIR)/%.c
	@mkdir -p $(BUILD_DIR)/doom
	@echo "DOOM $<"
	@$(CC) $(DOOM_CFLAGS) -c -o $@ $<

$(DOOM_PORT_OBJ): $(DOOM_PORT_SRC) $(DOOM_DIR)/doomgeneric.h $(DOOM_DIR)/doomkeys.h $(DOOM_DIR)/i_system.h
	@mkdir -p $(BUILD_DIR)/usermode/bin
	@echo "DOOMPORT $<"
	@$(CC) $(DOOM_CFLAGS) -c -o $@ $<

usermode/bin/doom.elf: $(UCRT0_OBJ) $(DOOM_OBJ) $(DOOM_PORT_OBJ) $(ULIBC_LIB)
	@echo "DOOMLD $@"
	@$(CC) -m32 -nostdlib -static -fno-pic -T usermode/link.ld -o $@ $(UCRT0_OBJ) $(DOOM_OBJ) $(DOOM_PORT_OBJ) $(ULIBC_LIB) -lgcc

usermode/test/%.elf: usermode/test/%.cpp
	@echo "CXX $<"
	@$(TOOLCHAIN_PREFIX)g++ -m32 -ffreestanding -nostdlib -fno-stack-protector -fno-exceptions -fno-rtti -o $@ $< -T usermode/link.ld

copy-progs: $(USER_ELFS)
	@echo "Setting up disk filesystem..."
	@if [ -f disks/fat32disk.img ]; then \
		mmd -D s -i disks/fat32disk.img ::bin ::sbin ::etc ::home ::var ::usr ::lib ::boot 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::etc/rc.d ::home/root ::home/user 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::home/user/documents ::home/user/downloads 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::var/log ::var/run ::var/tmp ::var/spool ::var/cache ::var/lib 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::usr/bin ::usr/sbin ::usr/lib ::usr/share 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::usr/share/doc ::usr/share/man ::lib/modules 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::MUSIC 2>/dev/null || true; \
		mmd -D s -i disks/fat32disk.img ::games 2>/dev/null || true; \
		mcopy -D o -i disks/fat32disk.img $(USER_DOOM_ELF) ::bin/doom; \
		mcopy -D o -i disks/fat32disk.img disks/games/doom1.wad ::games/doom1.wad; \
		if [ -f wallpapers/zurichos_wallpaper.bmp ]; then \
			mcopy -D o -i disks/fat32disk.img wallpapers/zurichos_wallpaper.bmp ::WALLPPR.BMP; \
			echo "Wallpaper installed to ::WALLPPR.BMP"; \
		fi; \
		echo "Doom installed to ::bin/doom with ::games/doom1.wad"; \
		if [ -d kernel/music ]; then \
			for wav in kernel/music/*.wav; do \
				if [ -f "$$wav" ]; then \
					filename=$$(basename $$wav); \
					mcopy -D o -i disks/fat32disk.img $$wav ::MUSIC/$$filename; \
					echo "Copied $$filename to disk:/MUSIC/"; \
				fi; \
			done; \
		fi; \
		echo "root:x:0:0:root:/root:/bin/sh" > build/zos_passwd; \
		echo "user:x:1000:1000:User:/home/user:/bin/sh" >> build/zos_passwd; \
		mcopy -D o -i disks/fat32disk.img build/zos_passwd ::etc/passwd; \
		echo "root:x:0:" > build/zos_group; \
		echo "users:x:100:user" >> build/zos_group; \
		mcopy -D o -i disks/fat32disk.img build/zos_group ::etc/group; \
		echo "zurich" > build/zos_hostname; \
		mcopy -D o -i disks/fat32disk.img build/zos_hostname ::etc/hostname; \
		echo "127.0.0.1 localhost" > build/zos_hosts; \
		mcopy -D o -i disks/fat32disk.img build/zos_hosts ::etc/hosts; \
		echo "export PATH=/bin:/sbin:/usr/bin" > build/zos_profile; \
		echo "export HOME=/root" >> build/zos_profile; \
		echo "export USER=root" >> build/zos_profile; \
		echo "export SHELL=/bin/sh" >> build/zos_profile; \
		echo "export HOSTNAME=zurich" >> build/zos_profile; \
		echo "export TERM=vga" >> build/zos_profile; \
		mcopy -D o -i disks/fat32disk.img build/zos_profile ::etc/profile; \
		mcopy -D o -i disks/fat32disk.img build/zos_profile ::home/root/.profile 2>/dev/null || true; \
		rm -f build/zos_*; \
		for elf in $(USER_UTILS_ELF); do \
			filename=$$(basename $$elf .elf); \
			mcopy -D o -i disks/fat32disk.img $$elf ::usr/bin/$$filename; \
		done; \
		for elf in $(USER_INIT_ELF); do \
			filename=$$(basename $$elf .elf); \
			mcopy -D o -i disks/fat32disk.img $$elf ::sbin/$$filename; \
		done; \
		for elf in $(USER_SHELL_ELF); do \
			filename=$$(basename $$elf .elf); \
			mcopy -D o -i disks/fat32disk.img $$elf ::bin/$$filename; \
		done; \
		for elf in $(USER_BIN_ELF); do \
			filename=$$(basename $$elf .elf); \
			mcopy -D o -i disks/fat32disk.img $$elf ::bin/$$filename; \
		done; \
		for elf in $(USER_DESKTOP_ELF); do \
			filename=$$(basename $$elf .elf); \
			mcopy -D o -i disks/fat32disk.img $$elf ::bin/$$filename; \
		done; \
		echo "Disk setup complete"; \
	else \
		echo "Warning: No disk image found"; \
	fi

dirs:
	@mkdir -p $(BUILD_DIR)/boot
	@mkdir -p $(BUILD_DIR)/kernel/arch/x86
	@mkdir -p $(BUILD_DIR)/kernel/drivers/serial
	@mkdir -p $(BUILD_DIR)/kernel/drivers/keyboard
	@mkdir -p $(BUILD_DIR)/kernel/drivers/vga
	@mkdir -p $(BUILD_DIR)/kernel/drivers/mouse
	@mkdir -p $(BUILD_DIR)/kernel/drivers/pci
	@mkdir -p $(BUILD_DIR)/kernel/drivers/pit
	@mkdir -p $(BUILD_DIR)/kernel/drivers/rtc
	@mkdir -p $(BUILD_DIR)/kernel/drivers/speaker
	@mkdir -p $(BUILD_DIR)/kernel/drivers/ata
	@mkdir -p $(BUILD_DIR)/kernel/drivers/framebuffer
	@mkdir -p $(BUILD_DIR)/kernel/drivers/isolation
	@mkdir -p $(BUILD_DIR)/kernel/drivers/wav
	@mkdir -p $(BUILD_DIR)/kernel/drivers/sb16
	@mkdir -p $(BUILD_DIR)/usermode/bin
	@mkdir -p $(BUILD_DIR)/usermode/lib/libc
	@mkdir -p $(BUILD_DIR)/usermode/crt
	@mkdir -p $(BUILD_DIR)/kernel/mm
	@mkdir -p $(BUILD_DIR)/kernel/sync
	@mkdir -p $(BUILD_DIR)/kernel/acpi
	@mkdir -p $(BUILD_DIR)/kernel/apic
	@mkdir -p $(BUILD_DIR)/kernel/syscall
	@mkdir -p $(BUILD_DIR)/kernel/shell
	@mkdir -p $(BUILD_DIR)/kernel/shell/cmds
	@mkdir -p $(BUILD_DIR)/kernel/shell/shell
	@mkdir -p $(BUILD_DIR)/kernel/fs
	@mkdir -p $(BUILD_DIR)/kernel/sched
	@mkdir -p $(BUILD_DIR)/kernel/smp
	@mkdir -p $(BUILD_DIR)/kernel/elf
	@mkdir -p $(BUILD_DIR)/kernel/signal
	@mkdir -p $(BUILD_DIR)/kernel/ipc
	@mkdir -p $(BUILD_DIR)/kernel/process
	@mkdir -p $(BUILD_DIR)/kernel/core
	@mkdir -p $(BUILD_DIR)/kernel/security
	@mkdir -p $(BUILD_DIR)/kernel/gui
	@mkdir -p $(BUILD_DIR)/drivers/net
	@mkdir -p $(BUILD_DIR)/drivers/block
	@mkdir -p $(BUILD_DIR)/drivers/char
	@mkdir -p $(BUILD_DIR)/drivers/bus
	@mkdir -p $(BUILD_DIR)/drivers/timer
	@mkdir -p $(BUILD_DIR)/services/net
	@mkdir -p $(BUILD_DIR)/services/fs
	@mkdir -p $(BUILD_DIR)/libc/string
	@mkdir -p $(BUILD_DIR)/libc/stdio
	@mkdir -p $(BUILD_DIR)/libc/stdlib
	@mkdir -p $(ISO_DIR)/boot/grub

toolchain-check:
	@which $(CC) > /dev/null 2>&1 || \
		(echo "Error: Cross-compiler $(CC) not found!" && \
		 echo "Please build the cross-compiler first." && \
		 echo "See scripts/toolchain/build-toolchain.sh" && \
		 exit 1)

$(KERNEL_ELF): $(ALL_OBJ)
	@echo "LD $@"
	@$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

$(BUILD_DIR)/boot/%.o: $(BOOT_DIR)/%.asm
	@mkdir -p $(dir $@)
	@echo "NASM $<"
	@$(NASM) $(NASMFLAGS) -o $@ $<

$(BUILD_DIR)/kernel/%.o: $(KERNEL_DIR)/%.c
	@mkdir -p $(dir $@)
	@echo "CC $<"
	@$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/kernel/%.o: $(KERNEL_DIR)/%.asm
	@echo "NASM $<"
	@$(NASM) $(NASMFLAGS) -o $@ $<

$(BUILD_DIR)/libc/%.o: $(LIBC_DIR)/%.c
	@echo "CC $<"
	@$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/drivers/%.o: drivers/%.c
	@echo "CC $<"
	@$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/services/%.o: services/%.c
	@echo "CC $<"
	@$(CC) $(CFLAGS) -c -o $@ $<

iso: all
	@echo "Building boot loader..."
	@$(NASM) -f bin -o $(BUILD_DIR)/boot/iso_boot.bin $(BOOT_DIR)/iso_boot.asm
	@echo "Creating ISO..."
	@python scripts/make_iso.py $(KERNEL_ELF) $(BUILD_DIR)/boot/iso_boot.bin $(ISO_FILE)
	@echo "ISO created: $(ISO_FILE)"

DISK_IMAGES := $(wildcard disks/*.img)
DISK_ARGS := $(foreach img,$(DISK_IMAGES),-drive file=$(img),format=raw,if=ide)

run: all
	@echo "Attaching disks: $(DISK_IMAGES)"
	qemu-system-i386 -kernel ./build/zurichos.elf \
		-serial stdio \
		-m 256M \
		-smp 4 \
		-no-shutdown \
		-rtc base=localtime \
		-vga std \
		-display $(QEMU_DISPLAY) \
		-audiodev $(QEMU_AUDIODEV),id=audio0 \
		-machine pcspk-audiodev=audio0 \
		-device AC97,audiodev=audio0 \
		-device intel-hda \
		-device hda-duplex,audiodev=audio0 \
		-device sb16,audiodev=audio0 \
		-netdev user,id=net0,hostfwd=tcp::5555-:80 \
		-device e1000,netdev=net0 \
		$(DISK_ARGS)

run-iso: iso
	@echo "Attaching disks: $(DISK_IMAGES)"
	qemu-system-i386 -cdrom $(ISO_FILE) \
		-boot order=dc \
		-serial stdio \
		-m 256M \
		-smp 4 \
		-no-shutdown \
		-vga std \
		-display $(QEMU_DISPLAY) \
		-audiodev $(QEMU_AUDIODEV),id=audio0 \
		-machine pcspk-audiodev=audio0 \
		-device AC97,audiodev=audio0 \
		-device intel-hda \
		-device hda-duplex,audiodev=audio0 \
		-device sb16,audiodev=audio0 \
		-netdev user,id=net0,hostfwd=tcp::5555-:80 \
		-device e1000,netdev=net0 \
		$(DISK_ARGS)

debug: all
	@echo "Starting QEMU with GDB stub on port 1234..."
	@echo "Connect with: i686-elf-gdb -x .gdbinit"
	@echo "Or manually: i686-elf-gdb $(KERNEL_ELF) -ex 'set arch i386' -ex 'target remote localhost:1234'"
	qemu-system-i386 -kernel $(KERNEL_ELF) \
		-serial stdio \
		-m 256M \
		-no-shutdown \
		-vga std \
		-cpu 486 \
		-audiodev sdl,id=audio0 \
		-machine pcspk-audiodev=audio0 \
		$(DISK_ARGS) \
		-s -S

disasm: all
	$(OBJDUMP) -d $(KERNEL_ELF) > $(BUILD_DIR)/zurichos.disasm
	@echo "Disassembly: $(BUILD_DIR)/zurichos.disasm"

sections: all
	$(OBJDUMP) -h $(KERNEL_ELF)

symbols: all
	$(OBJDUMP) -t $(KERNEL_ELF) | sort

video-disk:
	@if [ ! -f disks/video.img ]; then \
		echo "Creating 256 MB FAT32 video disk..."; \
		mformat -C -F -c 64 -i disks/video.img -T 524288 -h 32 -s 32 ::; \
	else \
		echo "Video disk already exists: disks/video.img"; \
	fi

clean:
	rm -rf $(BUILD_DIR)
	rm -rf $(ISO_DIR)/boot/zurichos.elf
	rm -f usermode/test/*.elf
	rm -f usermode/init/*.elf
	rm -f usermode/shell/*.elf
	rm -f usermode/services/*.elf
	rm -f usermode/bin/*.elf
	rm -f usermode/desktop/*.elf

help:
	@echo "ZurichOS Build System"
	@echo ""
	@echo "Targets:"
	@echo "  all      - Build kernel (default)"
	@echo "  iso      - Create bootable ISO"
	@echo "  run      - Run kernel in QEMU"
	@echo "  run-iso  - Run ISO in QEMU"
	@echo "  debug    - Run with GDB debugging"
	@echo "  disasm   - Generate disassembly"
	@echo "  sections - Show ELF sections"
	@echo "  symbols  - Show symbol table"
	@echo "  video-disk - Create the 256 MB FAT32 video disk"
	@echo "  clean    - Remove build artifacts"
	@echo "  help     - Show this help"
	@echo ""
	@echo "Disk Images:"
	@echo "  Place .img files in disks/ folder"
	@echo "  They will be auto-attached as hda, hdb, etc."
