/* Attori in C (firme e contratti in actor.h, percorso in README.md). */

#include "actor.h"

#include <stdio.h>
#include <stdlib.h>

#define TODO(tappa)                                                            \
  do {                                                                         \
    fprintf(stderr, "TODO tappa %d: %s da implementare\n", tappa, __func__);   \
    abort();                                                                   \
  } while (0)

/* -------------------------------------------------------------------------
 * Tappa 1 — attori, mailbox e il ciclo che consegna i messaggi
 * ------------------------------------------------------------------------- */

/* Tappa 1: definisci qui le due struct. */
struct Actor {
  int todo;
};

struct System {
  int todo;
};

System *system_new(void) {
  TODO(1);
}

Actor *actor_new(System *sys, const char *name, Behavior behavior, void *state, size_t mailbox_capacity) {
  (void)sys, (void)name, (void)behavior, (void)state, (void)mailbox_capacity;
  TODO(1);
}

bool actor_send(Actor *to, Message m) {
  (void)to, (void)m;
  TODO(1);
}

void actor_become(Actor *a, Behavior behavior) {
  (void)a, (void)behavior;
  TODO(1);
}

void *actor_state(const Actor *a) {
  (void)a;
  TODO(1);
}

const char *actor_name(const Actor *a) {
  (void)a;
  TODO(1);
}

size_t actor_pending(const Actor *a) {
  (void)a;
  TODO(1);
}

size_t system_run(System *sys, size_t max_rounds) {
  (void)sys, (void)max_rounds;
  TODO(1);
}

void system_free(System *sys) {
  (void)sys;
  TODO(1);
}
