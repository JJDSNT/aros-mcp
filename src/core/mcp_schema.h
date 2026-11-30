/* Closed subset of JSON Schema 2020-12 for tool arguments. Anything outside
 * the subset fails registration, so no constraint is ever silently ignored. */
#ifndef MCP_SCHEMA_H
#define MCP_SCHEMA_H
#include "mcp_json.h"

/* NULL when the schema lies in the subset, else a static reason. */
const char *mcp_schema_check(const mcp_doc *schema);

/* NULL when valid, else a static reason; *key is the schema property-name
 * node the reason refers to, or -1. */
const char *mcp_schema_validate(const mcp_doc *schema, const mcp_doc *inst, int node, int *key);

#endif
