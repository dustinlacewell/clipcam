import { paintMark } from "./capture-ink.js";
import { captureTarget, containsPoint, dragSelection, selectionGesture } from "./capture-selection.js";

function boundPoint(point, box) {
  return {
    x: Math.min(box.right, Math.max(box.left, point.x)),
    y: Math.min(box.bottom, Math.max(box.top, point.y)),
  };
}

function samePoint(first, second) {
  return first.x === second.x && first.y === second.y;
}

export function mountImageDemo(panel) {
  const canvas = panel.querySelector("canvas");
  const context = canvas.getContext("2d");
  const background = panel.querySelector("img");
  const toolbar = panel.querySelector(".capture-toolbar");
  const frame = panel.querySelector("[data-frame]");
  const targets = [...panel.querySelectorAll("button[data-target]")];
  const tools = [...panel.querySelectorAll("[data-draw]")];
  const outline = panel.querySelector("[data-outline]");
  const fill = panel.querySelector("[data-fill]");
  const undo = panel.querySelector("[data-undo]");
  const save = panel.querySelector("[data-save]");
  const copy = panel.querySelector("[data-copy]");
  const message = panel.querySelector("[data-image-message]");
  const instructions = message.textContent;

  if (!context) {
    message.textContent = "Drawing is unavailable in this browser.";
    canvas.hidden = frame.hidden = true;
    return;
  }

  const { width, height } = canvas;
  const screen = captureTarget("screen", width, height);
  const marks = [];
  let target = "region";
  let tool = "select";
  let region = captureTarget(target, width, height);
  let activeMark = null;
  let gesture = null;
  let pointer = null;
  let fillShapes = false;

  function setTool(name) {
    tool = name;
    for (const option of tools) option.setAttribute("aria-pressed", String(option.dataset.draw === name));
  }

  function setTarget(name) {
    target = name;
    region = captureTarget(target, width, height);
    frame.dataset.target = target;
    for (const option of targets) option.setAttribute("aria-pressed", String(option.dataset.target === name));
    setTool("select");
    redraw();
  }

  function redraw() {
    const selectionWidth = region.right - region.left;
    const selectionHeight = region.bottom - region.top;
    frame.style.setProperty("--left", `${region.left / width * 100}%`);
    frame.style.setProperty("--top", `${region.top / height * 100}%`);
    frame.style.setProperty("--width", `${selectionWidth / width * 100}%`);
    frame.style.setProperty("--height", `${selectionHeight / height * 100}%`);

    context.clearRect(0, 0, width, height);
    context.save();
    context.beginPath();
    context.rect(region.left, region.top, selectionWidth, selectionHeight);
    context.clip();
    for (const mark of marks) paintMark(context, mark);
    if (activeMark) paintMark(context, activeMark);
    context.restore();
    undo.disabled = marks.length === 0;
  }

  function pointAt(event, bounds) {
    return boundPoint({
      x: Math.round((event.clientX - bounds.left) / bounds.width * width),
      y: Math.round((event.clientY - bounds.top) / bounds.height * height),
    }, screen);
  }

  function updateDrag(event) {
    const point = pointAt(event, canvas.getBoundingClientRect());
    if (gesture) {
      region = dragSelection(gesture, point, width, height);
    } else {
      const inkPoint = boundPoint(point, region);
      if (activeMark.tool === "pen") {
        if (!samePoint(inkPoint, activeMark.points.at(-1))) activeMark.points.push(inkPoint);
      } else {
        activeMark.points[1] = inkPoint;
      }
    }
    redraw();
  }

  function makePng() {
    const output = document.createElement("canvas");
    output.width = region.right - region.left;
    output.height = region.bottom - region.top;
    const outputContext = output.getContext("2d");
    outputContext.drawImage(background, -region.left, -region.top, width, height);
    outputContext.drawImage(canvas, -region.left, -region.top);
    return new Promise((resolve, reject) => {
      output.toBlob((blob) => {
        if (blob) resolve(blob);
        else reject(new Error("Could not create PNG"));
      }, "image/png");
    });
  }

  for (const button of targets) button.addEventListener("click", () => setTarget(button.dataset.target));
  for (const button of tools) button.addEventListener("click", () => setTool(button.dataset.draw));
  outline.addEventListener("input", () => toolbar.style.setProperty("--ink", outline.value));
  fill.addEventListener("click", () => {
    fillShapes = !fillShapes;
    fill.setAttribute("aria-pressed", String(fillShapes));
  });

  canvas.addEventListener("pointerdown", (event) => {
    if (pointer !== null || event.button !== 0) return;
    const bounds = canvas.getBoundingClientRect();
    const point = pointAt(event, bounds);
    const action = selectionGesture(region, point, 10 * width / bounds.width);
    if (tool !== "select" && containsPoint(region, point) && (target !== "region" || action.type !== "resize")) {
      const canFill = tool === "rectangle" || tool === "ellipse";
      activeMark = { tool, color: outline.value, fill: fillShapes && canFill, points: [point] };
    } else if (target === "region") {
      gesture = action;
    } else {
      return;
    }
    pointer = event.pointerId;
    canvas.setPointerCapture(pointer);
    message.textContent = instructions;
    redraw();
  });
  canvas.addEventListener("pointermove", (event) => {
    if (event.pointerId === pointer) updateDrag(event);
  });
  canvas.addEventListener("pointerup", (event) => {
    if (event.pointerId !== pointer) return;
    updateDrag(event);
    if (activeMark && (activeMark.tool === "pen" || !samePoint(...activeMark.points))) marks.push(activeMark);
    activeMark = gesture = pointer = null;
    redraw();
  });
  canvas.addEventListener("lostpointercapture", (event) => {
    if (event.pointerId !== pointer) return;
    if (gesture) region = gesture.box;
    activeMark = gesture = pointer = null;
    redraw();
  });
  undo.addEventListener("click", () => {
    marks.pop();
    redraw();
    message.textContent = instructions;
  });

  save.addEventListener("click", async () => {
    try {
      const url = URL.createObjectURL(await makePng());
      const link = document.createElement("a");
      link.href = url;
      link.download = "clipcam-lookout.png";
      link.click();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
      message.textContent = "PNG ready to save.";
    } catch {
      message.textContent = "Could not save the screenshot.";
    }
  });
  copy.addEventListener("click", async () => {
    try {
      if (!navigator.clipboard?.write || !window.ClipboardItem) {
        throw new Error("Image clipboard unavailable");
      }
      await navigator.clipboard.write([new ClipboardItem({ "image/png": makePng() })]);
      message.textContent = "Image copied. You can paste it now.";
    } catch {
      message.textContent = "Could not copy the image. Use Save to get the PNG.";
    }
  });

  function enableExport() {
    save.disabled = copy.disabled = false;
  }

  if (background.naturalWidth) enableExport();
  else background.addEventListener("load", enableExport, { once: true });
  toolbar.hidden = false;
  redraw();

  return function reset() {
    marks.length = 0;
    activeMark = gesture = pointer = null;
    setTarget("region");
    message.textContent = instructions;
  };
}
