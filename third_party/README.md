# Third-party sources

Vendored unmodified, each under its own licence (all MIT), and built into the
`argus` binary. Only the C sources a build needs are kept: the generated
`parser.c`, the hand-written `scanner.c` where the grammar has one, and the
headers they include.

| Directory | Project | Version | Licence |
|---|---|---|---|
| `tree-sitter/` | https://github.com/tree-sitter/tree-sitter, `lib/` | 0.27.3 | MIT |
| `tree-sitter-c/` | https://github.com/tree-sitter/tree-sitter-c | 0.24.2 | MIT |
| `tree-sitter-cpp/` | https://github.com/tree-sitter/tree-sitter-cpp | 0.23.4 | MIT |
| `tree-sitter-javascript/` | https://github.com/tree-sitter/tree-sitter-javascript | 0.25.0 | MIT |
| `tree-sitter-typescript/` | https://github.com/tree-sitter/tree-sitter-typescript | 0.23.2 | MIT |
| `tree-sitter-rust/` | https://github.com/tree-sitter/tree-sitter-rust | 0.24.2 | MIT |
| `tree-sitter-python/` | https://github.com/tree-sitter/tree-sitter-python | 0.25.0 | MIT |
| `tree-sitter-bash/` | https://github.com/tree-sitter/tree-sitter-bash | 0.25.1 | MIT |

The WebAssembly support of tree-sitter (`lib/src/wasm/`) is left out; the
library is built without `TREE_SITTER_FEATURE_WASM`.
