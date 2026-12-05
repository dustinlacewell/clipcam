import { mountImageDemo } from "./image-demo.js";
import { mountVideoDemo } from "./video-demo.js?v=0.1.2";

const demo = document.querySelector("[data-demo]");
const clip = demo.querySelector("#clip-demo");
const image = demo.querySelector("#image-demo");
const modes = demo.querySelector(".mode-switch");
const modeButtons = [...modes.querySelectorAll("button")];
const video = mountVideoDemo(clip);
const closePalette = mountImageDemo(image);

for (const button of modeButtons) {
  button.addEventListener("click", () => {
    const showClip = button.dataset.mode === "clip";
    if (showClip) closePalette?.();
    else video.pause();
    clip.hidden = !showClip;
    image.hidden = showClip;
    for (const modeButton of modeButtons) {
      modeButton.setAttribute("aria-pressed", String(modeButton === button));
    }
  });
}

modes.hidden = false;
