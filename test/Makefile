CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
LIB = ../components/klm_protocol
INC = -I$(LIB)/include

all: run

test_klm_protocol: $(LIB)/klm_protocol.c test_klm_protocol.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

test_klm_tune: $(LIB)/klm_protocol.c $(LIB)/klm_tune.c $(LIB)/klm_tune_sim.c test_klm_tune.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

test_layout_actions: $(LIB)/klm_protocol.c ../main/layout.c ../main/actions.c test_layout_actions.c
	$(CC) $(CFLAGS) $(INC) -I../main $^ -lm -o $@

run: test_klm_protocol test_klm_tune test_layout_actions
	./test_klm_protocol
	./test_klm_tune
	./test_layout_actions

clean:
	rm -f test_klm_protocol test_klm_tune test_layout_actions

.PHONY: all run clean
