const search = document.querySelector("#search");
const filters = document.querySelector("#filters");
const results = document.querySelector("#results");
const notice = document.querySelector("#notice");
const count = document.querySelector("#count");
const pages = [
  ["components", "Components"],
  ["elements", "AI Elements"],
  ["workflow", "Workflow editor"],
  ["werk", "Werk workspace"],
  ["collections", "Collections"],
  ["blocks", "Blocks"],
  ["themes", "Themes & core"],
  ["chat", "Chat transcript"],
  ["apps", "Apps"],
  ["studio", "C++ Studio"],
  ["agent-chat", "Agent Chat"],
  ["agent-composer", "Agent Composer"],
];
const icons = [
  "M3 3h7v7H3zM14 3h7v7h-7zM3 14h7v7H3zM14 14h7v7h-7z",
  "M12 3q0 9 9 9-9 0-9 9 0-9-9-9 9 0 9-9Z",
  "M3 3h6v6H3zM15 15h6v6h-6zM6 9v6q0 3 3 3h6",
  "M2 4h20v16H2zM2 9h20M9 9v11",
];
const title = (slug) =>
  slug
    .split("-")
    .map((word) =>
      ["ai", "otp", "jsx"].includes(word) ? word.toUpperCase() : word[0].toUpperCase() + word.slice(1),
    )
    .join(" ");

function directory({ components, werk, collections }) {
  const groups = {
    Gallery: pages,
    Components: [],
    "AI Elements": [],
    Blocks: [],
    Werk: werk.map((id) => [id, title(id.slice(5))]),
    Collections: collections,
  };
  for (const id of components) {
    const group = id.startsWith("ai-") ? "AI Elements" : id.startsWith("block-") ? "Blocks" : "Components";
    groups[group].push(["component-" + id, title(id.replace(/^block-/, ""))]);
  }
  let active = "All";
  function render() {
    const query = search.value.trim().toLowerCase().replaceAll("-", " ");
    let total = 0;
    results.replaceChildren();
    for (const button of filters.children) button.setAttribute("aria-pressed", button.textContent === active);
    for (const [group, entries] of Object.entries(groups)) {
      if (active !== "All" && active !== group) continue;
      const grid = document.createElement("div");
      grid.className = "grid";
      for (const [slug, name] of entries) {
        if (!`${group} ${name} ${slug.replaceAll("-", " ")}`.toLowerCase().includes(query)) continue;
        const link = document.createElement("a");
        link.href = "gallery.html#" + slug;
        const icon =
          group === "Gallery" ? pages.findIndex(([id]) => id === slug) : Object.keys(groups).indexOf(group);
        link.innerHTML = `<svg width="19" height="19" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round" aria-hidden="true"><path d="${icons[icon % icons.length]}"/></svg>`;
        link.append(name);
        grid.append(link);
        total++;
      }
      if (!grid.children.length) continue;
      const heading = document.createElement("h3");
      heading.textContent = group;
      results.append(heading, grid);
    }
    count.textContent = total;
    notice.textContent = total ? "" : "No matches. Try another name or select All.";
  }
  for (const name of ["All", ...Object.keys(groups)]) {
    const button = document.createElement("button");
    button.textContent = name;
    button.onclick = () => {
      active = name;
      render();
    };
    filters.append(button);
  }
  search.oninput = render;
  document.addEventListener("keydown", (event) => {
    if (event.key === "/" && !event.metaKey && !event.ctrlKey && document.activeElement !== search) {
      event.preventDefault();
      search.focus();
    }
  });
  render();
}

fetch("./dist/catalog.json")
  .then((response) => response.json())
  .then(directory)
  .catch(() => {
    notice.textContent = "The demo index could not load. Open the gallery to browse components.";
  });
