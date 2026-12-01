CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
SRC = ../components/klm_protocol/klm_protocol.c test_klm_protocol.c
INC = -I../components/klm_protocol/include

all: run

test_klm_protocol: $(SRC)
	$(CC) $(CFLAGS) $(INC) $(SRC) -lm -o $@

run: test_klm_protocol
	./test_klm_protocol

clean:
	rm -f test_klm_protocol

.PHONY: all run clean
