
#include "../actor.h"
#include "../flow.h"
#include "test.h"

static int peak = 0;

static Block *create_marked_block(char id) {
  Block *b =
      block_new(4096 + 1); // il primo byte è l'id del blocco (max value 256)
  b->data[0] = id;
  b->len = 1;
  return b;
}
// comportamenti consumatore
static void consumer_playing(Actor *self, const Message *m);

static void consumer_pause(Actor *self, const Message *m) {

  if (m->type == PAUSE) {
    if (m->value == 1) {
      actor_become(self, consumer_playing);
    }
  }
}
static void waiting_block(Actor *self, const Message *m);

static void consumer_idle(Actor *self, const Message *m) {
  ConsumerState *s = actor_state(self);
  if (m->type == START) {
    actor_send(s->producer,
               (Message){.type = DEMAND,
                         .from = self,
                         .value = s->window -
                                  1}); // spazio per un messaggio di controllo
    actor_become(self, waiting_block);
  }
}

static void consumer_end(Actor *self, const Message *m) {
  (void)self;
  (void)m;
}

static void waiting_block(Actor *self, const Message *m) {

  ConsumerState *s = actor_state(self);
  if (m->type == DATA) {
    Block *b = block_retain(m->block);
    actor_send(s->next, (Message){.type = DATA, .from = self, .block = b});
    actor_send(
        s->producer,
        (Message){.type = DEMAND, .from = self, .block = NULL, .value = 1});
    // blocchi richiesti + (blocchi audio nella mailbox + posti controllo) <=
    // capacità mailbox
    CHECK(1 + actor_pending(self) <= actor_capacity(self),
          "l'invariante: blocchi richiesti + blocchi mailbox + posti controllo "
          "<= capacità");
  } else if (m->type == END) {
    actor_become(self, consumer_end);
  }
}

static void consumer_playing(Actor *self, const Message *m) {

  ConsumerState *s = actor_state(self);
  if (m->type == PAUSE) {
    if (m->value == 0) {
      actor_become(self, consumer_pause);
    }
  } else if (m->type == DATA) {

    Block *b = block_retain(m->block);
    actor_send(s->next, (Message){.type = DATA, .from = self, .block = b});
  }
}
// comportamenti Uscita
static void sink(Actor *self, const Message *m) {
  Sink *s = actor_state(self);
  if (m->block == NULL) return;
  if (s->n < 128) s->got[s->n++] = (uintptr_t)m->block;
}

// comportamenti produttore
static void producer_end(Actor *self, const Message *m) {
  (void)self;
  (void)m;
}

static void waiting_demand(Actor *self, const Message *m) {
  ProducerState *s = actor_state(self);

  if (m->type == DEMAND) {

    for (int i = 0; i < m->value; i++) {

      char next = s->list_index + 1;
      Block *b = create_marked_block(next);
      if (!actor_send(
              s->consumer,
              (Message){.type = DATA, .from = self, .value = 0, .block = b})) {
        block_release(b);
        s->dropped++;
      } else {
        s->list[s->list_index] = next;
        s->forwarded++;
      }
      s->list_index++;

      if ((int)block_live() > peak) peak = (int)block_live();
      ConsumerState *cs = actor_state(s->consumer);
      CHECK(peak <= cs->window, "il picco è <= di W durante l'esecuzione");
      if (s->forwarded + s->dropped == 100) {
        actor_send(
            s->consumer,
            (Message){.from = self, .type = END, .value = 0, .block = NULL});
        actor_become(self, producer_end);
        break;
      }
    }
  }
}

/* invia m->value blocchi a ciclo. Si ferma raggiunti i 100 blocchi creati.*/
static void relay(Actor *self, const Message *m) {
  ProducerState *s = actor_state(self);
  if (m->type == RELAY) {

    for (int i = 0; i < m->value; i++) {
      char next = s->list_index + 1;
      Block *b = create_marked_block(next);
      if (!actor_send(
              s->consumer,
              (Message){.type = DATA, .from = self, .value = 0, .block = b})) {
        block_release(b);
        s->dropped++;
      } else {
        s->list[s->list_index] = next;
        s->forwarded++;
      }
      s->list_index++;
      if (s->forwarded + s->dropped == 100) break;
    }
    if (s->forwarded + s->dropped < 100) {
      actor_send(self, (Message){.type = RELAY, .from = self, .value = 3});
    }
  }
}

static void tutto_push(void) {
  System *sys = system_new();
  ConsumerState cs = {0};
  ProducerState ps = {0};
  Sink s = {0};
  Actor *p = actor_new(sys, "producer", relay, &ps, 4);
  Actor *c = actor_new(sys, "consumer", consumer_playing, &cs, 4);
  Actor *u = actor_new(sys, "uscita", sink, &s, 4);
  ps.consumer = c;
  cs.producer = p;
  cs.next = u;
  actor_send(p, (Message){.type = RELAY, .value = 3});
  system_run(sys, 150);
  CHECK_EQ(ps.dropped + ps.forwarded, 100, "sono stati creati 100 messaggi");
  CHECK_VALUES(ps.list, 100, "100 blocchi creati, 37 blocchi ricevuti", 1, 2, 3,
               4, 5, 0, 7, 0, 0, 10, 0, 0, 13, 0, 0, 16, 0, 0, 19, 0, 0, 22, 0,
               0, 25, 0, 0, 28, 0, 0, 31, 0, 0, 34, 0, 0, 37, 0, 0, 40, 0, 0,
               43, 0, 0, 46, 0, 0, 49, 0, 0, 52, 0, 0, 55, 0, 0, 58, 0, 0, 61,
               0, 0, 64, 0, 0, 67, 0, 0, 70, 0, 0, 73, 0, 0, 76, 0, 0, 79, 0, 0,
               82, 0, 0, 85, 0, 0, 88, 0, 0, 91, 0, 0, 94, 0, 0, 97, 0, 0, 100);

  CHECK_EQ(block_live(), 0, "nessun blocco vivo");
  system_free(sys);
}

static void la_demand(void) {
  System *sys = system_new();
  ConsumerState cs = {0, .window = 4};
  ProducerState ps = {0};
  Sink s = {0};
  Actor *c = actor_new(sys, "consumer", consumer_idle, &cs, 4);
  Actor *p = actor_new(sys, "producer", waiting_demand, &ps, 4);
  Actor *u = actor_new(sys, "uscita", sink, &s, 4);
  ps.consumer = c;
  cs.producer = p;
  cs.next = u;
  actor_send(c, (Message){.type = START});
  system_run(sys, 150);

  CHECK_EQ(ps.dropped + ps.forwarded, 100, "sono stati creati 100 messaggi");

  CHECK_VALUES(
      ps.list, 100, "50 blocchi creati, 50 blocchi ricevuti con id progressivo",
      1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
      22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
      40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57,
      58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75,
      76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93,
      94, 95, 96, 97, 98, 99, 100);
  CHECK_EQ(block_live(), 0, "nessun blocco vivo");
  system_free(sys);
}

int main(void) {
  printf("tappa 3 · Push, pull e demand\n");
  RUN(tutto_push, "il produttore va da solo");
  RUN(la_demand, "il consumatore ha una finestra W");
  return test_summary("tappa 3");
}
