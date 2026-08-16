#
# Makefile - POSIX IPC Local Job Scheduler
# Author: Toan Tran
# Version: 1.0.0
#
# Targets:
#   all         - Build the scheduler daemon and client (release)
#   debug       - Build with debug flags and no optimization
#   release     - Build with optimization (default)
#   install     - Install binaries to /usr/local/bin
#   uninstall   - Remove binaries from /usr/local/bin
#   clean       - Remove build artifacts
#   dist        - Create source tarball
#

# ===================================================================
# Configuration
# ===================================================================

CC       := gcc
CFLAGS   := -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 \
            -Wconversion -Wstrict-prototypes -Wold-style-definition \
            -D_POSIX_C_SOURCE=200112L
LDLIBS   := -lrt -lm

# Version
VERSION  := $(shell cat VERSION 2>/dev/null || echo "1.0.0")

# Directories
SRCDIR   := src
BUILDDIR := build

# Sources and targets
SRCS     := $(SRCDIR)/sender.c $(SRCDIR)/receiver.c
OBJS     := $(SRCDIR)/log.o $(SRCDIR)/crc32.o
TARGETS  := jobctl jobd

# Installation prefix
PREFIX   := /usr/local
BINDIR   := $(PREFIX)/bin

# ===================================================================
# Flags per build type
# ===================================================================

# Release (default)
CFLAGS_RELEASE := -O2 -DNDEBUG -D_FORTIFY_SOURCE=2

# Debug
CFLAGS_DEBUG   := -O0 -g -DDEBUG -fstack-protector-all -fsanitize=address
LDFLAGS_DEBUG  := -fsanitize=address

# ===================================================================
# Build Rules
# ===================================================================

.PHONY: all debug release install uninstall clean dist

# Default target
all: CFLAGS += $(CFLAGS_RELEASE)
all: $(TARGETS)

# Debug target
debug: CFLAGS += $(CFLAGS_DEBUG)
debug: LDFLAGS += $(LDFLAGS_DEBUG)
debug: $(TARGETS)

# Release target (explicit)
release: CFLAGS += $(CFLAGS_RELEASE)
release: $(TARGETS)

# ===================================================================
# Object file compilation
# ===================================================================

$(SRCDIR)/%.o: $(SRCDIR)/%.c $(SRCDIR)/msg.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRCDIR)/log.o: $(SRCDIR)/log.c $(SRCDIR)/log.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRCDIR)/crc32.o: $(SRCDIR)/crc32.c $(SRCDIR)/crc32.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRCDIR)/ipc_utils.o: $(SRCDIR)/ipc_utils.c $(SRCDIR)/ipc_utils.h $(SRCDIR)/log.h $(SRCDIR)/msg.h
	$(CC) $(CFLAGS) -c $< -o $@

# ===================================================================
# Binary linking
# ===================================================================

jobctl: $(SRCDIR)/sender.o $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(LDLIBS)

jobd: $(SRCDIR)/receiver.o $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(LDLIBS)

# ===================================================================
# Installation
# ===================================================================

install: $(TARGETS)
	@echo "Installing to $(DESTDIR)$(BINDIR)..."
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 jobctl $(DESTDIR)$(BINDIR)/jobctl
	install -m 755 jobd $(DESTDIR)$(BINDIR)/jobd
	@echo "Installed: $(DESTDIR)$(BINDIR)/jobctl, $(DESTDIR)$(BINDIR)/jobd"

uninstall:
	@echo "Removing from $(DESTDIR)$(BINDIR)..."
	rm -f $(DESTDIR)$(BINDIR)/jobctl
	rm -f $(DESTDIR)$(BINDIR)/jobd
	@echo "Uninstalled successfully"

# ===================================================================
# Cleanup
# ===================================================================

clean:
	$(RM) $(TARGETS)
	$(RM) $(SRCDIR)/*.o
	$(RM) -r $(BUILDDIR)
	@echo "Cleanup complete"

# ===================================================================
# Distribution
# ===================================================================

dist:
	@echo "Creating distribution tarball..."
	$(eval DISTDIR := posix-ipc-$(VERSION))
	$(eval DISTFILE := $(DISTDIR).tar.gz)
	mkdir -p /tmp/$(DISTDIR)
	cp -r Makefile VERSION README.md TODO.md src /tmp/$(DISTDIR)/
	cd /tmp && tar czf $(DISTFILE) $(DISTDIR)
	mv /tmp/$(DISTFILE) .
	rm -rf /tmp/$(DISTDIR)
	@echo "Created $(DISTFILE)"

# ===================================================================
# Help
# ===================================================================

help:
	@echo "POSIX IPC Local Job Scheduler - Makefile"
	@echo ""
	@echo "Targets:"
	@echo "  all       - Build jobd and jobctl (release mode, default)"
	@echo "  debug     - Build with debug flags and sanitizers"
	@echo "  release   - Build with optimization flags"
	@echo "  install   - Install to $(DESTDIR)$(BINDIR) as jobd, jobctl"
	@echo "  uninstall - Remove installed scheduler commands"
	@echo "  clean     - Remove build artifacts"
	@echo "  dist      - Create source tarball"
	@echo "  help      - Show this message"
	@echo ""
	@echo "Variables:"
	@echo "  CC=$(CC)  CFLAGS=$(CFLAGS)  LDLIBS=$(LDLIBS)"
	@echo "  DESTDIR=$(DESTDIR)  PREFIX=$(PREFIX)"
