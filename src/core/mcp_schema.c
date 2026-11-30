#include "mcp_schema.h"
#include <string.h>

enum { T_OBJECT = 1, T_ARRAY = 2, T_STRING = 4, T_INTEGER = 8, T_NUMBER = 16, T_BOOLEAN = 32 };

static int type_of(const mcp_doc *s, int obj)
{
    static const struct { const char *n; int t; } k[] = {
        { "object", T_OBJECT }, { "array", T_ARRAY }, { "string", T_STRING },
        { "integer", T_INTEGER }, { "number", T_NUMBER }, { "boolean", T_BOOLEAN } };
    int v = mcp_json_get(s, obj, "type");
    size_t i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++)
        if (mcp_json_str_eq(s, v, k[i].n, strlen(k[i].n))) return k[i].t;
    return 0;
}

static int is_type(const mcp_doc *d, int n, int t) { return d->nodes[n].type == t; }

/* Array of unique strings. */
static int string_set(const mcp_doc *s, int arr, int allow_empty)
{
    int i, j, end;
    if (!is_type(s, arr, MCP_J_ARR)) return 0;
    end = s->nodes[arr].end;
    if (end == arr + 1) return allow_empty;
    for (i = arr + 1; i < end; i = s->nodes[i].end) {
        if (!is_type(s, i, MCP_J_STR)) return 0;
        for (j = arr + 1; j < i; j = s->nodes[j].end)
            if (mcp_json_str_eq_node(s, i, s, j)) return 0;
    }
    return 1;
}

static int keyword(const mcp_doc *s, int k, const char *name)
{
    return mcp_json_str_eq(s, k, name, strlen(name));
}

/* Depth is bounded by MCP_JSON_MAX_DEPTH in the parser. */
static const char *check(const mcp_doc *s, int obj, int root)
{
    const char *why;
    int k, end, type, c;

    if (!is_type(s, obj, MCP_J_OBJ)) return "schema must be an object";
    type = type_of(s, obj);
    if (!type) return "schema needs a single supported type";
    if (root && type != T_OBJECT) return "root type must be object";
    end = s->nodes[obj].end;

    for (k = obj + 1; k < end; k = s->nodes[k + 1].end) {
        int v = k + 1;
        int64_t n;
        if (keyword(s, k, "type") || keyword(s, k, "default")) continue;
        if (keyword(s, k, "title") || keyword(s, k, "description")) {
            if (!is_type(s, v, MCP_J_STR)) return "annotation must be a string";
        } else if (root && keyword(s, k, "$schema")) {
            if (!keyword(s, v, "https://json-schema.org/draft/2020-12/schema"))
                return "unsupported schema dialect";
        } else if (type == T_OBJECT && keyword(s, k, "properties")) {
            if (!is_type(s, v, MCP_J_OBJ)) return "properties must be an object";
            for (c = v + 1; c < s->nodes[v].end; c = s->nodes[c + 1].end)
                if ((why = check(s, c + 1, 0)) != NULL) return why;
        } else if (type == T_OBJECT && keyword(s, k, "required")) {
            if (!string_set(s, v, 1)) return "required must be unique strings";
        } else if (type == T_OBJECT && keyword(s, k, "additionalProperties")) {
            if (!is_type(s, v, MCP_J_TRUE) && !is_type(s, v, MCP_J_FALSE))
                return "additionalProperties must be boolean";
        } else if (type == T_ARRAY && keyword(s, k, "items")) {
            if ((why = check(s, v, 0)) != NULL) return why;
        } else if (type == T_STRING && keyword(s, k, "enum")) {
            if (!string_set(s, v, 0)) return "enum must be unique strings";
        } else if (type == T_INTEGER && (keyword(s, k, "minimum") || keyword(s, k, "maximum"))) {
            if (!is_type(s, v, MCP_J_NUM) || mcp_json_int(s, v, &n) != MCP_INT_OK)
                return "bound must be a 64-bit integer";
        } else if ((type == T_STRING && (keyword(s, k, "minLength") || keyword(s, k, "maxLength"))) ||
                   (type == T_ARRAY && (keyword(s, k, "minItems") || keyword(s, k, "maxItems")))) {
            if (!is_type(s, v, MCP_J_NUM) || mcp_json_int(s, v, &n) != MCP_INT_OK || n < 0)
                return "size bound must be a non-negative integer";
        } else
            return "unsupported schema keyword";
    }
    return NULL;
}

const char *mcp_schema_check(const mcp_doc *s) { return check(s, 0, 1); }

static int limit(const mcp_doc *s, int obj, const char *name, int64_t *out)
{
    int v = mcp_json_get(s, obj, name);
    if (v < 0) return 0;
    return mcp_json_int(s, v, out) == MCP_INT_OK;
}

static int find_key(const mcp_doc *d, int obj, const mcp_doc *kd, int kn)
{
    int k, end;
    if (obj < 0) return -1;
    end = d->nodes[obj].end;
    for (k = obj + 1; k < end; k = d->nodes[k + 1].end)
        if (mcp_json_str_eq_node(d, k, kd, kn)) return k;
    return -1;
}

static const char *size_ok(const mcp_doc *s, int obj, const char *lo, const char *hi, int64_t n)
{
    int64_t b;
    if (limit(s, obj, lo, &b) && n < b) return "too short";
    if (limit(s, obj, hi, &b) && n > b) return "too long";
    return NULL;
}

static const char *validate(const mcp_doc *s, int obj, const mcp_doc *d, int node, int *key)
{
    const mcp_node *n = &d->nodes[node];
    const char *why;
    int c, v;

    switch (type_of(s, obj)) {
    case T_OBJECT: {
        int props = mcp_json_get(s, obj, "properties");
        int closed, req = mcp_json_get(s, obj, "required");
        if (n->type != MCP_J_OBJ) return "expected object";
        v = mcp_json_get(s, obj, "additionalProperties");
        closed = v >= 0 && s->nodes[v].type == MCP_J_FALSE;
        if (req >= 0)
            for (c = req + 1; c < s->nodes[req].end; c = s->nodes[c].end)
                if (find_key(d, node, s, c) < 0) { *key = c; return "missing required property"; }
        for (c = node + 1; c < n->end; c = d->nodes[c + 1].end) {
            int p = find_key(s, props, d, c);
            if (p < 0) {
                if (closed) { *key = -1; return "unexpected property"; }
                continue;
            }
            *key = p;
            if ((why = validate(s, p + 1, d, c + 1, key)) != NULL) return why;
        }
        return NULL;
    }
    case T_ARRAY: {
        int64_t count = 0;
        int items = mcp_json_get(s, obj, "items");
        if (n->type != MCP_J_ARR) return "expected array";
        for (c = node + 1; c < n->end; c = d->nodes[c].end) count++;
        if ((why = size_ok(s, obj, "minItems", "maxItems", count)) != NULL) return why;
        if (items >= 0)
            for (c = node + 1; c < n->end; c = d->nodes[c].end)
                if ((why = validate(s, items, d, c, key)) != NULL) return why;
        return NULL;
    }
    case T_STRING:
        if (n->type != MCP_J_STR) return "expected string";
        if ((why = size_ok(s, obj, "minLength", "maxLength",
                           (int64_t)mcp_json_str_chars(d, node))) != NULL) return why;
        v = mcp_json_get(s, obj, "enum");
        if (v < 0) return NULL;
        for (c = v + 1; c < s->nodes[v].end; c = s->nodes[c].end)
            if (mcp_json_str_eq_node(s, c, d, node)) return NULL;
        return "value not in enum";
    case T_INTEGER: {
        int64_t val = 0, b;
        int r;
        if (n->type != MCP_J_NUM) return "expected integer";
        r = mcp_json_int(d, node, &val);
        if (r == MCP_INT_NOT_INTEGRAL) return "expected integer";
        if (limit(s, obj, "minimum", &b) && (r == MCP_INT_BELOW || (r == MCP_INT_OK && val < b)))
            return "below minimum";
        if (limit(s, obj, "maximum", &b) && (r == MCP_INT_ABOVE || (r == MCP_INT_OK && val > b)))
            return "above maximum";
        return NULL;
    }
    case T_NUMBER:
        return n->type == MCP_J_NUM ? NULL : "expected number";
    case T_BOOLEAN:
        return n->type == MCP_J_TRUE || n->type == MCP_J_FALSE ? NULL : "expected boolean";
    }
    return "unsupported schema";
}

const char *mcp_schema_validate(const mcp_doc *s, const mcp_doc *d, int node, int *key)
{
    *key = -1;
    return validate(s, 0, d, node, key);
}
