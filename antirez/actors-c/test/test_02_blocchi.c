// Tappa 2 — blocchi che passano di mano.
#include "../actor.h"
#include "test.h"

#include <stdint.h>

enum { DATA, TICK };

/* Un blocco pieno: size byte che partono da seed. */
static Block *filled(size_t size, unsigned char seed) {
  Block *b = block_new(size);
  for (size_t i = 0; i < size; i++) b->data[i] = (unsigned char)(seed + i);
  b->len = size;
  return b;
}

static long checksum(const Block *b) {
  long s = 0;
  for (size_t i = 0; i < b->len; i++) s += b->data[i];
  return s;
}

/* ---------------------------------------------------------------- il blocco da solo */

static void un_blocco_nuovo(void) {
  CHECK_EQ(block_live(), 0, "all'inizio nessun blocco");
  Block *b = block_new(4096);
  CHECK(b != NULL, "block_new restituisce un blocco");
  CHECK_EQ(b->size, 4096, "size è quello chiesto");
  CHECK_EQ(b->len, 0, "nessun byte valido: lo riempie chi lo usa");
  CHECK_EQ(b->refcount, 1, "un solo proprietario: chi l'ha creato");
  CHECK_EQ(block_live(), 1, "un blocco vivo");
  memset(b->data, 0xAB, b->size); /* AddressSanitizer: heap-buffer-overflow se l'allocazione non contiene i dati */
  b->len = b->size;
  CHECK_EQ(b->data[4095], 0xAB, "tutti i 4096 byte sono del blocco");
  block_release(b);
  CHECK_EQ(block_live(), 0, "rilasciato l'unico riferimento, il blocco non c'è più");
  block_release(NULL); /* un messaggio senza blocco: non fa niente */
}

static void retain_e_release(void) {
  Block *b = block_new(16);
  Block *mine = block_retain(b);
  CHECK(mine == b, "block_retain restituisce lo stesso blocco: si contano i proprietari, non si copia");
  CHECK_EQ(b->refcount, 2, "due proprietari");
  block_release(mine);
  CHECK_EQ(b->refcount, 1, "ne resta uno");
  CHECK_EQ(block_live(), 1, "finché resta un proprietario il blocco è vivo");
  b->data[0] = 7; /* AddressSanitizer: heap-use-after-free se il primo release l'ha già liberato */
  block_release(b);
  CHECK_EQ(block_live(), 0, "l'ultimo proprietario lo libera");
}

/* ---------------------------------------------------------------- inviare, ricevere, tenere */

typedef struct {
  uintptr_t seen[16]; /* gli indirizzi ricevuti (come numeri: dopo il rilascio non si seguono) */
  long sums[16];
  size_t refs[16]; /* il refcount mentre il comportamento gira */
  int n;
  int without; /* messaggi senza blocco */
} Inbox;

static void reader(Actor *self, const Message *m) {
  Inbox *in = actor_state(self);
  if (m->block == NULL) {
    in->without++;
    return;
  }
  if (in->n < 16) {
    in->seen[in->n] = (uintptr_t)m->block;
    in->sums[in->n] = checksum(m->block); /* AddressSanitizer: heap-use-after-free se il blocco è già stato liberato */
    in->refs[in->n] = m->block->refcount;
    in->n++;
  }
}

static void passa_senza_copia(void) {
  System *sys = system_new();
  Inbox in = {0};
  Actor *r = actor_new(sys, "lettore", reader, &in, 4);
  Block *b = filled(4096, 1);
  long sum = checksum(b);
  uintptr_t addr = (uintptr_t)b;
  CHECK(actor_send(r, (Message){.type = DATA, .block = b}), "c'è posto");
  b = NULL; /* da qui il riferimento è del messaggio: il mittente non lo usa più */
  actor_send(r, (Message){.type = TICK});
  CHECK_EQ(block_live(), 1, "il blocco aspetta nella mailbox");
  CHECK_EQ(system_run(sys, 100), 2, "due messaggi, uno con il blocco e uno senza");
  CHECK(in.n == 1 && in.seen[0] == addr, "arriva lo stesso blocco: viaggia il puntatore, non i 4096 byte");
  CHECK_EQ(in.sums[0], sum, "con i suoi dati");
  CHECK_EQ(in.refs[0], 1, "durante la consegna c'è un solo riferimento, quello del messaggio");
  CHECK_EQ(in.without, 1, "i messaggi senza blocco funzionano come nella tappa 1");
  CHECK_EQ(block_live(), 0, "il comportamento è tornato: system_run ha rilasciato il riferimento del messaggio");
  system_free(sys);
}

typedef struct {
  Block *kept;
} Keeper;

static void keeper(Actor *self, const Message *m) {
  Keeper *k = actor_state(self);
  if (m->block != NULL && k->kept == NULL) k->kept = block_retain(m->block);
}

static void chi_lo_tiene_fa_retain(void) {
  System *sys = system_new();
  Keeper k = {NULL};
  Actor *a = actor_new(sys, "custode", keeper, &k, 4);
  Block *b = filled(64, 3);
  long sum = checksum(b);
  actor_send(a, (Message){.type = DATA, .block = b});
  system_run(sys, 100);
  CHECK_EQ(block_live(), 1, "il blocco tenuto con block_retain sopravvive al messaggio");
  CHECK(k.kept != NULL && k.kept->refcount == 1, "ora l'unico proprietario è lo stato dell'attore");
  CHECK_EQ(checksum(k.kept), sum, "e i dati sono intatti"); /* AddressSanitizer: heap-use-after-free se è stato liberato */
  block_release(k.kept);
  CHECK_EQ(block_live(), 0, "rilasciato dallo stato, il blocco non c'è più");
  system_free(sys);
}

static void rifiutato_resta_al_mittente(void) {
  System *sys = system_new();
  Inbox in = {0};
  Actor *r = actor_new(sys, "lettore", reader, &in, 1);
  Block *a = filled(32, 1), *b = filled(32, 2);
  CHECK(actor_send(r, (Message){.type = DATA, .block = a}), "il primo entra");
  CHECK(!actor_send(r, (Message){.type = DATA, .block = b}), "mailbox piena: il secondo viene rifiutato");
  CHECK_EQ(b->refcount, 1, "il blocco rifiutato è ancora del mittente, con il suo riferimento"); /* ASan se è stato liberato */
  CHECK_EQ(block_live(), 2, "due blocchi vivi: uno nella mailbox, uno al mittente");
  system_run(sys, 100);
  CHECK(actor_send(r, (Message){.type = DATA, .block = b}), "svuotata la mailbox, il mittente riprova con lo stesso blocco");
  system_run(sys, 100);
  CHECK_EQ(in.n, 2, "arrivano tutti e due");
  CHECK_EQ(block_live(), 0, "e vengono rilasciati dopo la consegna");
  system_free(sys);
}

/* ---------------------------------------------------------------- inoltrare: una catena */

typedef struct {
  Actor *next;
  int forwarded, dropped;
} Filter;

/* Scrive nel blocco (ha un solo proprietario: si può) e lo passa avanti. */
static void filter(Actor *self, const Message *m) {
  Filter *f = actor_state(self);
  if (m->block == NULL) return;
  m->block->data[0] = 0xEE;
  Block *b = block_retain(m->block);
  if (actor_send(f->next, (Message){.type = DATA, .from = self, .block = b})) f->forwarded++;
  else {
    block_release(b);
    f->dropped++;
  }
}

typedef struct {
  uintptr_t got[128];
  int n;
  int stamped;
} Sink;

static void sink(Actor *self, const Message *m) {
  Sink *s = actor_state(self);
  if (m->block == NULL) return;
  if (s->n < 128) s->got[s->n++] = (uintptr_t)m->block;
  if (m->block->len == 4096 && m->block->data[0] == 0xEE) s->stamped++;
}

static void una_catena_senza_copie(void) {
  System *sys = system_new();
  Filter f = {0};
  Sink s = {0};
  Actor *fa = actor_new(sys, "filtro", filter, &f, 2);
  f.next = actor_new(sys, "uscita", sink, &s, 2);
  uintptr_t sent[100];
  size_t peak = 0;
  Block *pending = NULL;
  for (int i = 0; i < 100;) {
    if (pending == NULL) pending = filled(4096, (unsigned char)i);
    if (actor_send(fa, (Message){.type = DATA, .block = pending})) {
      sent[i++] = (uintptr_t)pending;
      pending = NULL;
    } else {
      system_run(sys, 1); /* piena: il blocco resta nostro; un giro, poi si riprova con lo stesso blocco */
    }
    if (block_live() > peak) peak = block_live();
  }
  system_run(sys, 100);
  CHECK_EQ(s.n, 100, "all'uscita arrivano 100 blocchi");
  int same = 0;
  for (int i = 0; i < 100 && i < s.n; i++) same += sent[i] == s.got[i];
  CHECK_EQ(same, 100, "gli stessi blocchi, nello stesso ordine: nessuno è stato copiato");
  CHECK_EQ(s.stamped, 100, "l'uscita vede quello che il filtro ha scritto nel blocco");
  CHECK_EQ(f.dropped, 0, "il filtro non ha perso niente");
  CHECK_EQ(block_live(), 0, "alla fine nessun blocco vivo");
  CHECK(peak <= 5, "mai più di 5 blocchi vivi: 2 per mailbox più quello che aspetta di entrare");
  system_free(sys);
}

/* ---------------------------------------------------------------- rispondere a se stesso */

typedef struct {
  int steps;
  int wrong;
} Relay;

/* A ogni messaggio crea un blocco nuovo e lo manda a se stesso; il blocco porta lo stesso numero del messaggio. */
static void relay(Actor *self, const Message *m) {
  Relay *r = actor_state(self);
  r->steps++;
  if (m->block == NULL || m->block->data[0] != (unsigned char)m->value) r->wrong++; /* ASan se il blocco è già stato liberato */
  if (m->value > 0) {
    Block *b = block_new(8);
    b->data[0] = (unsigned char)(m->value - 1);
    b->len = 1;
    if (!actor_send(self, (Message){.type = TICK, .from = self, .value = m->value - 1, .block = b})) {
      block_release(b);
      r->wrong += 100;
    }
  }
}

static void rispondere_a_se_stesso(void) {
  System *sys = system_new();
  Relay r = {0, 0};
  Actor *a = actor_new(sys, "staffetta", relay, &r, 1);
  Block *b = block_new(8);
  b->data[0] = 9;
  b->len = 1;
  actor_send(a, (Message){.type = TICK, .value = 9, .block = b});
  CHECK_EQ(system_run(sys, 100), 10, "dieci messaggi, con una mailbox da un posto");
  CHECK_EQ(r.wrong, 0, "ogni messaggio arriva con il suo blocco");
  CHECK_EQ(block_live(), 0, "system_run ha rilasciato il blocco del messaggio consegnato, non quello appena inviato");
  system_free(sys);
}

/* ---------------------------------------------------------------- system_free */

static void system_free_rilascia_i_rimasti(void) {
  System *sys = system_new();
  Inbox in = {0}, other = {0};
  Actor *r = actor_new(sys, "lettore", reader, &in, 4);
  Actor *o = actor_new(sys, "altro", reader, &other, 4);
  for (unsigned char i = 0; i < 3; i++) actor_send(r, (Message){.type = DATA, .block = filled(16, i)});
  system_run(sys, 2); /* il lettore ne riceve due: il più vecchio adesso è il terzo */
  actor_send(r, (Message){.type = DATA, .block = filled(16, 9)});
  actor_send(r, (Message){.type = TICK});
  actor_send(o, (Message){.type = DATA, .block = filled(16, 7)});
  CHECK_EQ(in.n, 2, "due consegnati");
  CHECK_EQ(block_live(), 3, "tre blocchi aspettano: due nella mailbox del lettore, uno in quella dell'altro");
  system_free(sys);
  CHECK_EQ(block_live(), 0, "system_free ha rilasciato i blocchi rimasti, partendo dal più vecchio di ogni mailbox");
}

/* ---------------------------------------------------------------- un blocco, due lettori */

static void un_blocco_due_lettori(void) {
  System *sys = system_new();
  Inbox a = {0}, b = {0};
  Actor *ra = actor_new(sys, "primo", reader, &a, 2);
  Actor *rb = actor_new(sys, "secondo", reader, &b, 2);
  Block *blk = filled(256, 5);
  uintptr_t addr = (uintptr_t)blk;
  block_retain(blk); /* due destinatari: due riferimenti, uno per messaggio */
  actor_send(ra, (Message){.type = DATA, .block = blk});
  actor_send(rb, (Message){.type = DATA, .block = blk});
  CHECK_EQ(blk->refcount, 2, "due messaggi, due riferimenti");
  system_run(sys, 100);
  CHECK(a.n == 1 && b.n == 1 && a.seen[0] == addr && b.seen[0] == addr, "lo stesso blocco a due attori, senza copie");
  CHECK_EQ(a.refs[0], 2, "il primo lettore lo riceve mentre il messaggio del secondo lo tiene ancora");
  CHECK_EQ(b.refs[0], 1, "il secondo è l'ultimo proprietario");
  CHECK_EQ(a.sums[0], b.sums[0], "i due vedono gli stessi byte: un blocco condiviso si legge soltanto");
  CHECK_EQ(block_live(), 0, "dopo l'ultima consegna il blocco non c'è più");
  system_free(sys);
}

int main(void) {
  printf("tappa 2 · blocchi che passano di mano\n");
  RUN(un_blocco_nuovo, "un blocco nuovo: intestazione e dati, un proprietario");
  RUN(retain_e_release, "block_retain e block_release contano i proprietari");
  RUN(passa_senza_copia, "il blocco viaggia senza copia e system_run lo rilascia dopo la consegna");
  RUN(chi_lo_tiene_fa_retain, "chi vuole tenere il blocco fa block_retain");
  RUN(rifiutato_resta_al_mittente, "un blocco rifiutato resta al mittente");
  RUN(una_catena_senza_copie, "una catena di attori: 100 blocchi da 4 KB, nessuna copia");
  RUN(rispondere_a_se_stesso, "rispondere a se stesso con un blocco nuovo e una mailbox da un posto");
  RUN(system_free_rilascia_i_rimasti, "system_free rilascia i blocchi rimasti nelle mailbox");
  RUN(un_blocco_due_lettori, "un blocco, due lettori: si condivide con block_retain");
  return test_summary("tappa 2");
}
