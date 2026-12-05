function paintMark(context, mark) {
  const [first] = mark.points;
  const last = mark.points.at(-1);
  if (mark.tool === "rectangle") {
    context.strokeRect(first.x, first.y, last.x - first.x, last.y - first.y);
  } else if (mark.points.length === 1) {
    context.beginPath();
    context.arc(first.x, first.y, context.lineWidth / 2, 0, Math.PI * 2);
    context.fill();
  } else {
    context.beginPath();
    context.moveTo(first.x, first.y);
    for (const point of mark.points.slice(1)) context.lineTo(point.x, point.y);
    context.stroke();
  }
}

export function mountImageDemo(panel) {
  const canvas = panel.querySelector("canvas");
  const context = canvas.getContext("2d");
  const background = panel.querySelector("img");
  const tools = [...panel.querySelectorAll("[data-draw]")];
  const undo = panel.querySelector("[data-undo]");
  const save = panel.querySelector("[data-save]");
  const copy = panel.querySelector("[data-copy]");
  const message = panel.querySelector("[data-image-message]");
  const instructions = message.textContent;
  const marks = [];
  let tool = "pen";
  let activeMark = null;
  let pointer = null;

  if (!context) {
    message.textContent = "Drawing is unavailable in this browser.";
    panel.querySelector(".image-controls").hidden = true;
    canvas.hidden = true;
    return;
  }

  context.strokeStyle = context.fillStyle = "#72e1fd";
  context.lineWidth = 7;
  context.lineJoin = context.lineCap = "round";

  function redraw() {
    context.clearRect(0, 0, canvas.width, canvas.height);
    for (const mark of marks) paintMark(context, mark);
    if (activeMark) paintMark(context, activeMark);
    undo.disabled = marks.length === 0;
  }

  function pointAt(event) {
    const bounds = canvas.getBoundingClientRect();
    return {
      x: (event.clientX - bounds.left) / bounds.width * canvas.width,
      y: (event.clientY - bounds.top) / bounds.height * canvas.height,
    };
  }

  function addPoint(event) {
    const point = pointAt(event);
    if (activeMark.tool === "rectangle") activeMark.points[1] = point;
    else activeMark.points.push(point);
  }

  function makePng() {
    const output = document.createElement("canvas");
    output.width = canvas.width;
    output.height = canvas.height;
    const outputContext = output.getContext("2d");
    outputContext.drawImage(background, 0, 0, output.width, output.height);
    outputContext.drawImage(canvas, 0, 0);
    return new Promise((resolve, reject) => {
      output.toBlob((blob) => {
        if (blob) resolve(blob);
        else reject(new Error("Could not create PNG"));
      }, "image/png");
    });
  }

  for (const button of tools) {
    button.addEventListener("click", () => {
      tool = button.dataset.draw;
      for (const option of tools) {
        option.setAttribute("aria-pressed", String(option === button));
      }
    });
  }

  canvas.addEventListener("pointerdown", (event) => {
    if (pointer !== null || event.button !== 0) return;
    pointer = event.pointerId;
    activeMark = { tool, points: [pointAt(event)] };
    canvas.setPointerCapture(pointer);
    message.textContent = instructions;
    redraw();
  });
  canvas.addEventListener("pointermove", (event) => {
    if (event.pointerId !== pointer) return;
    addPoint(event);
    redraw();
  });
  canvas.addEventListener("pointerup", (event) => {
    if (event.pointerId !== pointer) return;
    const last = pointAt(event);
    const first = activeMark.points[0];
    const moved = last.x !== first.x || last.y !== first.y || activeMark.points.length > 1;
    if (moved) addPoint(event);
    if (moved || activeMark.tool === "pen") marks.push(activeMark);
    pointer = null;
    activeMark = null;
    redraw();
  });
  canvas.addEventListener("lostpointercapture", (event) => {
    if (event.pointerId !== pointer) return;
    pointer = null;
    activeMark = null;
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
}
