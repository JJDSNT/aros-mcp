/* What an AROS binary was built for, appended to its $VER string. An AROS binary runs only on a
 * system whose SDK matches: struct Task with or without tc_SpinLock (which moves every struct
 * Process field), and on x86_64 the library base in r12 or as the last C argument. Both break at
 * run time, not at link time. tools/build-aros.sh sets MCP_BUILD from the SDK it builds against
 * (target/task layout/library-base convention); "version mcpserver" then shows it. */
#ifndef MCP_BUILD_H
#define MCP_BUILD_H
#ifndef MCP_BUILD
#define MCP_BUILD "unstamped"
#endif
#define MCP_VER(name_ver_date) "\0$VER: " name_ver_date " [" MCP_BUILD "]"
#endif
