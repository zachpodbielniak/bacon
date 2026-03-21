MODULE_NAME := http_client
MODULE_SRC  := bacon-http-client-module.c

CC      ?= gcc
SOUP_CFLAGS := $(shell pkg-config --cflags libsoup-3.0 json-glib-1.0 2>/dev/null)
SOUP_LDFLAGS := $(shell pkg-config --libs libsoup-3.0 json-glib-1.0 2>/dev/null)

.PHONY: all
all: $(OUTDIR)/$(MODULE_NAME).so

$(OUTDIR)/$(MODULE_NAME).so: $(MODULE_SRC)
	$(CC) $(CFLAGS) $(SOUP_CFLAGS) -o $@ $^ $(LDFLAGS) $(SOUP_LDFLAGS)
