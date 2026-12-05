const minimumSelection = 0.05;

function formatTime(seconds, precise = false) {
  const hundredths = Math.round(seconds * 100);
  const minutes = Math.floor(hundredths / 6000);
  const wholeSeconds = Math.floor(hundredths / 100) % 60;
  const clock = `${minutes}:${String(wholeSeconds).padStart(2, "0")}`;
  return precise ? `${clock}.${String(hundredths % 100).padStart(2, "0")}` : clock;
}

export function mountVideoDemo(panel) {
  const image = panel.querySelector("[data-clip-image]");
  const controls = panel.querySelector(".review-controls");
  const timeline = panel.querySelector(".timeline");
  const scrub = panel.querySelector(".scrub");
  const startHandle = panel.querySelector(".trim-start");
  const endHandle = panel.querySelector(".trim-end");
  const play = panel.querySelector("[data-play]");
  const playIcon = play.querySelector("use");
  const currentLabel = panel.querySelector("[data-current]");
  const durationLabel = panel.querySelector("[data-duration]");
  const selectionLabel = panel.querySelector("[data-selection]");
  const message = panel.querySelector("[data-video-message]");
  const duration = Number(scrub.max);

  let time = 0;
  let startedAt = 0;
  let startedFrom = 0;
  let frame = null;

  function seek(position) {
    time = position;
    const fraction = time / duration;
    const zoom = 1 + 0.14 * (1 - Math.cos(fraction * 2 * Math.PI));
    image.style.transform = `scale(${zoom})`;
    scrub.value = String(time);
    timeline.style.setProperty("--progress", `${fraction * 100}%`);
    scrub.setAttribute("aria-valuetext", formatTime(time, true));
    currentLabel.textContent = formatTime(time);
  }

  function showSelection() {
    const start = startHandle.valueAsNumber;
    const end = endHandle.valueAsNumber;
    timeline.style.setProperty("--start", `${start / duration * 100}%`);
    timeline.style.setProperty("--end", `${end / duration * 100}%`);
    startHandle.setAttribute("aria-valuetext", formatTime(start, true));
    endHandle.setAttribute("aria-valuetext", formatTime(end, true));
    selectionLabel.textContent = `${formatTime(start, true)} – ${formatTime(end, true)}`;
  }

  function showPlayButton() {
    const playing = frame !== null;
    const label = playing ? "Pause" : "Play";
    play.setAttribute("aria-label", label);
    play.title = label;
    playIcon.setAttribute("href", playing ? "#i-pause" : "#i-play");
  }

  function pause() {
    if (frame === null) return;
    cancelAnimationFrame(frame);
    frame = null;
    showPlayButton();
  }

  function animate(now) {
    const end = endHandle.valueAsNumber;
    const elapsed = Math.max(0, now - startedAt) / 1000;
    seek(Math.min(end, startedFrom + elapsed));
    if (time >= end) {
      frame = null;
      showPlayButton();
    } else {
      frame = requestAnimationFrame(animate);
    }
  }

  function setTrimPoint(handle, boundary) {
    pause();
    const position = boundary === "start"
      ? Math.min(handle.valueAsNumber, endHandle.valueAsNumber - minimumSelection)
      : Math.max(handle.valueAsNumber, startHandle.valueAsNumber + minimumSelection);
    handle.value = position.toFixed(2);
    showSelection();
    seek(handle.valueAsNumber);
  }

  play.addEventListener("click", () => {
    if (frame !== null) {
      pause();
      return;
    }
    const start = startHandle.valueAsNumber;
    if (time < start || time >= endHandle.valueAsNumber) seek(start);
    startedAt = performance.now();
    startedFrom = time;
    frame = requestAnimationFrame(animate);
    showPlayButton();
  });

  scrub.addEventListener("input", () => {
    pause();
    seek(scrub.valueAsNumber);
  });
  startHandle.addEventListener("input", () => setTrimPoint(startHandle, "start"));
  endHandle.addEventListener("input", () => setTrimPoint(endHandle, "end"));

  function showLoadError() {
    pause();
    controls.hidden = true;
    message.textContent = "Could not load the sample image.";
  }

  durationLabel.textContent = formatTime(duration);
  showSelection();
  seek(0);
  controls.hidden = false;
  image.addEventListener("error", showLoadError);
  if (image.complete && !image.naturalWidth) showLoadError();

  return { pause };
}
