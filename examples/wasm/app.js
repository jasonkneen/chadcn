// SPDX-License-Identifier: MIT
// Qt owns the demos. JavaScript handles site navigation, loading, history, browser
// services and the sandbox for *generated* HTML and SVG documents.
import { galleryAgents, openGalleryAgent } from "./demo-agent.js";
import { createServices } from "./services.js";

const dist = new URL("./dist/qt/", import.meta.url);
const screen = document.getElementById("gallery");
const status = document.getElementById("status");
const motion = matchMedia("(prefers-reduced-motion: reduce)");
const frames = new Map();
const categories = document.querySelectorAll(".categories a");
const picker = document.getElementById("page-picker");
for (const link of categories) picker.add(new Option(link.textContent, link.hash));
picker.addEventListener("change", () => { location.hash = picker.value; });
let app;

function script(file) {
  return new Promise((resolve, reject) => {
    const element = document.createElement("script");
    element.src = new URL(file, dist).href;
    element.onload = resolve;
    element.onerror = () => reject(new Error("Missing Qt runtime. Run bash tools/build-qt-wasm.sh and refresh."));
    document.head.append(element);
  });
}

function removeDocument(id) {
  frames.get(id)?.remove();
  frames.delete(id);
}

function loadDocument(id, html, title) {
  removeDocument(id);
  const frame = document.createElement("iframe");
  frame.hidden = true;
  frame.setAttribute("sandbox", "allow-scripts allow-forms");
  frame.referrerPolicy = "no-referrer";
  frame.title = title;
  frame.srcdoc = html;
  frames.set(id, frame);
  document.body.append(frame);
}

function positionDocument(id, x, y, width, height, left, top, w, h) {
  const frame = frames.get(id);
  if (!frame) return;
  frame.hidden = !w || !h;
  if (frame.hidden) return;
  // Qt mapToGlobal already includes the page header in its viewport coordinates.
  Object.assign(frame.style, {
    left: `${x}px`, top: `${y}px`, width: `${width}px`, height: `${height}px`,
    clipPath: `inset(${top}px ${width - left - w}px ${height - top - h}px ${left}px)`,
  });
}

// Module creation can overlap the gallery's first read-only agents request.
// Queue replies until the WebAssembly binding is ready, not before main().
const pending = [];
const services = createServices((...args) => {
  if (app) app.receive(...args);
  else pending.push(args);
}, { list: galleryAgents, open: openGalleryAgent });

function stop(message) {
  services.dispose();
  for (const id of frames.keys()) removeDocument(id);
  status.hidden = false;
  status.textContent = message;
  status.setAttribute("role", "alert");
}

const route = () => location.hash.slice(1) || "apps";

// The page has nothing after the gallery, so going forward starts again from its first link.
function leaveGallery(forward) {
  const stops = [...document.querySelectorAll("header a, header select")].filter(stop => stop.offsetWidth);
  stops.at(forward ? 0 : -1).focus();
}

async function start() {
  await Promise.all([script("qtloader.js"), script("shadcn_gallery.js")]);
  const args = ["--page", route()];
  if (motion.matches) args.push("--reduced-motion");
  await window.qtLoad({
    arguments: args,
    locateFile: name => new URL(name, dist).href,
    serviceRequest: services.request,
    releaseRequest: services.release,
    loadDocument, removeDocument, positionDocument, leaveGallery,
    routeChanged(slug, page) {
      picker.value = "#" + page;
      for (const link of categories) {
        if (link.hash === "#" + page) {
          link.setAttribute("aria-current", "page");
          if (link.offsetWidth) link.scrollIntoView({ block: "nearest", inline: "nearest" });
          document.title = link.textContent + " · chadcn";
        } else {
          link.removeAttribute("aria-current");
        }
      }
      if (route() !== slug) history.pushState(null, "", `#${slug}`);
      screen.dataset.page = slug;
    },
    themeChanged(name, dark) {
      document.body.dataset.mode = dark ? "dark" : "light";
      document.body.dataset.theme = name;
    },
    qt: {
      containerElements: [screen],
      entryFunction: async config => (app = await window.shadcn_gallery_entry(config)),
      onExit: result => stop(result.text || "The gallery closed. Refresh to reopen it."),
    },
  });
  for (const args of pending.splice(0)) app.receive(...args);
  status.hidden = true;
  window.addEventListener("hashchange", () => app.navigate(route()));
  if (screen.dataset.page !== route()) app.navigate(route());
  motion.addEventListener("change", () => app.setReducedMotion(motion.matches));
  window.addEventListener("pagehide", event => { if (!event.persisted) services.dispose(); });
}
start().catch(error => stop(`Gallery unavailable: ${error.message ?? error}`));
