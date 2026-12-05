import { mountImageDemo } from "./image-demo.js";
import { mountVideoDemo } from "./video-demo.js";

const demo = document.querySelector("[data-demo]");
const clip = demo.querySelector("#clip-demo");
const image = demo.querySelector("#image-demo");
const modes = demo.querySelector(".mode-switch");
const modeButtons = [...modes.querySelectorAll("button")];
const closed = demo.querySelector("[data-demo-closed]");
const reopen = closed.querySelector("[data-reopen]");
const video = mountVideoDemo(clip);
const resetImage = mountImageDemo(image);
let selectedMode = modeButtons[0];

function showMode(button) {
  selectedMode = button;
  const showClip = button.dataset.mode === "clip";
  if (!showClip) video.pause();
  closed.hidden = true;
  clip.hidden = !showClip;
  image.hidden = showClip;
  for (const modeButton of modeButtons) {
    modeButton.setAttribute("aria-pressed", String(modeButton === button));
  }
}

for (const button of modeButtons) {
  button.addEventListener("click", () => showMode(button));
}
for (const button of demo.querySelectorAll("[data-dismiss]")) {
  button.addEventListener("click", () => {
    if (!image.hidden) resetImage?.();
    video.pause();
    clip.hidden = image.hidden = true;
    closed.hidden = false;
    reopen.focus();
  });
}
reopen.addEventListener("click", () => {
  showMode(selectedMode);
  selectedMode.focus();
});

modes.hidden = false;
clip.querySelector("[data-caption]").hidden = false;
