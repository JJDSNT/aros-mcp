# Research gates
1. Inventory native interfaces and upstream dependencies; audit candidate source and licenses.
2. Compare portable core prototypes and memory bounds; establish protocol revision compatibility and conformance baseline.
3. Validate native asynchronous client/server lifecycle and transport; only then propose library ABI.
4. Investigate DNS-SD using dnssd.library and current IETF agent discovery draft; test network changes and interoperability.
5. Compare optional daemon, registry, activation, gateway and security policy with direct library use.
6. Prototype scoped MIDIHub adapter and ARexx bridge; validate native ownership and real-time separation.
7. Review portability, security, upstream integration and documentation before stabilization.
Gates are candidate research sequence, not committed delivery schedule. No implementation-ready claims.

## Additional system integration gate
Inventory OS-facing read-only tools and public APIs; audit AmiMCP source, licensing and AROS compatibility; prototype an optional System MCP Server only after core lifecycle and security contracts are validated. Validate application SDK separately. Record agent.library/agentd as future independent orchestration research, not a prerequisite or committed MCP implementation.
