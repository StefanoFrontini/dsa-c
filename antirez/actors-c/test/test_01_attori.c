// Tappa 1 — attori, mailbox e il ciclo che consegna i messaggi.
#include "../actor.h"
#include "test.h"

enum { INC, PING, PONG, TICK, TOGGLE, NOTE, GO };

/* ---------------------------------------------------------------- un contatore
 */

static void counter(Actor *self, const Message *m) {
  long *n = actor_state(self);
  if (m->type == INC) *n += m->value;
}

static void un_attore_riceve(void) {
  System *sys = system_new();
  long n = 0;
  Actor *c = actor_new(sys, "contatore", counter, &n, 8);
  CHECK(actor_state(c) == &n, "lo stato è quello passato ad actor_new");
  CHECK(strcmp(actor_name(c), "contatore") == 0, "il nome");
  CHECK(actor_send(c, (Message){.type = INC, .value = 1}), "c'è posto");
  actor_send(c, (Message){.type = INC, .value = 10});
  actor_send(c, (Message){.type = INC, .value = 100});
  CHECK_EQ(n, 0,
           "actor_send non chiama il comportamento: i messaggi aspettano nella "
           "mailbox");
  CHECK_EQ(actor_pending(c), 3, "tre messaggi in attesa");
  CHECK_EQ(system_run(sys, 100), 3, "system_run consegna i tre messaggi");
  CHECK_EQ(n, 111, "il contatore li ha ricevuti tutti");
  CHECK_EQ(actor_pending(c), 0, "la mailbox è vuota");
  CHECK_EQ(system_run(sys, 100), 0, "niente da consegnare");
  system_free(sys);
}

/* ---------------------------------------------------------------- l'ordine e
 * la copia */

typedef struct {
  long got[64];
  int n;
} Log;

static void recorder(Actor *self, const Message *m) {
  Log *log = actor_state(self);
  if (log->n < 64) log->got[log->n++] = m->value;
}

static void in_ordine_di_arrivo(void) {
  System *sys = system_new();
  Log log = {{0}, 0};
  Actor *r = actor_new(sys, "registro", recorder, &log, 8);
  for (long v = 1; v <= 5; v++)
    actor_send(r, (Message){.type = NOTE, .value = v});
  system_run(sys, 100);
  CHECK_VALUES(log.got, log.n, "FIFO: nell'ordine in cui sono arrivati", 1, 2,
               3, 4, 5);

  /* La mailbox è un anello: dopo averla svuotata si riparte da un punto
   * qualsiasi. */
  for (long v = 6; v <= 11; v++)
    actor_send(r, (Message){.type = NOTE, .value = v});
  system_run(sys, 100);
  CHECK_VALUES(log.got, log.n, "anche dopo un giro dell'anello", 1, 2, 3, 4, 5,
               6, 7, 8, 9, 10, 11);
  system_free(sys);
}

/* Il messaggio nasce in una variabile locale di una funzione che torna prima
 * della consegna. */
static __attribute__((noinline)) void send_from_a_function(Actor *to, long v) {
  Message m = {.type = NOTE, .from = NULL, .value = v};
  actor_send(to, m);
}

static void il_messaggio_si_copia(void) {
  System *sys = system_new();
  Log log = {{0}, 0};
  Actor *r = actor_new(sys, "registro", recorder, &log, 8);
  send_from_a_function(r, 42);
  send_from_a_function(r, 43);
  system_run(sys, 100); /* AddressSanitizer: stack-use-after-return se la
                           mailbox tiene un puntatore a m */
  CHECK_VALUES(
      log.got, log.n,
      "la mailbox ha una copia: la variabile locale del mittente non serve più",
      42, 43);
  system_free(sys);
}

/* ---------------------------------------------------------------- mailbox
 * limitata */

static void mailbox_limitata(void) {
  System *sys = system_new();
  Log log = {{0}, 0};
  Actor *r = actor_new(sys, "registro", recorder, &log, 4);
  int accepted = 0;
  for (long v = 1; v <= 6; v++)
    accepted += actor_send(r, (Message){.type = NOTE, .value = v});
  CHECK_EQ(accepted, 4,
           "capacità 4: il quinto e il sesto messaggio vengono rifiutati");
  CHECK_EQ(actor_pending(r), 4, "la mailbox non cresce");
  system_run(sys, 100);
  CHECK_VALUES(log.got, log.n, "arrivano i primi quattro", 1, 2, 3, 4);
  CHECK(actor_send(r, (Message){.type = NOTE, .value = 7}),
        "svuotata, c'è di nuovo posto");
  system_run(sys, 100);
  CHECK_VALUES(log.got, log.n, "e il settimo arriva", 1, 2, 3, 4, 7);
  system_free(sys);
}

/* Un conto alla rovescia con una mailbox da UN posto: a ogni messaggio l'attore
 * manda il successivo a se stesso. */
static void countdown(Actor *self, const Message *m) {
  long *steps = actor_state(self);
  (*steps)++;
  if (m->value > 0) {
    bool ok = actor_send(
        self, (Message){.type = TICK, .from = self, .value = m->value - 1});
    if (!ok)
      *steps = -1000; /* il posto era ancora occupato dal messaggio che sto
                         ricevendo */
  }
}

static void ricevere_libera_il_posto(void) {
  System *sys = system_new();
  long steps = 0;
  Actor *c = actor_new(sys, "rovescia", countdown, &steps, 1);
  actor_send(c, (Message){.type = TICK, .value = 9});
  CHECK_EQ(system_run(sys, 100), 10, "dieci messaggi, uno alla volta");
  CHECK_EQ(steps, 10,
           "il messaggio esce dalla mailbox prima che il comportamento giri: "
           "il posto è già libero");
  system_free(sys);
}

/* ---------------------------------------------------------------- send non
 * chiama il destinatario */

typedef struct {
  Actor *peer;
  int sent_and_finished; /* il mittente ha finito il suo comportamento */
  int saw_sender_finished;
  int depth, max_depth; /* quanti comportamenti stanno girando insieme */
} Pair;

static void first(Actor *self, const Message *m) {
  (void)m;
  Pair *p = actor_state(self);
  p->depth++;
  if (p->depth > p->max_depth) p->max_depth = p->depth;
  actor_send(p->peer, (Message){.type = GO, .from = self});
  p->sent_and_finished = 1;
  p->depth--;
}

static void second(Actor *self, const Message *m) {
  (void)m;
  Pair *p = actor_state(self);
  p->depth++;
  if (p->depth > p->max_depth) p->max_depth = p->depth;
  p->saw_sender_finished = p->sent_and_finished;
  p->depth--;
}

static void un_messaggio_alla_volta(void) {
  System *sys = system_new();
  Pair p = {0};
  Actor *a = actor_new(sys, "primo", first, &p, 4);
  p.peer = actor_new(sys, "secondo", second, &p, 4);
  actor_send(a, (Message){.type = GO});
  CHECK_EQ(system_run(sys, 100), 2, "due messaggi");
  CHECK(p.saw_sender_finished,
        "il secondo riceve dopo che il primo ha finito: run to completion");
  CHECK_EQ(p.max_depth, 1,
           "mai due comportamenti insieme: actor_send non è una chiamata di "
           "funzione");
  system_free(sys);
}

/* ---------------------------------------------------------------- ping pong:
 * rispondere al mittente */

typedef struct {
  int pings, pongs;
} Rally;

static void pinger(Actor *self, const Message *m) {
  Rally *r = actor_state(self);
  if (m->type == PONG) {
    r->pongs++;
    if (m->value > 0)
      actor_send(m->from,
                 (Message){.type = PING, .from = self, .value = m->value - 1});
  }
}

static void ponger(Actor *self, const Message *m) {
  Rally *r = actor_state(self);
  if (m->type == PING) {
    r->pings++;
    actor_send(m->from,
               (Message){.type = PONG, .from = self, .value = m->value});
  }
}

static void ping_pong(void) {
  System *sys = system_new();
  Rally r = {0, 0};
  Actor *ping = actor_new(sys, "ping", pinger, &r, 2);
  Actor *pong = actor_new(sys, "pong", ponger, &r, 2);
  actor_send(pong, (Message){.type = PING, .from = ping, .value = 4});
  CHECK_EQ(system_run(sys, 100), 10, "5 PING e 5 PONG");
  CHECK_EQ(r.pings, 5, "pong ha risposto a ogni PING");
  CHECK_EQ(r.pongs, 5, "ping ha ricevuto ogni PONG");
  CHECK_EQ(actor_pending(ping) + actor_pending(pong), 0,
           "alla fine il sistema è fermo");
  system_free(sys);
}

/* ---------------------------------------------------------------- equità */

static void forever(Actor *self, const Message *m) {
  long *n = actor_state(self);
  (*n)++;
  block_retain(m->block);
  if (!actor_send(self, *m)) block_release(m->block); /* non smette mai */
}

static void nessuno_resta_a_digiuno(void) {
  System *sys = system_new();
  long loops = 0, n = 0;
  Actor *f = actor_new(sys, "infinito", forever, &loops, 4);
  Actor *c = actor_new(sys, "contatore", counter, &n, 4);
  actor_send(f, (Message){.type = TICK});
  for (int i = 0; i < 3; i++)
    actor_send(c, (Message){.type = INC, .value = 1});
  size_t delivered = system_run(sys, 10);
  CHECK_EQ(n, 3,
           "il contatore riceve i suoi messaggi anche se l'altro attore non "
           "smette mai");
  CHECK_EQ(
      loops, 10,
      "un messaggio per giro all'attore infinito: dieci giri, dieci messaggi");
  CHECK_EQ(delivered, 13,
           "max_rounds ferma un sistema che non si ferma da solo");
  CHECK_EQ(actor_pending(f), 1, "il suo prossimo messaggio aspetta");
  system_free(sys);
}

/* ---------------------------------------------------------------- become: una
 * macchina a stati */

typedef struct {
  int ticks_played;
  int ignored;
} Player;

static void playing(Actor *self, const Message *m);

static void paused(Actor *self, const Message *m) {
  Player *p = actor_state(self);
  if (m->type == TOGGLE)
    actor_become(self, playing);
  else
    p->ignored++;
}

static void playing(Actor *self, const Message *m) {
  Player *p = actor_state(self);
  if (m->type == TOGGLE)
    actor_become(self, paused);
  else if (m->type == TICK)
    p->ticks_played++;
}

static void become(void) {
  System *sys = system_new();
  Player p = {0, 0};
  Actor *a = actor_new(sys, "player", paused, &p, 16);
  int seq[] = {TICK, TOGGLE, TICK, TICK, TOGGLE, TICK, TICK, TOGGLE, TICK};
  for (size_t i = 0; i < sizeof seq / sizeof *seq; i++)
    actor_send(a, (Message){.type = seq[i]});
  system_run(sys, 100);
  CHECK_EQ(p.ticks_played, 3,
           "suona solo i TICK arrivati mentre era in playing");
  CHECK_EQ(p.ignored, 3, "in paused i TICK si ignorano");
  system_free(sys);
}

int main(void) {
  printf("tappa 1 · attori e mailbox\n");
  RUN(un_attore_riceve, "un attore riceve i messaggi quando gira system_run");
  RUN(in_ordine_di_arrivo, "la mailbox consegna in ordine di arrivo");
  RUN(il_messaggio_si_copia, "il messaggio viaggia per copia");
  RUN(mailbox_limitata, "una mailbox piena rifiuta, non cresce");
  RUN(ricevere_libera_il_posto, "ricevere un messaggio libera il suo posto");
  RUN(un_messaggio_alla_volta,
      "actor_send non chiama il destinatario: run to completion");
  RUN(ping_pong, "ping pong: si risponde a m->from");
  RUN(nessuno_resta_a_digiuno,
      "un messaggio per attore a ogni giro: nessuno resta a digiuno");
  RUN(become, "become: il comportamento come macchina a stati");
  return test_summary("tappa 1");
}
