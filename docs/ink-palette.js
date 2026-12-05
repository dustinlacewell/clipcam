import { paintOpacity } from "./capture-ink.js";

const colors = [
  ["None", null], ["White", "#ffffff"], ["Silver", "#b1b9c4"], ["Slate", "#515d6e"],
  ["Black", "#000000"], ["Red", "#ff414e"], ["Orange", "#ff9132"], ["Yellow", "#ffda4c"],
  ["Lime", "#a9de40"], ["Green", "#2db56c"], ["Mint", "#80e8d2"], ["Cyan", "#22bee4"],
  ["Blue", "#3c7dfa"], ["Violet", "#8b67f4"], ["Pink", "#f160a8"], ["Brown", "#9b603f"],
];

function showSlider(slider, value, units) {
  slider.value = String(value);
  const low = Number(slider.min);
  slider.style.setProperty("--progress", `${(value - low) / (Number(slider.max) - low) * 100}%`);
  slider.setAttribute("aria-valuetext", `${value}${units}`);
}

export function mountInkPalette(panel, ink) {
  const preview = panel.querySelector(".capture-preview");
  const toolbar = panel.querySelector(".capture-toolbar");
  const triggers = [...toolbar.querySelectorAll("[data-paint]")];
  const palette = panel.querySelector(".ink-palette");
  const title = palette.querySelector("#ink-title");
  const custom = palette.querySelector('input[type="color"]');
  const swatches = palette.querySelector(".ink-swatches");
  const opacity = palette.querySelector("[data-opacity]");
  const opacityValue = palette.querySelector("[data-opacity-value]");
  const thickness = palette.querySelector("[data-thickness]");
  const thicknessValue = palette.querySelector("[data-thickness-value]");
  const thicknessRow = palette.querySelector("[data-thickness-row]");
  const outlineSample = palette.querySelector("[data-outline-sample]");
  const fillSample = palette.querySelector("[data-fill-sample]");
  let anchor = null;

  const buttons = colors.map(([name, color]) => {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "ink-swatch";
    button.title = name;
    button.setAttribute("aria-label", name);
    if (color) button.style.setProperty("--swatch", color);
    else button.setAttribute("data-none", "");
    button.addEventListener("click", () => chooseColor(color));
    swatches.append(button);
    return button;
  });

  function activePaint() {
    return ink[anchor.dataset.paint];
  }

  function sync() {
    const paint = activePaint();
    const isOutline = anchor.dataset.paint === "outline";
    const alpha = paintOpacity(paint);
    const percent = paint.enabled ? paint.opacity : 0;
    title.textContent = isOutline ? "Outline" : "Fill";
    custom.value = paint.color;
    thicknessRow.hidden = !isOutline;
    opacityValue.textContent = `${percent}%`;
    thicknessValue.textContent = `${ink.width} px`;
    showSlider(opacity, percent, "%");
    showSlider(thickness, ink.width, " px");

    for (const [index, [, color]] of colors.entries()) {
      buttons[index].setAttribute("aria-pressed", String(paint.enabled ? paint.color === color : color === null));
    }

    outlineSample.toggleAttribute("hidden", !isOutline);
    outlineSample.setAttribute("stroke", paint.color);
    outlineSample.setAttribute("stroke-width", String(ink.width));
    outlineSample.setAttribute("stroke-opacity", String(alpha));
    fillSample.toggleAttribute("hidden", isOutline);
    fillSample.setAttribute("fill", paint.color);
    fillSample.setAttribute("fill-opacity", String(alpha));

    anchor.style.setProperty("--ink", `color-mix(in srgb, ${paint.color} ${percent}%, transparent)`);
    anchor.toggleAttribute("data-none", percent === 0);
  }

  function chooseColor(color) {
    const paint = activePaint();
    paint.enabled = color !== null;
    if (color) paint.color = color;
    sync();
  }

  function position() {
    if (!anchor) return;
    const stage = preview.getBoundingClientRect();
    const width = palette.offsetWidth;
    const right = anchor.getBoundingClientRect().right - stage.left - preview.clientLeft;
    const left = Math.max(2, Math.min(right - width, preview.clientWidth - width - 2));
    palette.style.left = `${left}px`;
    palette.style.top = `${toolbar.offsetTop + toolbar.offsetHeight + 6}px`;
  }

  function close(focusTrigger = false) {
    if (!anchor) return;
    anchor.setAttribute("aria-expanded", "false");
    palette.hidden = true;
    if (focusTrigger) anchor.focus({ preventScroll: true });
    anchor = null;
  }

  for (const trigger of triggers) {
    trigger.addEventListener("click", () => {
      const toggle = anchor === trigger;
      close();
      if (toggle) return;
      anchor = trigger;
      anchor.setAttribute("aria-expanded", "true");
      sync();
      palette.hidden = false;
      position();
      opacity.focus({ preventScroll: true });
    });
  }

  custom.addEventListener("input", () => chooseColor(custom.value));
  opacity.addEventListener("input", () => {
    const paint = activePaint();
    paint.enabled = true;
    paint.opacity = opacity.valueAsNumber;
    sync();
  });
  thickness.addEventListener("input", () => {
    ink.width = thickness.valueAsNumber;
    sync();
  });
  palette.addEventListener("keydown", (event) => {
    if (event.key !== "Escape") return;
    event.preventDefault();
    close(true);
  });
  document.addEventListener("pointerdown", (event) => {
    if (!palette.contains(event.target) && !triggers.some((trigger) => trigger.contains(event.target))) close();
  });
  window.addEventListener("resize", position);

  return close;
}
