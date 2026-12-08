/* Private to this repository: what the tests and the programs of this project call in
 * mcp.library. Not a public header; vectors, tags and numbers change without notice. */
#ifndef MCPLIB_PRIV_H
#define MCPLIB_PRIV_H
#include <stdint.h>
#include <exec/types.h>
#include <utility/tagitem.h>
#include <aros/libcall.h>

/* Query(what): counts since the library was loaded. */
#define MCPQ_OPENS     1
#define MCPQ_CLOSES    2
#define MCPQ_REFUSED   3            /* expunges refused because something held the library */
#define MCPQ_HOLDS     4            /* internal references now: endpoints not disposed */
#define MCPQ_REVISION  5
#define MCPQ_ENDPOINTS 6            /* endpoints created since loaded */
/* L5: why an expunge would be refused now, and what was recovered */
#define MCPQ_WHY       7            /* MCPW_ bits below; 0: it would unload */
#define MCPQ_RECOVERED 8            /* opens of dead tasks taken off */
#define MCPQ_RECLAIMED 9            /* abandoned endpoints freed */
#define MCPQ_RUNNING   10           /* client calls running now */
#define MCPQ_CALLS     11           /* call blocks alive (freed at unload if never disposed) */
#define MCPQ_ORPHANS   12           /* endpoints abandoned, not yet freed */
#define MCPQ_HOOKED    13           /* 1: task.resource tells of tasks that go */
#define MCPQ_ASYNC     14           /* async contexts alive */

#define MCPW_OPENERS   1            /* live opens */
#define MCPW_ENDPOINTS 2            /* endpoints in use by someone */
#define MCPW_ORPHANS   4            /* abandoned endpoints still stopping, or with a pinned session */
#define MCPW_RUNNING   8            /* client calls running */
#define MCPW_PINNED    16           /* a provider session is pinned: lent calls, quarantine unproven */
#define MCPW_ASYNC     32           /* an async context still retains a library hold */

/* EpCreate tags. Every bound has the default profile's value unless given; the small
 * profile is a starting point for small machines. The endpoint's memory is one block
 * sized from these at creation, by the library; nothing of the library's is allocated
 * later. The strings are the caller's and must stay until EpDispose. */
#define MCPA_Base          (TAG_USER + 0x4d00)
#define MCPA_Small         (MCPA_Base + 1)   /* BOOL: start from the small profile */
#define MCPA_Conns         (MCPA_Base + 2)
#define MCPA_Workers       (MCPA_Base + 3)
#define MCPA_MaxSync       (MCPA_Base + 4)
#define MCPA_Head          (MCPA_Base + 5)
#define MCPA_Body          (MCPA_Base + 6)
#define MCPA_Out           (MCPA_Base + 7)
#define MCPA_Nodes         (MCPA_Base + 8)
#define MCPA_Stack         (MCPA_Base + 9)
#define MCPA_Address       (MCPA_Base + 10)  /* IPv4, host order; default loopback */
#define MCPA_Port          (MCPA_Base + 11)  /* default 8765 */
#define MCPA_HostName      (MCPA_Base + 12)  /* one more name accepted in Host */
#define MCPA_ReadMs        (MCPA_Base + 13)
#define MCPA_RunMs         (MCPA_Base + 14)
#define MCPA_WriteMs       (MCPA_Base + 15)
#define MCPA_Rate          (MCPA_Base + 16)
#define MCPA_Burst         (MCPA_Base + 17)
#define MCPA_Name          (MCPA_Base + 18)
#define MCPA_Version       (MCPA_Base + 19)
#define MCPA_Instructions  (MCPA_Base + 20)
#define MCPA_MaxTools      (MCPA_Base + 21)  /* default 4 */
#define MCPA_SchemaNodes   (MCPA_Base + 22)  /* for all tools' schemas; default 32 a tool */
#define MCPA_Error         (MCPA_Base + 23)  /* CONST_STRPTR *: why not, static text */
/* Provider sessions (L3). None unless asked: a program of plain tools pays nothing for them.
 * Each session has its calls and their buffers in the endpoint's block; every session is
 * charged its calls x bytes in the ledger, by the account the endpoint gives at opening. */
#define MCPA_Sessions      (MCPA_Base + 24)  /* default 0 */
#define MCPA_SessionCalls  (MCPA_Base + 25)  /* calls a session may have lent; default 3 */
#define MCPA_CallBytes     (MCPA_Base + 26)  /* arguments, then answer, of one call; default 1024 */
#define MCPA_MaxQuarantine (MCPA_Base + 27)  /* detached calls before a session refuses; default 2 */
#define MCPA_MaxFailures   (MCPA_Base + 28)  /* failures before a session refuses; default 3 */
#define MCPA_Accounts      (MCPA_Base + 29)  /* default 1; account 0 is the unrecognised */
#define MCPA_AccountMax    (MCPA_Base + 30)  /* bytes of blocks an account may hold; default all */
#define MCPA_AccountReserve (MCPA_Base + 31) /* bytes guaranteed to each account; default 0 */
#define MCPA_AccountQuarantine (MCPA_Base + 32) /* no new session of an account above it */
#define MCPA_LedgerTotal   (MCPA_Base + 33)  /* bytes of blocks for the endpoint; default all */
#define MCPA_LedgerQuarantine (MCPA_Base + 34)
/* DNS-SD (ISSUE-0014): the instance name to publish the endpoint under, UTF-8, 1 to 63 bytes, in
 * _agents._tcp with subtype _mcp, TXT as the draft asks and nothing more. Off unless given. Done by
 * the endpoint's process through dnssd.library once the port listens, withdrawn when it stops;
 * retried while dnssd.library or mdnsd is not there. Plain HTTP: a bench feature (ISSUE-0013). */
#define MCPA_Publish       (MCPA_Base + 35)

/* EpAddTool tags; the function runs in one of the endpoint's workers, never in the
 * caller's task, and its code must stay loaded until EpStop has returned. */
#define MCPT_Name          (MCPA_Base + 40)
#define MCPT_Title         (MCPA_Base + 41)
#define MCPT_Description   (MCPA_Base + 42)
#define MCPT_Schema        (MCPA_Base + 43)
#define MCPT_ReadOnly      (MCPA_Base + 44)
#define MCPT_Exposed       (MCPA_Base + 45)
#define MCPT_Function      (MCPA_Base + 46)  /* mcp_tool_fn */
#define MCPT_UserData      (MCPA_Base + 47)
#define MCPT_SchemaNodes   (MCPA_Base + 48)  /* of the endpoint's; default 32 */
#define MCPT_Destructive   (MCPA_Base + 49)  /* with MCPT_ReadOnly FALSE: may destroy (destructiveHint) */
#define MCPA_PublishPlain  (MCPA_Base + 50)  /* announce although plaintext (trusted bench; ISSUE-0013) */
/* TLS (ISSUE-0013 T3): with MCPA_TlsCert the endpoint serves only TLS, through mcptls.library,
 * opened at creation and needed only then; without it nothing of TLS is opened. The PEM texts are
 * copied into the endpoint's block (at most 16 KB each); the key must not be protected. */
#define MCPA_TlsCert       (MCPA_Base + 51)  /* CONST_STRPTR: the certificate, PEM */
#define MCPA_TlsKey        (MCPA_Base + 52)  /* CONST_STRPTR: its private key, PEM */
#define MCPA_HandshakeMs   (MCPA_Base + 53)  /* a handshake's whole time from accept; default 10000 */
#define MCPA_Legacy        (MCPA_Base + 54)  /* serve 2025-11-25 beside 2026-07-28 (ISSUE-0021); default TRUE */
/* ADR 015: every request must carry "Authorization: Bearer <token>", or it is answered 401 before
 * anything of it is looked at (no tool, no worker, no era counted; MCPE_AUTH_REFUSED). The token is
 * copied into the endpoint's block and wiped when it is freed; it is never logged. 16 to 256
 * characters of letters, digits and -._~+/ (= only at the end). With a token the endpoint needs
 * TLS (MCPA_TlsCert), unless MCPA_AuthPlain says this is a lab. */
#define MCPA_AuthToken     (MCPA_Base + 55)  /* CONST_STRPTR */
#define MCPA_AuthPlain     (MCPA_Base + 56)  /* BOOL: allow a token over plaintext (lab only) */

/* EpSessionOpen tags. The tools are the provider's and must stay, unchanged, until the
 * session is no longer pinned (EpSessionQuery MCPX_PINNED). */
#define MCPS_Name          (MCPA_Base + 60)
#define MCPS_Tools         (MCPA_Base + 61)  /* mcp_tool *, without functions */
#define MCPS_ToolCount     (MCPA_Base + 62)
#define MCPS_Account       (MCPA_Base + 63)  /* the endpoint's decision; default 0 */
#define MCPS_Slot          (MCPA_Base + 64)  /* which block; default the first free */
#define MCPS_Error         (MCPA_Base + 65)  /* CONST_STRPTR * */

/* EpSessionQuery(session, what) */
#define MCPX_STATE    1             /* 0 unused, 1 open, 2 closing, 3 gone */
#define MCPX_PINNED   2             /* its block or the provider's tools may still be used */
#define MCPX_LENT     3
#define MCPX_QUARANTINED 4
#define MCPX_SLOT     5

/* CallCreate tags (L4). A call is the client's, independent of any endpoint. */
#ifdef MCP_TEST_CALL_LIFETIME
#define MCPC_TestGate (MCPA_Base + 97)  /* void (*)(int after_decision), test builds only */
#endif
#define MCPC_Address       (MCPA_Base + 80)  /* IPv4, host order; default loopback */
#define MCPC_Port          (MCPA_Base + 81)  /* default 8765 */
#define MCPC_Path          (MCPA_Base + 82)  /* default "/mcp" */
#define MCPC_Host          (MCPA_Base + 83)  /* Host header; default "a.b.c.d:port" */
#define MCPC_Name          (MCPA_Base + 84)  /* clientInfo */
#define MCPC_Version       (MCPA_Base + 85)
#define MCPC_Request       (MCPA_Base + 86)  /* bytes; default 8192 */
#define MCPC_Answer        (MCPA_Base + 87)  /* bytes; default 65536 */
#define MCPC_Nodes         (MCPA_Base + 88)  /* JSON nodes of the answer; default 2048 */
#define MCPC_List          (MCPA_Base + 89)  /* bytes for a tools/list page; 0: no schema lookup */
#define MCPC_ListNodes     (MCPA_Base + 90)
#define MCPC_TimeoutMs     (MCPA_Base + 91)  /* the whole run; default 35000 */
#define MCPC_Error         (MCPA_Base + 92)  /* CONST_STRPTR * */
/* TLS (ISSUE-0013 T4): with MCPC_TlsCA the call speaks only TLS, through mcptls.library (opened at
 * creation), verifying the server's certificate against these authorities and its name against
 * MCPC_TlsName; there is no unverified mode. The PEM is copied into the call's block. */
#define MCPC_TlsCA         (MCPA_Base + 93)  /* CONST_STRPTR: trusted authorities (or the server's own certificate), PEM, at most 64 KB */
#define MCPC_Era           (MCPA_Base + 95)  /* ISSUE-0021: MCPC_ERA_AUTO (default), _MODERN, _LEGACY */
/* ADR 015: sent as "Authorization: Bearer <token>" on every request of the call (copied into its
 * block, wiped when it is freed). A 401 ends a run with MCPR_AUTH. */
#define MCPC_AuthToken     (MCPA_Base + 96)  /* CONST_STRPTR, as MCPA_AuthToken */
#define MCPC_TlsName       (MCPA_Base + 94)  /* the server's name or address to verify; default the host
                                                part of MCPC_Host, else the address dotted */

/* CallRun outcomes: exactly one per run */
#define MCPR_NONE      0
#define MCPR_OK        1            /* an answer: result or error, see MCPQC_KIND */
#define MCPR_CONNECT   2            /* nothing sent */
#define MCPR_TIMEOUT   3
#define MCPR_CANCELLED 4
#define MCPR_CLOSED    5
#define MCPR_PROTOCOL  6
#define MCPR_LIMIT     7            /* the answer does not fit MCPC_Answer */
#define MCPR_BADARGS   8
#define MCPR_BUSY      9            /* another task runs this call */
#define MCPR_NONET     10           /* no bsdsocket.library, signals or timer in this task */
#define MCPR_REJECTED  11           /* the tool's definition breaks the header rules */
#define MCPR_NODNSSD   12           /* no dnssd.library, or no session or browse with it */
#define MCPR_TLS       13           /* TLS refused: the certificate, the name, the handshake, or no
                                       entropy; nothing of the request sent (MCPQC_TLS_WHY says why) */
#define MCPR_STALE     14           /* the era or legacy session the call held is gone: the request was
                                       refused before it was carried out; run again (ISSUE-0021) */
#define MCPR_ERA       15           /* the server's era could not be found or used (MCPQC_STATUS) */
#define MCPR_AUTH      16           /* ADR 015: refused for its credentials (HTTP 401) at some step; not
                                       retried; the request was not carried out (effect none) */
/* MCPC_Era, and MCPQC_ERA's answer (0 there: not known yet) */
#define MCPC_ERA_AUTO   0           /* a modern probe (server/discover) once, then legacy if it says so */
#define MCPC_ERA_MODERN 1
#define MCPC_ERA_LEGACY 2
/* What is known of the effect on the server */
#define MCPF_NONE      0            /* nothing was sent */
#define MCPF_UNKNOWN   1
#define MCPF_DONE      2            /* the server answered */
/* CallQuery(call, what) */
#define MCPQC_OUTCOME  1
#define MCPQC_KIND     2            /* 1 result, 2 error object, 0 none */
#define MCPQC_STATUS   3            /* HTTP */
#define MCPQC_EFFECT   4
#define MCPQC_ELAPSED  5            /* ms of the last run */
#define MCPQC_RUNNING  6
#define MCPQC_TLS_FLAGS 7           /* the last run's verification flags (MBEDTLS_X509_BADCERT_*) */
#define MCPQC_TLS_WHY  8            /* CONST_STRPTR: why the last run's TLS failed, or NULL; static */
#define MCPQC_ERA      9            /* the server's era as the call knows it: MCPC_ERA_*, 0 unknown */
#define MCPQC_PROBES   10           /* server/discover probes over the call's lifetime */
#define MCPQC_INITS    11           /* legacy initialize handshakes over the call's lifetime */
/* ISSUE-0021 observability (provisional): MCPC_Era is what was configured, MCPQC_ERA what is used;
 * these say why, and whether auto fell back to legacy or forgot an era. */
#define MCPQC_ERA_WHY  12           /* MCPC_WHY_* below: how the era held was decided */
#define MCPQC_FALLBACKS 13          /* auto decided legacy, over the call's lifetime */
#define MCPQC_PROBE_STATUS 14       /* the last probe's HTTP status, 0 none */
#define MCPQC_PROBE_CODE 15         /* the last probe's JSON-RPC error code (LONG), 0 none */
#define MCPQC_RESETS   16           /* eras or legacy sessions forgotten as stale (MCPR_STALE) */
#define MCPQC_RESET_WHY 17          /* MCPC_RESET_* below: the last one */
#define MCPQC_RESET_STATUS 18       /* its HTTP status */
#define MCPQC_RESET_CODE 19         /* its JSON-RPC error code (LONG), 0 none */
#define MCPC_WHY_NONE       0       /* no era yet */
#define MCPC_WHY_CONFIGURED 1       /* MCPC_Era modern or legacy: no probe */
#define MCPC_WHY_DISCOVERED 2       /* auto: server/discover answered: modern */
#define MCPC_WHY_VERSION    3       /* auto: -32022 naming only 2025-11-25: legacy (a fallback) */
#define MCPC_WHY_ERROR      4       /* auto: another JSON-RPC error, e.g. -32601: legacy (a fallback) */
#define MCPC_WHY_HTTP       5       /* auto: HTTP 4xx without a JSON-RPC answer to the probe (id null
                                       included): legacy (a fallback) */
#define MCPC_RESET_NONE     0
#define MCPC_RESET_SESSION  1       /* the legacy session answered 404 */
#define MCPC_RESET_MODERN_REFUSAL 2 /* auto: a legacy request refused as a modern server does */
#define MCPC_RESET_LEGACY_REFUSAL 3 /* auto: a modern request refused as a legacy server does */

/* Experimental single-peer async context. Takes MCPC_* peer/size tags.
 * Only the creating task uses these vectors, and it keeps the library open.
 * Own and retain the wake bit until Close returns 1. Wake is a hint: Take
 * until empty before waiting. The library drives all network progress.
 * One credit per context, including completed/unreleased results. */
#define MCPA_AsyncWake (MCPA_Base + 110)  /* ULONG, one owner-allocated signal bit */
#define MCPA_AsyncLabAuth (MCPA_Base + 111) /* explicit lab allowance for a plaintext token */
#define MCP_ASYNC_CONTEXTS 8
#define MCP_ASYNC_METHOD_MAX 63
#define MCP_ASYNC_TOOL_MAX 127
#define MCP_ASYNC_ARGS_MAX 8192
#define MCP_ASYNC_TIMEOUT_MAX 86400000

struct McpAsyncRequest {
    const char *method;
    const char *tool;
    const char *args;
    ULONG timeout_ms;               /* 0 uses MCPC_TimeoutMs. Includes queue and exchanges. */
};

struct McpAsyncResult {
    uint64_t id;
    LONG outcome, effect, kind, status;
    const char *text;                /* the call owns it until Release */
    ULONG length;
};

/* FindCreate tags (ISSUE-0014): discovery of endpoints announced by DNS-SD. */
#define MCPD_Max           (MCPA_Base + 100) /* entries kept, and instances followed in one run; default 16, at most 256 */

/* One endpoint found: as announced, printable ASCII only. Not trusted: nothing is contacted. */
struct McpFound {
    char name[64];                  /* the instance */
    char host[256];                 /* SRV target, e.g. "arosbox.local" */
    char path[128];                 /* TXT path */
    char version[24];               /* TXT proto-ver */
    UWORD port;
    UWORD has_ipv4;
    ULONG ipv4;                     /* host order, the first IPv4 of the addresses */
    ULONG iface;
    LONG removed;                   /* withdrawn during the run, or not seen again after a LOST */
    UWORD naddr;                    /* addresses below, IPv4 first, at most 4 */
    UBYTE family[4];                /* DNSSD_FAMILY_IPV4 or _IPV6 */
    UBYTE addr[4][16];
};

/* EpQuery(ep, what) */
#define MCPE_STATE     1            /* MCPS_ below */
#define MCPE_ACCEPTED  2
#define MCPE_DONE      3
#define MCPE_CANCELLED 4
#define MCPE_TIMEOUT   5
#define MCPE_REFUSED   6
#define MCPE_GONE      7
#define MCPE_BLOCK     8            /* bytes of the endpoint's block */
#define MCPE_RESULT    9            /* the loop's result once stopped: 0, -1, -2 */
#define MCPE_SESSIONS  10           /* slots */
#define MCPE_PUBLISHED 11           /* 1: the registration is confirmed now */
#define MCPE_PUBLISH_LOST 12        /* registrations ended and retried */
#define MCPE_REGISTRATIONS 13       /* registrations confirmed, in all */
#define MCPE_FOLLOWS 15             /* resolves of its own instance begun */
#define MCPE_FOLLOWS_OPEN 16        /* of them still open: at most 1, 0 once stopped */
#define MCPE_PLAIN_REFUSED 17       /* 1: not announced, being plaintext without MCPA_PublishPlain */
#define MCPE_TLS       18           /* 1: TLS (MCPA_TlsCert) */
#define MCPE_TLS_HANDSHAKES 19      /* completed, of the running or last run */
#define MCPE_TLS_FAILED 20          /* failed or timed out */
#define MCPE_TLS_REFUSED 21         /* closed at the limit of simultaneous handshakes */
#define MCPE_TLS_PEAK  22           /* the TLS arena's high mark, bytes */
#define MCPE_TLS_RESERVED 23        /* the TLS part of the endpoint's block, bytes */
/* Of MCPE_DONE, by era (ISSUE-0021 observability; provisional): each request counted on its own,
 * nothing kept per client. MCPE_DONE = MODERN + LEGACY + VERSION_REFUSED + those refused before
 * their era was known (malformed). */
#define MCPE_MODERN    24           /* answered in the modern era (2026-07-28) */
#define MCPE_LEGACY    25           /* answered in the legacy era (2025-11-25) */
#define MCPE_VERSION_REFUSED 26     /* refused for their version: unsupported, or legacy without it */
#define MCPE_AUTH_REFUSED 27        /* ADR 015: requests answered 401, of the running or last run */
#define MCPE_HOST_REFUSED 14        /* announced names or addresses not let in as Host: not this machine's */

#define MCPS_CREATED  0
#define MCPS_RUNNING  2
#define MCPS_STOPPED  3             /* or failed to start; may be started again */

#define McpQuery(base, what) \
    AROS_LC1(IPTR, Query, AROS_LCA(ULONG, (what), D0), struct Library *, (base), 5, Mcp)

#ifdef MCP_VIA_LIB
/* A program that goes through the library: the core's few calls a tool makes become
 * vectors; types come from the core headers, and nothing of the core is linked. */
#include "../core/mcp_prov.h"
extern struct Library *McpLibBase;
#define McpEpCreate(tags) \
    AROS_LC1(APTR, EpCreate, AROS_LCA(struct TagItem *, (tags), A0), struct Library *, McpLibBase, 6, Mcp)
#define McpEpAddTool(ep, tags) \
    AROS_LC2(CONST_STRPTR, EpAddTool, AROS_LCA(APTR, (ep), A0), AROS_LCA(struct TagItem *, (tags), A1), \
             struct Library *, McpLibBase, 7, Mcp)
#define McpEpStart(ep) \
    AROS_LC1(CONST_STRPTR, EpStart, AROS_LCA(APTR, (ep), A0), struct Library *, McpLibBase, 8, Mcp)
#define McpEpStop(ep) \
    AROS_LC1(LONG, EpStop, AROS_LCA(APTR, (ep), A0), struct Library *, McpLibBase, 9, Mcp)
#define McpEpDispose(ep) \
    AROS_LC1(LONG, EpDispose, AROS_LCA(APTR, (ep), A0), struct Library *, McpLibBase, 10, Mcp)
#define McpEpQuery(ep, what) \
    AROS_LC2(IPTR, EpQuery, AROS_LCA(APTR, (ep), A0), AROS_LCA(ULONG, (what), D0), \
             struct Library *, McpLibBase, 11, Mcp)

/* Provider sessions: the endpoint's side, then the provider's (instead of the bench's mod_api).
 * 64-bit generations and serials go by pointer. */
#define McpEpSessionOpen(ep, tags) \
    AROS_LC2(APTR, EpSessionOpen, AROS_LCA(APTR, (ep), A0), AROS_LCA(struct TagItem *, (tags), A1), \
             struct Library *, McpLibBase, 26, Mcp)
#define McpEpSessionGone(s, ended) \
    AROS_LC2NR(void, EpSessionGone, AROS_LCA(APTR, (s), A0), AROS_LCA(LONG, (ended), D0), struct Library *, McpLibBase, 27, Mcp)
#define McpEpSessionQuery(s, what) \
    AROS_LC2(IPTR, EpSessionQuery, AROS_LCA(APTR, (s), A0), AROS_LCA(ULONG, (what), D0), struct Library *, McpLibBase, 28, Mcp)
#define McpEpSessionGen(s, out) \
    AROS_LC2(LONG, EpSessionGen, AROS_LCA(APTR, (s), A0), AROS_LCA(uint64_t *, (out), A1), struct Library *, McpLibBase, 29, Mcp)
#define McpProvTake(s, gen) \
    AROS_LC2(mcp_pcall *, ProvTake, AROS_LCA(mcp_session *, (s), A0), AROS_LCA(const uint64_t *, (gen), A1), \
             struct Library *, McpLibBase, 30, Mcp)
#define McpProvAnswer(c, serial, len, err) \
    AROS_LC4(LONG, ProvAnswer, AROS_LCA(mcp_pcall *, (c), A0), AROS_LCA(const uint64_t *, (serial), A1), \
             AROS_LCA(ULONG, (len), D0), AROS_LCA(LONG, (err), D1), struct Library *, McpLibBase, 31, Mcp)
#define McpProvClose(s, gen) \
    AROS_LC2(LONG, ProvClose, AROS_LCA(mcp_session *, (s), A0), AROS_LCA(const uint64_t *, (gen), A1), \
             struct Library *, McpLibBase, 32, Mcp)
#define McpProvOver(s, gen) \
    AROS_LC2(LONG, ProvOver, AROS_LCA(mcp_session *, (s), A0), AROS_LCA(const uint64_t *, (gen), A1), \
             struct Library *, McpLibBase, 33, Mcp)
#define McpProvWanted(c, serial) \
    AROS_LC2(LONG, ProvWanted, AROS_LCA(mcp_pcall *, (c), A0), AROS_LCA(const uint64_t *, (serial), A1), \
             struct Library *, McpLibBase, 34, Mcp)
#define McpProvSignal(s, gen) \
    AROS_LC2NR(void, ProvSignal, AROS_LCA(mcp_session *, (s), A0), AROS_LCA(const uint64_t *, (gen), A1), \
               struct Library *, McpLibBase, 35, Mcp)
/* The provider's task and the signals that wake it; set by the provider from that task once
 * it waits. The library signals, it never calls the provider's code. Forgotten once
 * McpProvClose has returned 1, or the session is gone. */
#define McpProvSetWake(s, gen, task, mask) \
    AROS_LC4(LONG, ProvSetWake, AROS_LCA(mcp_session *, (s), A0), AROS_LCA(const uint64_t *, (gen), A1), \
             AROS_LCA(struct Task *, (task), A2), AROS_LCA(ULONG, (mask), D0), struct Library *, McpLibBase, 36, Mcp)

/* Client calls. Run blocks its runner; Turn and Cancel can run in another
 * task. RUNNING includes teardown even when OUTCOME is already terminal.
 * Keep the handle and library open until all users have left the vectors.
 * Serialize disposal against new users and answer reads against the next run. */
#define McpCallCreate(tags) \
    AROS_LC1(APTR, CallCreate, AROS_LCA(struct TagItem *, (tags), A0), struct Library *, McpLibBase, 40, Mcp)
#define McpCallRun(c, method, tool, args) \
    AROS_LC4(LONG, CallRun, AROS_LCA(APTR, (c), A0), AROS_LCA(const char *, (method), A1), \
             AROS_LCA(const char *, (tool), A2), AROS_LCA(const char *, (args), A3), struct Library *, McpLibBase, 41, Mcp)
#define McpCallCancel(c, turn) \
    AROS_LC2(LONG, CallCancel, AROS_LCA(APTR, (c), A0), AROS_LCA(const uint64_t *, (turn), A1), struct Library *, McpLibBase, 42, Mcp)
#define McpCallQuery(c, what) \
    AROS_LC2(IPTR, CallQuery, AROS_LCA(APTR, (c), A0), AROS_LCA(ULONG, (what), D0), struct Library *, McpLibBase, 43, Mcp)
#define McpCallTurn(c, out) \
    AROS_LC2(LONG, CallTurn, AROS_LCA(APTR, (c), A0), AROS_LCA(uint64_t *, (out), A1), struct Library *, McpLibBase, 44, Mcp)
#define McpCallAnswer(c, text, len) \
    AROS_LC3(LONG, CallAnswer, AROS_LCA(APTR, (c), A0), AROS_LCA(const char **, (text), A1), AROS_LCA(ULONG *, (len), A2), \
             struct Library *, McpLibBase, 45, Mcp)
#define McpCallDispose(c) \
    AROS_LC1(LONG, CallDispose, AROS_LCA(APTR, (c), A0), struct Library *, McpLibBase, 46, Mcp)

/* AsyncSubmit returns MCPR_OK for admission (one result follows), or a
 * refusal. Take returns 1 once per result, 0 if empty. Release validates id.
 * Close stops admission and requests cancellation, returning 0 while work
 * or result storage remains. Continue draining and call Close again.
 * Close returns 1 on destruction, -1 on invalid owner. */
#define McpAsyncCreate(tags) \
    AROS_LC1(APTR, AsyncCreate, AROS_LCA(struct TagItem *, (tags), A0), struct Library *, McpLibBase, 54, Mcp)
#define McpAsyncSubmit(a, req, out) \
    AROS_LC3(LONG, AsyncSubmit, AROS_LCA(APTR, (a), A0), AROS_LCA(const struct McpAsyncRequest *, (req), A1), \
             AROS_LCA(uint64_t *, (out), A2), struct Library *, McpLibBase, 55, Mcp)
#define McpAsyncCancel(a, id) \
    AROS_LC2(LONG, AsyncCancel, AROS_LCA(APTR, (a), A0), AROS_LCA(const uint64_t *, (id), A1), struct Library *, McpLibBase, 56, Mcp)
#define McpAsyncTake(a, out) \
    AROS_LC2(LONG, AsyncTake, AROS_LCA(APTR, (a), A0), AROS_LCA(struct McpAsyncResult *, (out), A1), struct Library *, McpLibBase, 57, Mcp)
#define McpAsyncRelease(a, id) \
    AROS_LC2(LONG, AsyncRelease, AROS_LCA(APTR, (a), A0), AROS_LCA(const uint64_t *, (id), A1), struct Library *, McpLibBase, 58, Mcp)
#define McpAsyncClose(a) \
    AROS_LC1(LONG, AsyncClose, AROS_LCA(APTR, (a), A0), struct Library *, McpLibBase, 59, Mcp)

/* Discovery (ISSUE-0014). Run in the owner's task; Turn and Cancel from any task. */
#define McpFindCreate(tags) \
    AROS_LC1(APTR, FindCreate, AROS_LCA(struct TagItem *, (tags), A0), struct Library *, McpLibBase, 47, Mcp)
#define McpFindRun(f, ms) \
    AROS_LC2(LONG, FindRun, AROS_LCA(APTR, (f), A0), AROS_LCA(ULONG, (ms), D0), struct Library *, McpLibBase, 48, Mcp)
#define McpFindCancel(f, turn) \
    AROS_LC2(LONG, FindCancel, AROS_LCA(APTR, (f), A0), AROS_LCA(const uint64_t *, (turn), A1), struct Library *, McpLibBase, 49, Mcp)
#define McpFindTurn(f, out) \
    AROS_LC2(LONG, FindTurn, AROS_LCA(APTR, (f), A0), AROS_LCA(uint64_t *, (out), A1), struct Library *, McpLibBase, 50, Mcp)
#define McpFindCount(f) \
    AROS_LC1(LONG, FindCount, AROS_LCA(APTR, (f), A0), struct Library *, McpLibBase, 51, Mcp)
#define McpFindEntry(f, i, out) \
    AROS_LC3(LONG, FindEntry, AROS_LCA(APTR, (f), A0), AROS_LCA(ULONG, (i), D0), AROS_LCA(struct McpFound *, (out), A1), \
             struct Library *, McpLibBase, 52, Mcp)
#define McpFindDispose(f) \
    AROS_LC1(LONG, FindDispose, AROS_LCA(APTR, (f), A0), struct Library *, McpLibBase, 53, Mcp)

#define mcp_json_parse(t, n, nodes, cap, d) AROS_LC5(LONG, JParse, AROS_LCA(const char *, (t), A0), \
    AROS_LCA(ULONG, (n), D0), AROS_LCA(mcp_node *, (nodes), A1), AROS_LCA(LONG, (cap), D1), \
    AROS_LCA(mcp_doc *, (d), A2), struct Library *, McpLibBase, 37, Mcp)
#define mcp_json_str_eq(d, node, str, n) AROS_LC4(LONG, JStrEq, AROS_LCA(const mcp_doc *, (d), A0), \
    AROS_LCA(LONG, (node), D0), AROS_LCA(const char *, (str), A1), AROS_LCA(ULONG, (n), D1), \
    struct Library *, McpLibBase, 38, Mcp)
#define mcp_w_init(w, b, c) AROS_LC3NR(void, WInit, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(char *, (b), A1), \
    AROS_LCA(ULONG, (c), D0), struct Library *, McpLibBase, 39, Mcp)

#define mcp_w_obj(w) AROS_LC1NR(void, WObj, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 12, Mcp)
#define mcp_w_obj_end(w) AROS_LC1NR(void, WObjEnd, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 13, Mcp)
#define mcp_w_arr(w) AROS_LC1NR(void, WArr, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 14, Mcp)
#define mcp_w_arr_end(w) AROS_LC1NR(void, WArrEnd, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 15, Mcp)
#define mcp_w_key(w, k) AROS_LC2NR(void, WKey, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (k), A1), \
                                   struct Library *, McpLibBase, 16, Mcp)
#define mcp_w_str(w, s, n) AROS_LC3NR(void, WStr, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (s), A1), \
                                      AROS_LCA(ULONG, (n), D0), struct Library *, McpLibBase, 17, Mcp)
#define mcp_w_cstr(w, s) AROS_LC2NR(void, WCstr, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (s), A1), \
                                    struct Library *, McpLibBase, 18, Mcp)
#define mcp_w_latin1(w, s, n) AROS_LC3NR(void, WLatin1, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (s), A1), \
                                         AROS_LCA(ULONG, (n), D0), struct Library *, McpLibBase, 19, Mcp)
#define mcp_w_int(w, v) do { int64_t v_ = (v); \
    AROS_LC2NR(void, WInt, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const int64_t *, &v_, A1), \
               struct Library *, McpLibBase, 20, Mcp); } while (0)
#define mcp_w_bool(w, v) AROS_LC2NR(void, WBool, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(LONG, (v), D0), \
                                    struct Library *, McpLibBase, 21, Mcp)
#define mcp_w_null(w) AROS_LC1NR(void, WNull, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 22, Mcp)
#define mcp_json_get(d, o, k) AROS_LC3(LONG, JGet, AROS_LCA(const mcp_doc *, (d), A0), AROS_LCA(LONG, (o), D0), \
                                       AROS_LCA(const char *, (k), A1), struct Library *, McpLibBase, 23, Mcp)
#define mcp_json_int(d, n, out) AROS_LC3(LONG, JInt, AROS_LCA(const mcp_doc *, (d), A0), AROS_LCA(LONG, (n), D0), \
                                         AROS_LCA(int64_t *, (out), A1), struct Library *, McpLibBase, 24, Mcp)
#define mcp_json_str_copy(d, n, b, c) AROS_LC4(LONG, JStrCopy, AROS_LCA(const mcp_doc *, (d), A0), \
                                               AROS_LCA(LONG, (n), D0), AROS_LCA(char *, (b), A1), \
                                               AROS_LCA(ULONG, (c), D1), struct Library *, McpLibBase, 25, Mcp)
#endif
#endif
