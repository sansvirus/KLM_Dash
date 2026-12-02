CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
LIB = ../components/klm_protocol
INC = -I$(LIB)/include

all: run

test_klm_protocol: $(LIB)/klm_protocol.c test_klm_protocol.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

test_klm_tune: $(LIB)/klm_protocol.c $(LIB)/klm_tune.c $(LIB)/klm_tune_sim.c test_klm_tune.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

run: test_klm_protocol test_klm_tune
	./test_klm_protocol
	./test_klm_tune

clean:
	rm -f test_klm_protocol test_klm_tune

.PHONY: all run clean
