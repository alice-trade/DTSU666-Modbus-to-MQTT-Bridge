CC ?= gcc
CFLAGS ?= -Wall -Wextra -O2 -D_GNU_SOURCE
LDFLAGS ?=

MODBUS_CFLAGS ?= $(shell pkg-config --cflags libmodbus 2>/dev/null || echo "-I/usr/include/modbus")
MODBUS_LIBS ?= $(shell pkg-config --libs libmodbus 2>/dev/null || echo "-lmodbus")
MQTT_LIBS ?= -lpaho-mqtt3c

TARGET = meter
SRCS = meter.c
OBJS = $(SRCS:.c=.o)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS) $(MODBUS_LIBS) $(MQTT_LIBS)

%.o: %.c
	$(CC) $(CFLAGS) $(MODBUS_CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)
