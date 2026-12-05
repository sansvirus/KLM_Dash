CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
LIB = ../components/klm_protocol
INC = -I$(LIB)/include

all: run

test_klm_protocol: $(LIB)/klm_protocol.c test_klm_protocol.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

test_layout_actions: $(LIB)/klm_protocol.c ../main/layout.c ../main/actions.c ../main/lang.c test_layout_actions.c
	$(CC) $(CFLAGS) $(INC) -I../main $^ -lm -o $@

test_settings: $(LIB)/klm_protocol.c ../main/layout.c ../main/actions.c ../main/lang.c ../main/channels.c ../main/settings.c test_settings.c
	$(CC) $(CFLAGS) $(INC) -I../main -Istubs $^ -lm -o $@

test_pclink: $(LIB)/klm_protocol.c ../components/klm_pclink/klm_pclink.c ../main/layout.c ../main/actions.c ../main/lang.c ../main/channels.c ../main/settings.c ../main/pc_link_server.c test_pclink.c
	$(CC) $(CFLAGS) $(INC) -I../components/klm_pclink/include -I../main -Istubs $^ -lm -o $@

run: test_klm_protocol test_layout_actions test_settings test_pclink
test_speeduino: $(LIB)/klm_protocol.c $(LIB)/speeduino_can.c test_speeduino.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

test_lang: $(LIB)/klm_protocol.c ../main/actions.c ../main/lang.c ../main/channels.c test_lang.c
	$(CC) $(CFLAGS) $(INC) -I../main $^ -lm -o $@

test_epic_can: $(LIB)/klm_protocol.c $(LIB)/epic_can.c test_epic_can.c
	$(CC) $(CFLAGS) $(INC) $^ -lm -o $@

run: test_klm_protocol test_layout_actions test_settings test_speeduino test_lang test_epic_can
	./test_epic_can
	./test_lang
	./test_speeduino
	./test_klm_protocol
	./test_layout_actions
	./test_settings
	./test_pclink

clean:
	rm -f test_klm_protocol test_layout_actions test_settings test_pclink
	rm -f test_klm_protocol test_layout_actions test_settings test_speeduino test_lang test_epic_can

.PHONY: all run clean
