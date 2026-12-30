# chadcn catalog

From the checkout root with Node 22 or later, run
`npm ci --prefix tools/mcp --ignore-scripts` and `npm test --prefix tools/mcp`.
Add this entry to the MCP client, replacing the path with the absolute path to
this checkout. The working directory can be any project.

```json
{
  "mcpServers": {
    "chadcn": {
      "command": "node",
      "args": ["/absolute/path/to/chadcn/tools/mcp/catalog.mjs"]
    }
  }
}
```

For Codex, the equivalent command from the repository root is
`codex mcp add chadcn -- node "$PWD/tools/mcp/catalog.mjs"`.

Existing clients can keep their local server alias. The tool names remain unchanged.

1. Call `shadcn_search` with `{"query":"Canvas"}`. An empty query lists headers.
   Use offset for subsequent pages of 40. Results include both C++ types and
   header-only artifact functions. Check the namespace and link the returned target. For example, Canvas uses shadcn::canvas and Button uses shadcn::base.
2. Call `shadcn_header` with the returned file and line, for example
   `{"file":"canvas.hpp","line":150}`. Each call reads up to 80 lines.
3. Call `shadcn_integration` with `{}` for build and link instructions.

This server reads the checkout's public headers, version and integration guide.
It uses declaration patterns, so for free functions, aliases, nested types or
overloads inspect the header directly. A source hit does not guarantee that a
particular SDK was built with that component. The server exposes no command
execution, agent configuration, secret store or network listener.
