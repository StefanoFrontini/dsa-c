/* Tappa 5 — un'arena: un allocatore che dà memoria a pezzi da blocchi grandi e
 * la libera tutta insieme. I corpi sono in arena.c e li scrivi tu (README.md). */

#ifndef ARENA_H
#define ARENA_H

#include <stddef.h>

/* Opaca: la struct la definisci tu in arena.c. Chi usa l'arena vede solo un
 * puntatore, come FILE in stdio.h. */
typedef struct Arena Arena;

/* Un'arena vuota che chiede memoria a malloc a blocchi di (almeno) block_size
 * byte. Non alloca ancora nessun blocco. */
Arena *arena_new(size_t block_size);

/* size byte nuovi, allineati per qualsiasi tipo come quelli di malloc
 * (_Alignof(max_align_t)). Di solito costa un'addizione: si prende il pezzo
 * successivo del blocco corrente. Se non ci sta, un blocco nuovo; una richiesta
 * più grande di block_size ha un blocco tutto suo. Niente si libera da solo. */
void *arena_alloc(Arena *a, size_t size);

/* Libera tutti i blocchi e l'arena. Dopo, ogni puntatore restituito da
 * arena_alloc è pendente. */
void arena_free(Arena *a);

/* Byte dati con arena_alloc finora, ognuno arrotondato all'allineamento. */
size_t arena_used(const Arena *a);

/* Quanti blocchi ha chiesto a malloc finora. */
size_t arena_blocks(const Arena *a);

#endif
