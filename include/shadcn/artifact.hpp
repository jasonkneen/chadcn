// SPDX-License-Identifier: MIT
#pragma once
// C++23 (including FTL wasm32-wasi): declarative output for shadcn::InlineArtifact.
// Labels are plain text. Containers compose the markup returned by other helpers.
#include <cstdio>
#include <string>
#include <string_view>

namespace shadcn::artifact {
inline std::string escape(std::string_view value) {
    std::string out;
    for (char c : value) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '{': out += "&#123;"; break;
        case '}': out += "&#125;"; break;
        default: out += c;
        }
    }
    return out;
}
inline std::string badge(std::string_view value) { return "<Badge>" + escape(value) + "</Badge>"; }
inline std::string text(std::string_view value) { return "<p>" + escape(value) + "</p>"; }
inline std::string button(std::string_view value) { return "<Button>" + escape(value) + "</Button>"; }
inline std::string row(std::string_view children) {
    return "<div className=\"flex flex-row items-center gap-2\">" + std::string(children) + "</div>";
}
inline std::string progress(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    return "<Progress value=\"" + std::to_string(percent) + "\" />";
}
inline std::string card(std::string_view title, std::string_view description, std::string_view children) {
    std::string markup = "<Card><CardHeader><CardTitle>" + escape(title) + "</CardTitle>";
    if (!description.empty()) markup += "<CardDescription>" + escape(description) + "</CardDescription>";
    markup += "</CardHeader><CardContent>";
    markup += children;
    markup += "</CardContent></Card>";
    return markup;
}
// Graphs are declarative in the guest. The host creates the same editable
// shadcn::Canvas used by the workflow editor, not a screenshot of the graph.
inline std::string attribute(std::string_view value) {
    std::string result;
    for (char c : escape(value)) {
        if (c == '"') result += "&quot;";
        else result += c;
    }
    return result;
}
inline std::string node(std::string_view id, std::string_view title, int x, int y,
                        std::string_view description = {}) {
    return "<Node id=\"" + attribute(id) + "\" title=\"" + attribute(title) + "\" x=\"" +
        std::to_string(x) + "\" y=\"" + std::to_string(y) + "\" description=\"" + attribute(description) + "\" />";
}
inline std::string edge(std::string_view source, std::string_view target, std::string_view label = {}) {
    return "<Edge source=\"" + attribute(source) + "\" target=\"" + attribute(target) +
        "\" label=\"" + attribute(label) + "\" />";
}
inline std::string canvas(std::string_view children = {}, int height = 360, std::string_view preset = "essential") {
    return "<Canvas height=\"" + std::to_string(height) + "\" preset=\"" + attribute(preset) + "\">" +
        std::string(children) + "</Canvas>";
}
inline std::string sketch(int height = 280) {
    return "<Sketch height=\"" + std::to_string(height) + "\" />";
}
// Reference an installed, independently compiled native component by its
// public tag. This emits only data; the guest cannot supply a library path.
inline std::string widget(std::string_view tag, std::string_view label = {}) {
    if (tag.empty() || tag.front() < 'A' || tag.front() > 'Z') return {};
    for (char c : tag) if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) return {};
    return "<" + std::string(tag) + ">" + escape(label) + "</" + std::string(tag) + ">";
}
inline void render(std::string_view markup) {
    if (!markup.empty()) std::fwrite(markup.data(), 1, markup.size(), stdout);
}
} // namespace shadcn::artifact
