# Research repertoire
References are candidates, not selected dependencies. Prior discussions reviewed documentation for cMCP, mcpd and SupaMCP; no AROS builds or independent benchmarks exist.
| Reference | Investigation |
|---|---|
| [cMCP](https://github.com/Simon-oid/cMCP) | C11 client/server, modular JSON/RPC/schema, POSIX threads and HTTP client curl dependency; assess reusable platform-independent modules and license |
| [mcpd](https://github.com/quantumnic/mcpd) | Embedded C++ architecture, ArduinoJson, mDNS and external bridge; reported memory estimates not AROS measurements |
| [SupaMCP](https://github.com/nxtreaming/SupaMCP) | C99 modular core and gateway, POSIX dependencies |
| [mjson](https://github.com/cesanta/mjson) | Compact JSON-RPC candidate; audit license and bounds |
| [coreJSON](https://github.com/FreeRTOS/coreJSON), [jsmn](https://github.com/zserge/jsmn) | Minimal parser alternatives |
| [amimcp](https://github.com/thomas-luebker/amimcp) | External MCP bridge to native Amiga agent; investigate ARexx and classic hardware |
| [Windows MCP](https://learn.microsoft.com/en-us/windows/ai/mcp/overview) | OS registry, proxy and permission concepts |
| [D-Bus](https://dbus.freedesktop.org/doc/dbus-specification.html) | Service names, introspection and activation |
| [XDG Desktop Portal](https://flatpak.github.io/xdg-desktop-portal/) | Mediated desktop permissions |
| [MCP Registry](https://github.com/modelcontextprotocol/registry) | Catalog distinct from local discovery |
| [A2A](https://a2a-protocol.org/) | Agent collaboration, distinct from tool access |
| [IETF agent discovery draft](https://datatracker.ietf.org/doc/draft-jakab-dawn-agent-discovery-mdns/) | DNS-SD discovery of MCP/A2A; not RFC |
| [MCP specification](https://modelcontextprotocol.io/specification/) | Verify supported revisions and normative requirements |
| [Inspector](https://github.com/modelcontextprotocol/inspector), [Conformance](https://github.com/modelcontextprotocol/conformance) | External interoperability tests |
| [MusicMCP](https://github.com/gmoddev/MusicMCP), [MCP Music Studio](https://github.com/linxule/mcp-music-studio) | Structured musical tools and interactive sessions |
| [osc-bridge](https://github.com/roomi-fields/osc-bridge), [mcp-midi-controller](https://github.com/teemow/mcp-midi-controller) | Hardware control and semantic adapters |
| [Windows MIDI Services](https://github.com/microsoft/MIDI), [ALSA sequencer](https://www.alsa-project.org/alsa-doc/alsa-lib/seq.html) | Native endpoint and scheduling boundaries |
Audit exact revisions, licenses, dependencies, protocol coverage and source before adoption. Project-reported metrics are not independently verified.

## Desktop agent integration
[OpenPets](https://github.com/OpenPetsHQ/openpets) (MIT upstream): desktop companion, plugin SDK, provider abstraction, agent events, MCP server and separate remote-control protocol. Study upstream architecture and agent integration documentation for native adapters, leases, nonblocking events and privacy. AROS port source and feature parity remain unverified. [Ollama](https://github.com/ollama/ollama), [llama.cpp](https://github.com/ggml-org/llama.cpp), [LM Studio](https://lmstudio.ai/) and [vLLM](https://github.com/vllm-project/vllm) are external inference ecosystem references, not dependencies.
