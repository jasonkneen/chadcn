This standalone application adapts the screens, interaction patterns, design tokens
and mark of [n8n Werk by n8n Labs and contributors](https://github.com/n8n-io/werk/tree/2aca1a0abe92d7561ef24b1114fd16d0b3dc2807).
See [Apache-2.0](../../LICENSES/werk-Apache-2.0.txt). Changes: native C++/Qt
reimplementation, local workspace storage, AppKit/WebKit host, and Qt WebAssembly
web entry point replacing the React renderer and Electron host. The ACP adaptation
includes the Models / Provider settings flow, host settings-store, thread defaults,
model formatting and a subset of the HTTP host protocol; CLI profiles replace
provider-specific API key and subscription management.
The n8n name and symbol identify the UI being demonstrated; this is not an official
n8n distribution. The app uses the library's [Geist](../../LICENSES/Geist-OFL.txt)
font and [Lucide](../../LICENSES/lucide-ISC.txt) glyphs. Qt and WebKit are supplied
by the respective build kits and operating system.
