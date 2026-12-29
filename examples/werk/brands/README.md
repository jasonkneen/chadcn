# Werk brand marks

`marks.txt` indexes `marks.png` left-to-right, top-to-bottom (16 columns, 96 px per cell).
The first ID on each line is the SVG basename; the rest are aliases. The atlas is a
transparent raster conversion of the following existing assets, not original artwork:

- By default: [Werk](https://github.com/n8n-io/werk) `apps/desktop/src/renderer/src/assets/provider-logos/<id>.svg`,
  collected from `https://models.dev/logos/<id>.svg` by Werk's `apps/desktop/scripts/update-provider-logos.mjs`.
  Includes OpenAI (also Codex), Anthropic, Google (Gemini), GitHub Copilot, DeepSeek,
  Fireworks AI, OpenCode, Ollama and LM Studio. Werk is Apache-2.0; no separate
  per-mark licenses were supplied in that directory. The repeated generic sparkle
  placeholder isn't a brand mark and is omitted. Regional plans share their parent
  mark when the source has only a placeholder.
- `qwen`: [Qwen Code](https://github.com/QwenLM/qwen-code) `packages/vscode-ide-companion/assets/sidebar-icon.svg` (Apache-2.0).
- `goose`: [Goose](https://github.com/block/goose) `documentation/static/img/goose.svg` (Apache-2.0).
- `claude`: [OpenCode](https://github.com/anomalyco/opencode) `packages/ui/src/assets/icons/file-types/claude.svg` (MIT, see below).
  The Claude product mark identifies Claude Code; Claude models use the Anthropic author mark.

[Apache-2.0 text](../../../LICENSES/werk-Apache-2.0.txt). Project licenses do not grant
trademark rights. Names and marks identify the corresponding services, remain the
property of their respective owners, and do not imply endorsement.

The checked-in Qt resources need no generator, network, SVG module or font at runtime.
To refresh offline, run `python3 examples/werk/brands/render.py [checkouts-directory]`
with Pillow, Playwright and Chrome installed. The directory defaults to the parent
of this repository and should contain `werk`, `goose`, `qwen-code` and `opencode`.
The script renders the SVGs in isolation, trims margins, fits each shape to the cell
without stretching and retains coverage for tinting with the current foreground.

## OpenCode MIT License

Copyright (c) 2025 opencode

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
