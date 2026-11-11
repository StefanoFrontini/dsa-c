/* SICP JS 3.5 — stream in C. I corpi li scrivi tu, una tappa alla volta
 * (README.md). Per ora la memoria non si libera mai: chi possiede le celle è la
 * domanda della tappa 4. */

#include "stream.h"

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
/* -------------------------------------------------------------------------
 * Tappa 1 — una cella con la coda ritardata
 * ------------------------------------------------------------------------- */

Stream *cons_stream(Value head, TailFn tail_fn, void *env) {
  Stream *s = xmalloc(sizeof(Stream));
  s->head = head;
  s->tail_fn = tail_fn;
  s->env = env;
  s->result = THE_EMPTY_STREAM;
  return s;
}

Value stream_head(Stream *s) {
  if (s == THE_EMPTY_STREAM) {
    fprintf(stderr, "stream is empty\n");
    abort();
  }
  return s->head;
}

Stream *stream_tail(Stream *s) {
  if (s == THE_EMPTY_STREAM) {
    fprintf(stderr, "stream is empty\n");
    abort();
  }
  if (s->tail_fn == NULL) {
    return s->result;
  }
  Stream *result = s->tail_fn(s->env);
  s->result = result;
  s->tail_fn = NULL;
  return result;
}

Value stream_ref(Stream *s, size_t n) {
  while (n--) {
    s = stream_tail(s);
  }
  return stream_head(s);
}

size_t take(Stream *s, size_t n, Value *out) {
  size_t i = 0;
  for (; i < n; i++) {
    if (s == THE_EMPTY_STREAM) break;
    out[i] = stream_head(s);
    if (i < n - 1) {
      s = stream_tail(s);
    }
  }
  return i;
}
static Stream *integers_tail(void *env) {
  Value *v = (Value *)env;
  return integers_from(*v);
}

Stream *integers_from(Value n) {
  Value *next = xmalloc(sizeof(Value));
  *next = n + 1;
  return cons_stream(n, integers_tail, next);
}

struct Env {
  Value low;
  Value high;
};

static Stream *enum_tail(void *env) {
  struct Env *e = (struct Env *)env;
  return stream_enumerate_interval(e->low, e->high);
}

Stream *stream_enumerate_interval(Value low, Value high) {
  if (low > high) return THE_EMPTY_STREAM;
  struct Env *env = xmalloc(sizeof(struct Env));
  env->low = low + 1;
  env->high = high;
  return cons_stream(low, enum_tail, env);
}

struct EnvArr {
  const Value *next;
  const Value *end;
};
static Stream *iter(const Value *xs, const Value *end);

static Stream *array_tail(void *env) {
  struct EnvArr *e = (struct EnvArr *)env;
  return iter(e->next, e->end);
}

static Stream *iter(const Value *xs, const Value *end) {
  if (xs >= end) return THE_EMPTY_STREAM;
  struct EnvArr *e = xmalloc(sizeof(struct EnvArr));
  Value v = xs[0];
  e->next = xs + 1;
  e->end = end;
  return cons_stream(v, array_tail, e);
}

Stream *array_to_stream(const Value *xs, size_t n) {
  const Value *end = xs + n;
  return iter(xs, end);
}

/* -------------------------------------------------------------------------
 * Tappa 3 — map, filter, operazioni
 * ------------------------------------------------------------------------- */

struct EnvMap {
  MapFn f;
  void *ctx;
  Stream *s;
};

static Stream *stream_map_tail(void *env) {
  struct EnvMap *e = (struct EnvMap *)env;
  return stream_map(e->f, e->ctx, stream_tail(e->s));
}

Stream *stream_map(MapFn f, void *ctx, Stream *s) {
  if (s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;
  struct EnvMap *env = xmalloc(sizeof(struct EnvMap));
  env->f = f;
  env->ctx = ctx;
  env->s = s;
  return cons_stream(f(stream_head(s), ctx), stream_map_tail, env);
}

struct EnvMap2 {
  MapFn2 f;
  void *ctx;
  Stream *a;
  Stream *b;
};

static Stream *stream_map_tail2(void *env) {
  struct EnvMap2 *e = (struct EnvMap2 *)env;
  return stream_map2(e->f, e->ctx, stream_tail(e->a), stream_tail(e->b));
}

Stream *stream_map2(MapFn2 f, void *ctx, Stream *a, Stream *b) {
  if (a == THE_EMPTY_STREAM || b == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;
  struct EnvMap2 *env = xmalloc(sizeof(struct EnvMap2));
  env->f = f;
  env->ctx = ctx;
  env->a = a;
  env->b = b;
  return cons_stream(f(stream_head(a), stream_head(b), ctx), stream_map_tail2,
                     env);
}

struct EnvFilter {
  Pred pred;
  void *ctx;
  Stream *s;
};

static Stream *stream_filter_tail(void *env) {
  struct EnvFilter *e = (struct EnvFilter *)env;
  return stream_filter(e->pred, e->ctx, stream_tail(e->s));
}

Stream *stream_filter(Pred pred, void *ctx, Stream *s) {
  while (!(s == THE_EMPTY_STREAM || pred(stream_head(s), ctx))) {
    s = stream_tail(s);
  }
  if(s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;
  struct EnvFilter *env = xmalloc(sizeof(struct EnvFilter));
  env->pred = pred;
  env->ctx = ctx;
  env->s = s;
  return cons_stream(stream_head(s), stream_filter_tail, env);
}

static Value add(Value x, Value y, void *ctx) {
  (void)ctx;
  return x + y;
}

Stream *add_streams(Stream *a, Stream *b) {
  return stream_map2(add, NULL, a, b);
}

static Value mul(Value x, Value y, void *ctx) {
  (void)ctx;
  return x * y;
}

Stream *mul_streams(Stream *a, Stream *b) {
  return stream_map2(mul, NULL, a, b);
}

static Value scale(Value x, void *ctx) {
  return x * *(Value *)ctx;
}

Stream *scale_stream(Stream *s, Value factor) {
  Value *fact = xmalloc(sizeof(Value));
  *fact = factor;
  return stream_map(scale, fact, s);
}

/* -------------------------------------------------------------------------
 * Tappa 4 — chi possiede le celle (convenzione in stream.h)
 * stream_retain e stream_release per ora non fanno niente, così i test delle
 * tappe 1-3, che già li chiamano, continuano a passare.
 * ------------------------------------------------------------------------- */

Stream *cons_stream_owning(Value head, TailFn tail_fn, void *env,
                           EnvRelease release_env) {
  (void)head, (void)tail_fn, (void)env, (void)release_env;
  TODO(4);
}

Stream *stream_retain(Stream *s) {
  return s; /* TODO(4) */
}

void stream_release(Stream *s) {
  (void)s; /* TODO(4) */
}

Stream *stream_advance(Stream *s) {
  (void)s;
  TODO(4);
}

size_t stream_live_cells(void) {
  return 0; /* TODO(4) */
}
