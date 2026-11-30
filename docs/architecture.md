# Candidate architecture
Preferred direction: native mcp.library with client and server roles, optional daemon and independent adapters. Compare library-only, daemon-only and hybrid deployments; measure memory, fault containment, activation and lifecycle. Library owns protocol mechanics and per-server tool registry; daemon may own global registry, activation, gateway and policy mediation. Applications own tool semantics. Exec message ports, signals, DOS, timer.device, bsdsocket.library and dnssd.library are candidate platform mechanisms. Reuse mdnsd rather than implement multicast DNS. See discovery.md for IETF draft. Direct library operation must be evaluated independently of daemon. A2A is adjacent research, not initial implementation scope. No architecture or ABI is frozen.

## Model and host independence
Keep inference, agent orchestration and MCP interoperability separate. Support local-only deployments without cloud services, including external local inference on an isolated LAN. An optional future native agent host is a consumer of mcp.library, not part of its core. OpenPets is a candidate desktop adapter, not a mandatory dependency.

## System versus application providers
Both OS services and applications may use the same native client/server infrastructure. Keep domain operations outside mcp.library. An optional System MCP Server can aggregate scoped adapters for Exec, DOS, Intuition, Workbench, networking, DNS-SD, USB and ARexx using public interfaces; investigate CAMD and AHI where appropriate. Do not introduce mandatory boot or kernel dependencies. Compare aggregated versus independently registered providers. See system-mcp.md.

## Future agent orchestration
An independent agent.library and/or agentd are exploratory names for shared orchestration and persistent agent execution, not committed deliverables or ABI. Responsibilities could include model-provider adapters, context, tool selection, execution loops, consent and scheduled work. Compare application-owned hosts, external hosts and shared native services. MCP must work without any agent host or LLM; a future host may consume mcp.library without embedding inference in it.
