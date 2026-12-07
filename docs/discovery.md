# Discovery
Explicit native integration direction: reuse dnssd.library and mdnsd, not a new mDNS stack.
Normative foundations: [RFC 6762](https://www.rfc-editor.org/rfc/rfc6762) and [RFC 6763](https://www.rfc-editor.org/rfc/rfc6763).
Track [Zero-Configuration Agent Discovery](https://datatracker.ietf.org/doc/draft-jakab-dawn-agent-discovery-mdns/), including [revision 01](https://datatracker.ietf.org/doc/html/draft-jakab-dawn-agent-discovery-mdns-01). This is an Internet-Draft, not an approved RFC. Investigate proposed _agents._tcp, _mcp._sub._agents._tcp and proto=mcp / proto=a2a TXT metadata against the exact current draft before implementation. Compare existing mcpd _mcp._tcp convention; do not freeze either convention prematurely.
Separate local registry (active providers), installed manifests, network discovery and MCP semantic enumeration. Test publish/browse/resolve/remove, multiple interfaces, IPv4/IPv6-only and dual stack, reconfiguration, TTL expiry, collisions, cancellation and bounded event queues. Resolve advertised endpoint and validate transport/auth independently. Discovery never grants trust. No credentials in TXT. Explicit user policy for advertisement and remote access.

## Following discovery over time (ISSUE-0024 O6, 2026-12-07)

`McpFind` (mcp.library) takes one snapshot per run. A client that wants to follow changes polls
it; the maintainer chose polling over a change-notification ABI.

- **Generic pieces:**
  - [`src/core/mcp_disc`](../src/core/mcp_disc.h): a bounded directory across runs. One entry per
    endpoint (`https://address:port/path`), whatever names announce it. Its events are added,
    changed, removed and dropped.
  - [`src/app/mcp_watch`](../src/app/mcp_watch.h): a process of its own polling `McpFindRun`. It
    can be cancelled at once.
  - `mcpdiscover WATCH` prints the events.
- **https only:** a discovered endpoint is https, as the draft says. A plaintext lab endpoint is
  configured by hand and never inferred from an announcement.
- **Since O6,** a find follows as many instances in one run as it keeps (`MCPD_Max`, at most 256);
  before that it was a fixed 16.
- Evidence: [the O6 note](../AI_context/research/2026-12-07-opencode-o6.md).
