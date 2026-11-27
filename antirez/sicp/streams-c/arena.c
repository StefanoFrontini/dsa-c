/* Tappa 5 — un'arena (firme e contratti in arena.h, percorso in README.md). */

#include "arena.h"

#include <stdio.h>
#include <stdlib.h>

#define TODO(tappa)                                                            \
  do {                                                                         \
    fprintf(stderr, "TODO tappa %d: %s da implementare\n", tappa, __func__);   \
    abort();                                                                   \
  } while (0)

static void *xmalloc(size_t size) {
  void *ptr = malloc(size);
  if (ptr == NULL) {
    fprintf(stderr, "Out of memory allocation %zu bytes\n", size);
    exit(1);
  }
  return ptr;
}

/* Tappa 5: definisci qui struct Arena (e i blocchi). */
typedef struct Block Block;

struct Block {
  size_t size;
  size_t used;
  Block *next; // linked list
  max_align_t data[];
};

struct Arena {
  size_t len;
  size_t block_size;
  size_t used;
  Block *next;
};

Arena *arena_new(size_t block_size) {
  Arena *a = xmalloc(sizeof(Arena));
  a->block_size = block_size;
  a->len = 0;
  a->used = 0;
  a->next = NULL;
  return a;
}

static size_t round_size(size_t x) {
  size_t align = _Alignof(max_align_t);
  return (x + align - 1) & ~(align - 1);
}

// static size_t round_size(size_t x) {
//   size_t align = _Alignof(max_align_t);
//   size_t mod = x % align;
//   if (mod == 0) return x;
//   size_t division = x / align;
//   return align * (division + 1);
// }

void *arena_alloc(Arena *a, size_t size) {
  size_t rounded = round_size(size); // pezzo
  Block *current = a->next;

  size_t b_size = rounded > a->block_size ? rounded : a->block_size;

  if (current == NULL || current->used + rounded > current->size) {
    Block *b = xmalloc(sizeof(Block) + b_size);
    b->size = b_size;
    b->next = current;
    b->used = rounded;
    a->len++;
    a->used += rounded;
    a->next = b;
    return b->data;
  } else {
    size_t used = current->used;
    current->used += rounded;
    a->used += rounded;
    return (char *)current->data + used;
  }
}

void arena_free(Arena *a) {
  Block *current = a->next;
  while (current != NULL) {
    Block *next = current->next;
    free(current);
    current = next;
  }
  free(a);
}

size_t arena_used(const Arena *a) {
  return a->used;
}

size_t arena_blocks(const Arena *a) {
  return a->len;
}
