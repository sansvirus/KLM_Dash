CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
LIB = ../components/klm_protocol
INC = -I$(LIB)/include

all: run

test_klm_protocol: $(LIB)/klm_protocol.c test_klm_protocol.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

test_layout_actions: $(LIB)/klm_protocol.c ../main/layout.c ../main/actions.c test_layout_actions.c
	$(CC) $(CFLAGS) $(INC) -I../main $^ -lm -o $@

test_settings: $(LIB)/klm_protocol.c ../main/layout.c ../main/actions.c ../main/channels.c ../main/settings.c test_settings.c
	$(CC) $(CFLAGS) $(INC) -I../main -Istubs $^ -lm -o $@

test_speeduino: $(LIB)/klm_protocol.c $(LIB)/speeduino_can.c test_speeduino.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

run: test_klm_protocol test_layout_actions test_settings test_speeduino
	./test_speeduino
	./test_klm_protocol
	./test_layout_actions
	./test_settings

clean:
	rm -f test_klm_protocol test_layout_actions test_settings test_speeduino

.PHONY: all run clean
