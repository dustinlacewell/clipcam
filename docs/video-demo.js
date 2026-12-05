const minimumSelection = 0.05;
const framesPerSecond = 24;
const tileCount = 24;
const tileWidth = 160;
const tileHeight = 90;
const columns = 6;

function formatTime(seconds, precise = true) {
  const hundredths = Math.round(seconds * 100);
  const minutes = Math.floor(hundredths / 6000);
  const wholeSeconds = Math.floor(hundredths / 100) % 60;
  const clock = `${minutes}:${String(wholeSeconds).padStart(2, "0")}`;
  return precise ? `${clock}.${String(hundredths % 100).padStart(2, "0")}` : clock;
}

function drawFilmstrip(canvas, image) {
  const { width, height } = canvas.getBoundingClientRect();
  if (!width || !height || !image.naturalWidth) return;
  const scale = Math.min(2, window.devicePixelRatio || 1);
  canvas.width = Math.round(width * scale);
  canvas.height = Math.round(height * scale);
  const context = canvas.getContext("2d");
  context.setTransform(scale, 0, 0, scale, 0, 0);
  context.fillStyle = "#0c0e10";
  context.fillRect(0, 0, width, height);
  const tiles = Math.min(tileCount, Math.max(1, Math.round(width / 96)));
  for (let i = 0; i < tiles; ++i) {
    const frame = Math.floor((i + 0.5) * tileCount / tiles);
    const left = Math.round(i * width / tiles);
    const right = Math.round((i + 1) * width / tiles);
    const cellWidth = right - left - 1;
    const cellHeight = height - 4;
    const cover = Math.max(cellWidth / tileWidth, cellHeight / tileHeight);
    const cropWidth = cellWidth / cover;
    const cropHeight = cellHeight / cover;
    const x = (frame % columns) * tileWidth + (tileWidth - cropWidth) / 2;
    const y = Math.floor(frame / columns) * tileHeight + (tileHeight - cropHeight) / 2;
    context.drawImage(image, x, y, cropWidth, cropHeight, left, 2, cellWidth, cellHeight);
  }
}

function drawRuler(ruler, duration, width) {
  const spacing = duration * 75 / width;
  const power = 10 ** Math.floor(Math.log10(spacing));
  const step = [1, 2, 5, 10].map(unit => unit * power).find(interval => interval >= spacing);
  const ticks = [];
  for (let i = 0; i * step / 5 <= duration; ++i) {
    const tick = document.createElement("span");
    const position = i * step / 5 / duration;
    tick.className = i % 5 === 0 ? "timeline-tick major" : "timeline-tick";
    tick.style.left = `${position * 100}%`;
    if (i % 5 === 0 && width * (1 - position) >= 48) {
      const label = document.createElement("span");
      label.textContent = formatTime(i * step / 5, step < 1);
      tick.append(label);
    }
    ticks.push(tick);
  }
  ruler.replaceChildren(...ticks);
}

export function mountVideoDemo(panel) {
  const video = panel.querySelector("[data-clip]");
  const controls = panel.querySelector(".review-controls");
  const timeline = panel.querySelector(".timeline");
  const canvas = timeline.querySelector("canvas");
  const ruler = timeline.querySelector(".timeline-ruler");
  const scrub = timeline.querySelector(".scrub");
  const startHandle = timeline.querySelector(".trim-start");
  const endHandle = timeline.querySelector(".trim-end");
  const skimmer = timeline.querySelector(".timeline-skimmer");
  const preview = timeline.querySelector(".timeline-preview");
  const previewVideo = preview.querySelector("[data-preview-frame]");
  const previewTime = preview.querySelector("[data-preview-time]");
  const play = panel.querySelector("[data-play]");
  const playIcon = play.querySelector("use");
  const currentLabel = panel.querySelector("[data-current]");
  const durationLabel = panel.querySelector("[data-duration]");
  const selectionLabel = panel.querySelector("[data-selection]");
  const keptLabel = panel.querySelector("[data-kept]");
  const message = panel.querySelector("[data-video-message]");
  const duration = Number(scrub.max);

  let time = 0;
  let frame = null;
  let drag = null;
  let hoverTime = null;

  function setPosition(property, position) {
    timeline.style.setProperty(property, `${position / duration * 100}%`);
  }

  function showPlayhead(position) {
    time = Math.max(0, Math.min(duration, position));
    scrub.value = String(time);
    setPosition("--progress", time);
    scrub.setAttribute("aria-valuetext", formatTime(time));
    currentLabel.textContent = formatTime(time);
  }

  function seek(position) {
    showPlayhead(position);
    if (video.currentTime !== time) video.currentTime = time;
  }

  function showSelection() {
    const start = startHandle.valueAsNumber;
    const end = endHandle.valueAsNumber;
    setPosition("--start", start);
    setPosition("--end", end);
    startHandle.setAttribute("aria-valuetext", formatTime(start));
    endHandle.setAttribute("aria-valuetext", formatTime(end));
    selectionLabel.textContent = `${formatTime(start)} – ${formatTime(end)}`;
    keptLabel.textContent = `${formatTime(end - start)} kept`;
  }

  function showPlayButton() {
    const playing = frame !== null;
    const label = playing ? "Pause" : "Play";
    play.setAttribute("aria-label", label);
    play.title = label;
    playIcon.setAttribute("href", playing ? "#i-pause" : "#i-play");
  }

  function pausePlayback() {
    video.pause();
    if (frame !== null) {
      cancelAnimationFrame(frame);
      frame = null;
      showPlayButton();
    }
  }

  function animate() {
    const end = endHandle.valueAsNumber;
    if (video.currentTime >= end || video.ended) {
      pausePlayback();
      seek(end);
      return;
    }
    showPlayhead(video.currentTime);
    frame = requestAnimationFrame(animate);
  }

  function playSelection() {
    const start = startHandle.valueAsNumber;
    if (time < start || time >= endHandle.valueAsNumber) seek(start);
    frame = requestAnimationFrame(animate);
    showPlayButton();
    video.play().catch(error => {
      if (error.name !== "AbortError") pausePlayback();
    });
  }

  function setTrimPoint(boundary, requested) {
    const start = boundary === "start";
    const handle = start ? startHandle : endHandle;
    const minimum = start ? 0 : startHandle.valueAsNumber + minimumSelection;
    const maximum = start ? endHandle.valueAsNumber - minimumSelection : duration;
    const position = Math.max(minimum, Math.min(maximum, requested));
    handle.value = position.toFixed(2);
    showSelection();
    seek(handle.valueAsNumber);
    return handle.valueAsNumber;
  }

  function hidePreview() {
    hoverTime = null;
    skimmer.hidden = true;
    preview.hidden = true;
  }

  function decodePreview() {
    if (hoverTime === null || previewVideo.readyState < 1 || previewVideo.seeking) return;
    const index = Math.min(duration * framesPerSecond - 1, Math.floor(hoverTime * framesPerSecond));
    const target = index / framesPerSecond;
    if (Math.abs(previewVideo.currentTime - target) > 0.001) {
      previewVideo.currentTime = target;
    } else if (previewVideo.readyState >= 2) {
      preview.hidden = false;
    }
  }

  function skim(position) {
    hoverTime = position;
    skimmer.hidden = false;
    setPosition("--hover", position);
    previewTime.textContent = formatTime(position);
    if (!previewVideo.getAttribute("src")) previewVideo.src = video.src;
    decodePreview();
  }

  function positionAt(clientX) {
    const bounds = timeline.getBoundingClientRect();
    return Math.max(0, Math.min(1, (clientX - bounds.left) / bounds.width)) * duration;
  }

  function hoveredBoundary(target) {
    return target.closest("[data-trim]")?.dataset.trim;
  }

  function hover(event) {
    const boundary = hoveredBoundary(event.target);
    const position = boundary === "start" ? startHandle.valueAsNumber
      : boundary === "end" ? endHandle.valueAsNumber : positionAt(event.clientX);
    skim(position);
  }

  function moveDrag(event) {
    const position = drag.boundary
      ? setTrimPoint(drag.boundary, drag.time + (event.clientX - drag.x) * duration / timeline.clientWidth)
      : positionAt(event.clientX);
    if (!drag.boundary) seek(position);
    skim(position);
  }

  timeline.addEventListener("pointerdown", event => {
    if (drag || event.button !== 0) return;
    const boundary = hoveredBoundary(event.target);
    const control = boundary === "start" ? startHandle : boundary === "end" ? endHandle : scrub;
    drag = { id: event.pointerId, boundary, x: event.clientX, time: control.valueAsNumber, resume: frame !== null };
    timeline.dataset.drag = boundary || "playhead";
    pausePlayback();
    timeline.setPointerCapture(event.pointerId);
    control.focus({ preventScroll: true });
    moveDrag(event);
    event.preventDefault();
  });

  timeline.addEventListener("pointermove", event => {
    if (drag?.id === event.pointerId) moveDrag(event);
    else if (!drag && event.pointerType !== "touch") hover(event);
  });

  timeline.addEventListener("pointerup", event => {
    if (drag?.id !== event.pointerId) return;
    moveDrag(event);
    const resume = drag.resume;
    drag = null;
    delete timeline.dataset.drag;
    const target = document.elementFromPoint(event.clientX, event.clientY);
    if (event.pointerType === "touch" || !timeline.contains(target)) hidePreview();
    if (resume && time >= startHandle.valueAsNumber && time < endHandle.valueAsNumber) playSelection();
  });

  timeline.addEventListener("lostpointercapture", event => {
    if (drag?.id !== event.pointerId) return;
    drag = null;
    delete timeline.dataset.drag;
    hidePreview();
  });
  timeline.addEventListener("pointerleave", () => {
    if (!drag) hidePreview();
  });
  previewVideo.addEventListener("loadeddata", decodePreview);
  previewVideo.addEventListener("seeked", decodePreview);

  play.addEventListener("click", () => {
    if (frame !== null) pausePlayback();
    else playSelection();
  });

  scrub.addEventListener("input", () => {
    pausePlayback();
    seek(scrub.valueAsNumber);
  });
  for (const [boundary, control] of [["start", startHandle], ["end", endHandle]]) {
    control.addEventListener("input", () => {
      pausePlayback();
      setTrimPoint(boundary, control.valueAsNumber);
    });
  }

  function pause() {
    pausePlayback();
    hidePreview();
  }

  function showLoadError() {
    pause();
    controls.hidden = true;
    message.textContent = "Could not load the sample clip.";
  }

  const filmstrip = new Image();
  filmstrip.addEventListener("load", () => drawFilmstrip(canvas, filmstrip));
  filmstrip.src = new URL("./assets/lookout-filmstrip.webp", import.meta.url);
  new ResizeObserver(() => {
    const width = timeline.clientWidth;
    if (!width) return;
    drawRuler(ruler, duration, width);
    drawFilmstrip(canvas, filmstrip);
  }).observe(timeline);

  durationLabel.textContent = formatTime(duration);
  showSelection();
  showPlayhead(0);
  controls.hidden = false;
  video.addEventListener("error", showLoadError);
  if (video.error) showLoadError();

  return { pause };
}
