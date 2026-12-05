/* Bench only: what a loaded provider module and its endpoint say to each other. Not an
 * interface proposal; it exists to try model D with deferred answers and unloading. */
#ifndef MODAPI_H
#define MODAPI_H
#include "../../src/core/mcp_prov.h"
typedef struct {
    void *sysbase, *dosbase;
    mcp_pcall *(*take)(mcp_session *, uint64_t);
    int (*answer)(mcp_pcall *, uint64_t, size_t, int);
    int (*close)(mcp_session *, uint64_t);
    int (*over)(mcp_session *, uint64_t);
    int (*wanted)(mcp_pcall *, uint64_t);
    const char *arg;
    void *mcplib;                   /* through mcp.library (ISSUE-0012 L3): its base; else NULL */
} mod_api;
typedef struct {
    mcp_tool *tools;
    int ntools;
    int (*start)(mcp_session *s, uint64_t gen);
    void (*wake)(void *);
    void (*stop)(void);             /* asks; the module then closes its session */
    int (*ended)(void);             /* 1: no task runs module code any more */
    volatile int *counts;           /* [0] gave up unwanted calls, [1] late answers, [2] held elsewhere */
} mod_info;
typedef const mod_info *(*mod_entry_fn)(const mod_api *);
#endif
