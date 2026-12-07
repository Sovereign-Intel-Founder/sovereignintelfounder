CC ?= gcc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra
PREFIX ?= /usr/local

TARGET = aqv_core
SRC = aqv_core.c

.PHONY: all clean install

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET)

install: $(TARGET)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 0755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)

clean:
	rm -f $(TARGET)
