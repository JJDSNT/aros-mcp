import assert from "node:assert/strict";
import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StdioClientTransport } from "@modelcontextprotocol/sdk/client/stdio.js";
import { Server } from "@modelcontextprotocol/sdk/server/index.js";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";
import { CallToolRequestSchema } from "@modelcontextprotocol/sdk/types.js";

if (process.argv[2] === "--server") {
    const server = new Server({ name: "stdio-reference", version: "1" }, { capabilities: { tools: {} } });
    server.setRequestHandler(CallToolRequestSchema, async ({ params }) => {
        assert.equal(params.name, "echo");
        return { content: [{ type: "text", text: "echo" }], structuredContent: { args: params.arguments } };
    });
    await server.connect(new StdioServerTransport());
} else {
    const client = new Client({ name: "stdio-reference", version: "1" });
    try {
        await client.connect(new StdioClientTransport({ command: process.argv[2] }));
        assert.ok((await client.listTools()).tools.some(({ name }) => name === "echo"));
        const result = await client.callTool({ name: "echo", arguments: { n: 2, s: "éé" } });
        assert.deepEqual(result.structuredContent, { args: { n: 2, s: "éé" } });
    } finally {
        await client.close();
    }
}
