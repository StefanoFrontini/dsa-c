
#ifndef FLOW_H
#define FLOW_H

#include <stdint.h>
/*
Tipi di messaggio:

DEMAND - consumatore -> produttore, value: numero di blocchi, block: NULL
DATA - produttore -> consumatore, value: 0, block: Block*
RELAY: produttore -> produttore, value: 3 (numero blocchi per ciclo), block: NULL

START - main -> consumatore, value: 0, block: NULL
NETWORK_READY - main -> produttore, value: numero di blocchi pronti, block:NULL

PAUSE - main -> consumatore, value: (1 suona, 0 pausa), block: NULL
END: produttore -> consumatore, value: 0, block: NULL

*/

enum { DEMAND, DATA, RELAY, START, NETWORK_READY, PAUSE, END };

typedef struct ConsumerState {
  int forwarded, dropped, window;
  Actor *producer;
  Actor *next;
} ConsumerState;

typedef struct ProducerState {
  int forwarded, dropped, list_index, to_send;
  Actor *consumer;
  char list[256];
} ProducerState;

typedef struct {
  uintptr_t got[128];
  int n;
  int stamped;
} Sink;




#endif