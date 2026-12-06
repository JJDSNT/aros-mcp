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

## AmiMCP upstream findings
The upstream [README](https://github.com/thomas-luebker/amimcp) documents a Python stdio JSON-RPC MCP server on a PC/Mac and a native C amiagent daemon using a separate framed TCP protocol, optional AmiSSL TLS, and a reported ~85 KB 68000 binary. The author reports hardware testing on A4000/060. Tools cover DOS, files, system information, screenshots, input, Intuition/GadTools semantic inspection, menus and ARexx; native GadTools/MUI monitors use local IPC. Apache-2.0 with third-party exceptions. Investigate source and API compatibility before reuse; no AROS build or code-level reuse audit yet. Its arbitrary command execution, plaintext defaults and TLS fallback are not proposed AROS security defaults. Preserve optional bridge interoperability as a research alternative to native MCP, not a requirement.

## cMCP modern-path reuse assessment
Upstream README confirms MIT, C11 and dual revision support since v0.11.0 (2026-07-28 and 2025-11-25), including server/discover and modern Streamable HTTP. The review supplied by Claude identifies json.c, schema.c, http_parser.c and modern protocol modules as selective reuse candidates; pthread_once and regex cache locking need native equivalents or redesign. It identifies server.c, client.c and transport_http.c as heavily POSIX-thread-dependent; investigate native replacement rather than blind porting. Fork/pipes and curl dependencies need separate treatment. These source-level observations are reviewer findings, not an independently reproduced audit. Pin upstream commit and verify actual dependencies, license notices, regex semantics (POSIX ERE versus required JSON Schema behavior), libc availability and memory costs. Do not silently skip pattern validation. cMCP lacks native TLS by design; evaluate gateway and native options separately. Compare modern-only extraction against fresh implementation using wire fixtures and footprint measurements. No dependency selected yet. **2026-12-06 (ISSUE-0021 D0)**: v0.12.0 `68ebf1d` read and its modules compiled for m68k; decision: no cMCP source enters the tree (its era code works on an allocated JSON tree beside ours); its era rules, byte-identical criterion and dual-era conformance method (Python SDK 2.3.0 witness) are reused ([D0](../AI_context/research/2026-12-06-dual-era-d0.md)).
