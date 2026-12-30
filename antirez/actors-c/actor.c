/* Attori in C (firme e contratti in actor.h, percorso in README.md). */

#include "actor.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#define TODO(tappa)                                                            \
  do {                                                                         \
    fprintf(stderr, "TODO tappa %d: %s da implementare\n", tappa, __func__);   \
    abort();                                                                   \
  } while (0)

static size_t live_blocks = 0;

/*  Allocation wrappers */

static void *xmalloc(size_t size) {
  void *ptr = malloc(size);
  if (ptr == NULL) {
    fprintf(stderr, "Out of memory allocation %zu bytes\n", size);
    exit(1);
  }
  return ptr;
}

static void *block_malloc(size_t size) {
  void *ptr = xmalloc(size);
  live_blocks++;
  return ptr;
}

static void *xrealloc(void *p, size_t new_size) {
  void *ptr = realloc(p, new_size);
  if (ptr == NULL) {
    fprintf(stderr, "Out of memory allocation %zu bytes\n", new_size);
    exit(1);
  }
  return ptr;
}

/* -------------------------------------------------------------------------
 * Tappa 1 — attori, mailbox e il ciclo che consegna i messaggi
 * ------------------------------------------------------------------------- */

/* Tappa 1: definisci qui le due struct. */
struct Actor {
  const char *name;
  Behavior behavior;
  void *state;
  size_t mailbox_capacity;
  Message *mailbox_array;
  size_t mailbox_head;
  size_t mailbox_tail;
  size_t mailbox_len;
};

struct System {
  Actor **array;
  size_t len;
};

System *system_new(void) {
  System *sys = xmalloc(sizeof(System));
  sys->array = NULL;
  sys->len = 0;
  return sys;
}

static void actor_push(System *sys, Actor *a) {
  sys->array = xrealloc(sys->array, sizeof(Actor *) * (sys->len + 1));
  sys->array[sys->len] = a;
  sys->len++;
}

Actor *actor_new(System *sys, const char *name, Behavior behavior, void *state,
                 size_t mailbox_capacity) {
  assert(mailbox_capacity >= 1);
  Actor *a = xmalloc(sizeof(Actor));
  a->name = name;
  a->behavior = behavior;
  a->state = state;
  a->mailbox_capacity = mailbox_capacity;
  a->mailbox_array = xmalloc(sizeof(Message) * mailbox_capacity);
  a->mailbox_head = 0;
  a->mailbox_tail = 0;
  a->mailbox_len = 0;
  // ownership passa a system
  actor_push(sys, a);
  return a;
}

static void message_enqueue(Actor *a, Message m) {
  a->mailbox_array[a->mailbox_tail] = m;
  if (a->mailbox_tail < a->mailbox_capacity - 1) {
    a->mailbox_tail++;
  } else {
    a->mailbox_tail = 0;
  }
  a->mailbox_len++;
}

static Message message_dequeue(Actor *a) {
  Message m = a->mailbox_array[a->mailbox_head];

  if (a->mailbox_head < a->mailbox_capacity - 1) {
    a->mailbox_head++;
  } else {
    a->mailbox_head = 0;
  }
  a->mailbox_len--;
  return m;
}

bool actor_send(Actor *to, Message m) {
  if (to->mailbox_len == to->mailbox_capacity) return false;
  message_enqueue(to, m);
  return true;
}

void actor_become(Actor *a, Behavior behavior) {
  a->behavior = behavior;
}

void *actor_state(const Actor *a) {
  return a->state;
}

const char *actor_name(const Actor *a) {
  return a->name;
}

size_t actor_pending(const Actor *a) {
  return a->mailbox_len;
}

size_t actor_capacity(const Actor *a){
  return a->mailbox_capacity;
}

size_t system_run(System *sys, size_t max_rounds) {
  bool is_running = true;
  size_t rounds = 0;
  size_t messages = 0;
  while (is_running && rounds < max_rounds) {
    is_running = false;
    for (size_t i = 0; i < sys->len; i++) {
      Actor *a = sys->array[i];
      if (a->mailbox_len > 0) {
        is_running = true;
        Message m = message_dequeue(a);
        a->behavior(a, &m);
        block_release(m.block);
        messages++;
      }
    }
    rounds++;
  }
  return messages;
}

void system_free(System *sys) {
  for (size_t i = 0; i < sys->len; i++) {
    Actor *a = sys->array[i];
    for (size_t j = 0; j < a->mailbox_len; j++) {
      Message m =
          a->mailbox_array[((a->mailbox_head + j) % a->mailbox_capacity)];
      block_release(m.block);
    }
    free(a->mailbox_array);
    free(a);
  }
  free(sys->array);
  free(sys);
}

/* -------------------------------------------------------------------------
 * Tappa 2 — blocchi che passano di mano
 * ------------------------------------------------------------------------- */

/* Tappa 2: oltre a queste quattro funzioni, cambiano system_run (il
 * riferimento del messaggio consegnato) e system_free (i blocchi rimasti nelle
 * mailbox). Leggi le regole in actor.h. */

Block *block_new(size_t size) {
  assert(size >= 1);
  if (SIZE_MAX - size < sizeof(Block)) return NULL;
  Block *b = block_malloc(sizeof(Block) + size);
  b->len = 0;
  b->refcount = 1;
  b->size = size;
  return b;
}

Block *block_retain(Block *b) {
  if(b == NULL) return NULL;
  b->refcount++;
  return b;
}

void block_release(Block *b) {
  if (b == NULL) return;
  if (b->refcount > 1) {
    b->refcount--;
  } else {
    free(b);
    live_blocks--;
  }
}

size_t block_live(void) {
  return live_blocks;
}
