const play = document.querySelector("#play");
const stop = document.querySelector("#stop");
const status = document.querySelector('[role="status"]');
const choices = document.querySelectorAll("[data-id]");
let frame, timer;
function reset(message) {
  clearTimeout(timer);
  frame?.remove();
  frame = null;
  play.hidden = false;
  stop.hidden = true;
  status.textContent = message;
  for (const item of choices) item.setAttribute("aria-pressed", item.dataset.id === "planet");
}
function run(choice) {
  reset("Loading " + choice.textContent + "…");
  for (const item of choices) item.setAttribute("aria-pressed", item === choice);
  play.hidden = true;
  stop.hidden = false;
  frame = document.createElement("iframe");
  frame.title = choice.textContent;
  frame.src = "./scene.html#" + choice.dataset.id;
  play.after(frame);
  timer = setTimeout(() => reset("Scene timed out. Try again with WebGL 2 enabled."), 30000);
}
for (const choice of choices) choice.onclick = () => run(choice);
play.onclick = () => run(choices[0]);
stop.onclick = () => reset("Choose a scene to run it here with WebGL 2.");
window.addEventListener("message", event => {
  if (!frame || event.origin !== location.origin || event.source !== frame.contentWindow) return;
  clearTimeout(timer);
  if (event.data.state !== "ready") return reset("Couldn’t load this scene. Check WebGL 2 support.");
  status.textContent = event.data.id === "city" ? "Drag to look around." :
    event.data.id === "wave" ? "Move over the tiles or drag to orbit." : "Drag to orbit. Scroll to zoom.";
});
