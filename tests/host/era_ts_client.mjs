// era_ts_client.mjs URL - ISSUE-0021: the TypeScript SDK's client (legacy, 2025-11-25 handshake
// over Streamable HTTP) against our server: initialize, tools/list, tools/call, with the SDK's own
// validation of every answer. Prints one JSON line with what it saw; exit 0 when all went through.
import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StreamableHTTPClientTransport } from "@modelcontextprotocol/sdk/client/streamableHttp.js";
const url = new URL(process.argv[2]);
const out = { ok: false };
try {
  const client = new Client({ name: "era-ts", version: "1.0" });
  const transport = new StreamableHTTPClientTransport(url);
  await client.connect(transport);
  out.version = transport.protocolVersion ?? null;
  out.session = transport.sessionId ?? null;
  out.server = client.getServerVersion();
  const tools = await client.listTools();
  out.tools = tools.tools.map((t) => t.name);
  const r = await client.callTool({ name: "list_volumes", arguments: {} });
  out.call = { isError: r.isError ?? false, text: r.content?.[0]?.text ?? null, structured: r.structuredContent ?? null };
  const bad = await client.callTool({ name: "list_volumes", arguments: { x: 1 } });
  out.bad = bad.isError ?? false;
  if (out.tools.includes("p_echo")) {            // our host fixture: answered later by a provider
    const d = await client.callTool({ name: "p_echo", arguments: { k: 1 } });
    out.deferred = d.structuredContent ?? null;
  }
  await client.close();
  out.ok = true;
} catch (e) {
  out.error = String(e && e.message ? e.message : e).slice(0, 300);
}
console.log(JSON.stringify(out));
process.exit(out.ok ? 0 : 1);
