# server/: AROS as an MCP server for the OpenCode engine

The bridge and its programs. Architecture, guarantees, build, configuration and benches are in
the [top README](../README.md).

| File | Role |
|---|---|
| `oca_core.[ch]` | MCP for the engine's client-MCP route: catalog, slots, generations, outcomes, effects, BUSY with a structured `refused` event. Transport-free; host unit test `tests/host/test_oca.c`. |
| `oca_bridge.[ch]` | The net task: plat, the bounded worker pool (one worker per slot), reconnects with backoff, the catalog from the native endpoint. One implementation for AROS and the host. Bench-only gates (`test_gate`, NULL in production) for deterministic cancellation. |
| `oca_caller_lib.c` | AROS: each worker's call through `mcp.library` (`McpCallCreate`, cancel through the library; TLS with `MCPC_TlsCA`). |
| `oca_caller_host.c` | Host: the same contract over the core's `mcp_run_call`, for the benches; TLS through the core's verified client when built with `MCP_TLS`. |
| `oca_link.[ch]` | The engine's WebSocket through the OpenCode4Aros port's own `oc_ws` (libcurl), `ws://` or `wss://` with a CA file. Refuses to start without random bytes from OpenSSL. The only transport-aware file. |
| `oca_front.[ch]` | AROS: runs the bridge on a process of its own, hands its events to a window through a bounded ring and one signal. Used by `mcpattach` and by the patched app. |
| `mcpattach.c` | AROS: a standalone Zune front end (and `NOGUI`), with test automation through a command file. |
| `ocabridge.c` | Host: the bridge as a program printing JSON events, for `tests/opencode/bridge_check.py` and `o51_check.py`. |
