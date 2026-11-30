/* Bounded JSON reader and writer. Internal prototype, not a public ABI.
 * Neither side allocates: the caller supplies every buffer. */
#ifndef MCP_JSON_H
#define MCP_JSON_H

#include <stddef.h>
#include <stdint.h>

#define MCP_JSON_MAX_DEPTH 16
#define MCP_JSON_MAX_INPUT 0x1000000u

typedef struct { const char *p; size_t n; } mcp_span;

enum { MCP_J_NULL, MCP_J_FALSE, MCP_J_TRUE, MCP_J_NUM, MCP_J_STR, MCP_J_ARR, MCP_J_OBJ };

/* Preorder. Children of i start at i+1; the sibling of i is nodes[i].end.
 * Objects alternate key and value nodes. Offsets cover the raw lexeme,
 * including quotes for strings. */
typedef struct {
    uint32_t off, len;
    uint16_t end;
    uint8_t type;
} mcp_node;

typedef struct {
    const char *text;
    const mcp_node *nodes;
    int count;
} mcp_doc;

enum { MCP_JSON_OK = 0, MCP_JSON_SYNTAX = -1, MCP_JSON_LIMIT = -2 };

/* Strict RFC 8259 and UTF-8; duplicate keys (after unescaping) and lone
 * surrogates are syntax errors. Text must outlive the document. */
int mcp_json_parse(const char *text, size_t len, mcp_node *nodes, int cap, mcp_doc *doc);

int mcp_json_get(const mcp_doc *d, int obj, const char *key);      /* value node or -1 */
int mcp_json_str_eq(const mcp_doc *d, int node, const char *s, size_t n);
int mcp_json_str_eq_node(const mcp_doc *a, int na, const mcp_doc *b, int nb);
size_t mcp_json_str_chars(const mcp_doc *d, int node);             /* code points */
/* Decoded copy; returns length or -1 when it does not fit. Not terminated. */
long mcp_json_str_copy(const mcp_doc *d, int node, char *buf, size_t cap);
mcp_span mcp_json_raw(const mcp_doc *d, int node);

enum { MCP_INT_OK = 0, MCP_INT_NOT_INTEGRAL = 1, MCP_INT_ABOVE = 2, MCP_INT_BELOW = 3 };
/* Exact and float-free. 1.0 and 1e2 are integers, as in JSON Schema. */
int mcp_json_int(const mcp_doc *d, int node, int64_t *out);

typedef struct {
    char *buf;
    size_t cap, len;
    uint32_t is_obj, has_item;      /* one bit per nesting level */
    uint8_t depth, after_key, done, err, raw;
} mcp_writer;

enum { MCP_W_OK, MCP_W_FULL, MCP_W_MISUSE, MCP_W_BAD_UTF8 };   /* sticky err */

void mcp_w_init(mcp_writer *w, char *buf, size_t cap);
void mcp_w_obj(mcp_writer *w);
void mcp_w_obj_end(mcp_writer *w);
void mcp_w_arr(mcp_writer *w);
void mcp_w_arr_end(mcp_writer *w);
void mcp_w_key(mcp_writer *w, const char *key);
void mcp_w_str(mcp_writer *w, const char *s, size_t n);        /* UTF-8, checked */
void mcp_w_cstr(mcp_writer *w, const char *s);
void mcp_w_latin1(mcp_writer *w, const char *s, size_t n);     /* native AROS text */
void mcp_w_int(mcp_writer *w, int64_t v);
void mcp_w_bool(mcp_writer *w, int v);
void mcp_w_null(mcp_writer *w);
void mcp_w_raw(mcp_writer *w, mcp_span json);                  /* a tool's is checked before it goes out */

#endif
