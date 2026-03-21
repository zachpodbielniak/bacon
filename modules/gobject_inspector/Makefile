MODULE_NAME := gobject_inspector
MODULE_SRC  := bacon-gobject-inspector-module.c

CC      ?= gcc
GI_CFLAGS  := $(shell pkg-config --cflags girepository-2.0 2>/dev/null)
GI_LDFLAGS := $(shell pkg-config --libs girepository-2.0 2>/dev/null)

.PHONY: all
all: $(OUTDIR)/$(MODULE_NAME).so

$(OUTDIR)/$(MODULE_NAME).so: $(MODULE_SRC)
	$(CC) $(CFLAGS) $(GI_CFLAGS) -o $@ $^ $(LDFLAGS) $(GI_LDFLAGS)
