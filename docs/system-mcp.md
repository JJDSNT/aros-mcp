# System MCP Server

Status: proposed deliverable; no implementation yet.

Expose authorized OS capabilities through the same mcp.library used by applications. Prefer optional user-space providers using public APIs; no mandatory kernel or boot dependency. Compare one aggregate server with independently registered providers.

| Domain | Initial read-only candidates | Mutating operations requiring separate authorization |
|---|---|---|
| Exec | Task and memory inventory | Task control |
| DOS | Volumes, assigns, scoped directory metadata | File changes, process execution |
| Intuition / Workbench | Screen and window inventory, supported gadget/menu metadata | Input injection, desktop operations |
| TCP/IP / DNS-SD | Interfaces, service discovery, connection diagnostics | Network configuration |
| USB / AHI / CAMD | Device and endpoint capabilities where public APIs permit | Device and routing changes |
| ARexx | Explicitly described application commands | Scoped script execution |

Study [AmiMCP](https://github.com/thomas-luebker/amimcp) as an existing Amiga control implementation. Its Python MCP server is external; amiagent is a native C daemon speaking a distinct TCP protocol. Evaluate reusable OS-facing code, licensing, native API compatibility, object lifetimes and memory costs. Do not assume its AmigaOS hardware tests prove AROS compatibility. Preserve semantic UI limitations for custom-drawn widgets. Avoid unrestricted shell, ARexx or input tools by default. Authentication and per-tool authorization are distinct from discovery; AROS shared address space limits isolation guarantees.

Agent orchestration (possible agent.library or agentd) is independent research, not required for system or application providers. External agents may call the native server directly. Validate read-only tools first, then scoped mutations with explicit consent and audit. See architecture.md, security.md and validation.md.
