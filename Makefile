CC ?= gcc
APP ?= ubuntu-system-health
CFLAGS += -std=c11 -O2 -Wall -Wextra $(shell pkg-config --cflags gtk+-3.0)
LDLIBS += $(shell pkg-config --libs gtk+-3.0) -ldl

.PHONY: all clean
all: $(APP)

$(APP): main.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDFLAGS) $(LDLIBS) -o $@

clean:
	rm -f $(APP)
