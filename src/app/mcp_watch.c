/* mcp_watch - see mcp_watch.h. */
#ifndef MCP_VIA_LIB
#define MCP_VIA_LIB                 /* McpFind* through mcp.library's vectors, whoever builds this */
#endif
#include "mcp_watch.h"
#include "../lib/mcplib_priv.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

extern struct Library *McpLibBase;

struct mcp_watch {
    mcp_watch_cfg cfg;
    struct SignalSemaphore sem;
    struct Task *owner;
    BYTE sig, done_sig;
    struct Process *proc;
    APTR find;
    volatile int quit, done;
    mcp_disc d;
    mcp_disc_item *items;
    mcp_watch_ev *ring;             /* 2 * cap + 2: the most one run can say (cap removed, cap added, one
                                       DROPPED), so a consumer that drains between runs loses nothing */
    int head, tail, nring;
    unsigned long lost;
    LONG last_rc;
};

/* Under the semaphore (mcp_disc_seen and _end are called with it held). */
static void event(void *ctx, int kind, const mcp_disc_item *it)
{
    mcp_watch *w = ctx;
    int next = (w->head + 1) % w->nring;
    if (next == w->tail) { w->lost++; return; }
    w->ring[w->head].kind = kind;
    w->ring[w->head].it = *it;
    w->head = next;
}

static void from_found(mcp_disc_item *e, const struct McpFound *m)
{
    memset(e, 0, sizeof *e);
    memcpy(e->name, m->name, sizeof e->name);
    e->name[sizeof e->name - 1] = 0;
    memcpy(e->host, m->host, sizeof e->host);
    e->host[sizeof e->host - 1] = 0;
    memcpy(e->path, m->path, sizeof e->path);
    e->path[sizeof e->path - 1] = 0;
    memcpy(e->version, m->version, sizeof e->version);
    e->version[sizeof e->version - 1] = 0;
    e->port = m->port;
    e->has_ipv4 = m->has_ipv4 != 0;
    e->ipv4 = (uint32_t)m->ipv4;
    e->removed = m->removed != 0;
}

/* Waits ms in steps of 100 ms, or until quit. */
static void pause_for(mcp_watch *w, ULONG ms)
{
    ULONG t;
    for (t = 0; t < ms && !w->quit; t += 100) Delay(5);
}

static void watch_entry(void)
{
    mcp_watch *w = (mcp_watch *)FindTask(NULL)->tc_UserData;
    while (!w->quit) {
        LONG rc = McpFindRun(w->find, w->cfg.run_ms), n, i;
        struct McpFound m;
        mcp_disc_item e;
        int changed;
        unsigned long lost;
        ObtainSemaphore(&w->sem);
        w->last_rc = rc;
        changed = w->head;
        lost = w->lost;
        mcp_disc_begin(&w->d);
        /* What a completed run gave; a cancelled or failed one ages nothing and adds nothing. */
        if (rc == MCPR_OK) {
            n = McpFindCount(w->find);
            for (i = 0; i < n && McpFindEntry(w->find, (ULONG)i, &m); i++) {
                from_found(&e, &m);
                mcp_disc_seen(&w->d, &e, event, w);
            }
        }
        mcp_disc_end(&w->d, rc == MCPR_OK, event, w);
        changed = changed != w->head || lost != w->lost;
        ReleaseSemaphore(&w->sem);
        if (changed) Signal(w->owner, 1UL << w->sig);
        if (rc == MCPR_CANCELLED) break;
        pause_for(w, w->cfg.every_ms);
    }
    Forbid();                       /* the owner frees w only after done, and we are gone by Permit */
    w->done = 1;
    Signal(w->owner, 1UL << w->done_sig);
}

mcp_watch *mcp_watch_start(const mcp_watch_cfg *cfg, const char **why)
{
    mcp_watch *w;
    int cap = cfg && cfg->cap ? cfg->cap : 32;
    struct TagItem ft[] = { { MCPD_Max, 0 }, { TAG_DONE, 0 } };
    if (cap < 1 || cap > MCP_WATCH_MAX) { *why = "the number of entries is out of range"; return NULL; }
    if (!(w = AllocVec(sizeof *w + (size_t)cap * sizeof(mcp_disc_item) + (size_t)(2 * cap + 2) * sizeof(mcp_watch_ev), MEMF_ANY | MEMF_CLEAR))) { *why = "no memory"; return NULL; }
    if (cfg) w->cfg = *cfg;
    w->cfg.cap = cap;
    if (!w->cfg.run_ms) w->cfg.run_ms = 3000;
    if (!w->cfg.every_ms) w->cfg.every_ms = 5000;
    if (!w->cfg.misses) w->cfg.misses = 2;
    w->items = (mcp_disc_item *)(w + 1);
    w->ring = (mcp_watch_ev *)(w->items + cap);
    w->nring = 2 * cap + 2;
    mcp_disc_init(&w->d, w->items, cap, w->cfg.misses);
    InitSemaphore(&w->sem);
    w->owner = FindTask(NULL);
    w->sig = AllocSignal(-1);
    w->done_sig = AllocSignal(-1);
    w->done = 1;
    if (w->sig < 0 || w->done_sig < 0) { *why = "no signals"; mcp_watch_stop(w); return NULL; }
    /* The library's snapshot holds a few more than the table, so that a full table is seen as such
     * (DROPPED, counted) rather than capped silently inside the library. */
    ft[0].ti_Data = (IPTR)(cap + 8 > 256 ? 256 : cap + 8);
    if (!(w->find = McpFindCreate(ft))) { *why = "no find (memory)"; mcp_watch_stop(w); return NULL; }
    w->done = 0;
    {
        struct TagItem t[] = { { NP_Entry, (IPTR)watch_entry }, { NP_Name, (IPTR)"MCP discovery" }, { NP_StackSize, 16384 },
                               { NP_UserData, (IPTR)w }, { TAG_DONE, 0 } };
        if (!(w->proc = CreateNewProc(t))) { w->done = 1; *why = "no process for discovery"; mcp_watch_stop(w); return NULL; }
    }
    return w;
}

ULONG mcp_watch_mask(mcp_watch *w) { return 1UL << w->sig; }

int mcp_watch_take(mcp_watch *w, mcp_watch_ev *ev)
{
    int got = 0;
    ObtainSemaphore(&w->sem);
    if (w->tail != w->head) {
        *ev = w->ring[w->tail];
        w->tail = (w->tail + 1) % w->nring;
        got = 1;
    }
    ReleaseSemaphore(&w->sem);
    return got;
}

int mcp_watch_snapshot(mcp_watch *w, mcp_disc_item *out, int max)
{
    int n;
    ObtainSemaphore(&w->sem);
    n = w->d.count < max ? w->d.count : max;
    if (n > 0) memcpy(out, w->d.items, (size_t)n * sizeof *out);
    ReleaseSemaphore(&w->sem);
    return n > 0 ? n : 0;
}

void mcp_watch_stats_get(mcp_watch *w, mcp_watch_stats *s)
{
    ObtainSemaphore(&w->sem);
    s->runs_ok = w->d.runs_ok;
    s->runs_failed = w->d.runs_failed;
    s->dropped = w->d.dropped;
    s->lost_events = w->lost;
    s->count = w->d.count;
    s->cap = w->d.cap;
    s->last_rc = w->last_rc;
    ReleaseSemaphore(&w->sem);
}

void mcp_watch_stop(mcp_watch *w)
{
    if (!w) return;
    /* quit first: a run that has not begun sees it, or begins already cancelled (the next turn is
     * cancelled ahead); one under way is cancelled and ends within 80 ms. */
    w->quit = 1;
    if (!w->done) {
        uint64_t turn;
        if (McpFindTurn(w->find, &turn)) McpFindCancel(w->find, &turn);
    }
    while (!w->done) Wait(1UL << w->done_sig);
    if (w->find) McpFindDispose(w->find);
    if (w->sig >= 0) FreeSignal(w->sig);
    if (w->done_sig >= 0) FreeSignal(w->done_sig);
    FreeVec(w);
}
