const minimumSelection = 0.3;

function formatTime(seconds) {
  const tenths = Math.round(seconds * 10);
  const minutes = Math.floor(tenths / 600);
  const wholeSeconds = Math.floor(tenths / 10) % 60;
  return `${minutes}:${String(wholeSeconds).padStart(2, "0")}.${tenths % 10}`;
}

export function mountVideoDemo(panel) {
  const video = panel.querySelector("video");
  const controls = panel.querySelector(".video-controls");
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

  function seek(time) {
    video.currentTime = time;
    showPlayhead(time);
  }

  function showPlayhead(time = video.currentTime) {
    scrub.value = String(time);
    scrub.style.setProperty("--progress", `${time / video.duration * 100}%`);
    scrub.setAttribute("aria-valuetext", formatTime(time));
    currentLabel.textContent = formatTime(time);
  }

  function showSelection() {
    const start = startHandle.valueAsNumber;
    const end = endHandle.valueAsNumber;
    timeline.style.setProperty("--start", `${start / video.duration * 100}%`);
    timeline.style.setProperty("--end", `${end / video.duration * 100}%`);
    startHandle.setAttribute("aria-valuetext", formatTime(start));
    endHandle.setAttribute("aria-valuetext", formatTime(end));
    selectionLabel.textContent = `${(end - start).toFixed(1)} s selected`;
  }

  function setTrimPoint(handle, boundary) {
    video.pause();
    const time = boundary === "start"
      ? Math.min(handle.valueAsNumber, endHandle.valueAsNumber - minimumSelection)
      : Math.max(handle.valueAsNumber, startHandle.valueAsNumber + minimumSelection);
    handle.value = time.toFixed(1);
    showSelection();
    seek(handle.valueAsNumber);
  }

  function showPlayButton() {
    const playing = !video.paused && !video.ended;
    const label = playing ? "Pause" : "Play selection";
    play.setAttribute("aria-label", label);
    play.title = label;
    playIcon.setAttribute("href", playing ? "#i-pause" : "#i-play");
  }

  function prepare() {
    if (!Number.isFinite(video.duration) || video.duration <= minimumSelection) return;
    for (const slider of [scrub, startHandle, endHandle]) {
      slider.max = String(video.duration);
    }
    startHandle.value = (video.duration / 6).toFixed(1);
    endHandle.value = (video.duration * 5 / 6).toFixed(1);
    durationLabel.textContent = formatTime(video.duration);
    video.controls = false;
    showSelection();
    seek(startHandle.valueAsNumber);
    controls.hidden = false;
  }

  function showError(text) {
    message.textContent = text;
    message.hidden = false;
  }

  play.addEventListener("click", async () => {
    if (!video.paused) {
      video.pause();
      return;
    }
    const start = startHandle.valueAsNumber;
    if (video.currentTime < start || video.currentTime >= endHandle.valueAsNumber - 0.01) {
      seek(start);
    }
    try {
      await video.play();
      message.hidden = true;
    } catch (error) {
      if (error.name !== "AbortError") showError("The sample video could not play.");
    }
  });

  scrub.addEventListener("input", () => {
    video.pause();
    seek(scrub.valueAsNumber);
  });
  startHandle.addEventListener("input", () => setTrimPoint(startHandle, "start"));
  endHandle.addEventListener("input", () => setTrimPoint(endHandle, "end"));

  video.addEventListener("timeupdate", () => {
    const end = endHandle.valueAsNumber;
    if (!video.paused && video.currentTime >= end) {
      video.pause();
      seek(end);
    } else {
      showPlayhead();
    }
  });
  video.addEventListener("play", showPlayButton);
  video.addEventListener("pause", showPlayButton);
  video.addEventListener("ended", showPlayButton);
  video.addEventListener("error", () => {
    controls.hidden = true;
    showError("The sample video could not load.");
  });

  if (video.error) showError("The sample video could not load.");
  else if (video.readyState >= 1) prepare();
  else video.addEventListener("loadedmetadata", prepare, { once: true });

  return video;
}
