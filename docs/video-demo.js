const minimumSelection = 0.05;

function formatTime(seconds, precise = false) {
  const hundredths = Math.round(seconds * 100);
  const minutes = Math.floor(hundredths / 6000);
  const wholeSeconds = Math.floor(hundredths / 100) % 60;
  const clock = `${minutes}:${String(wholeSeconds).padStart(2, "0")}`;
  return precise ? `${clock}.${String(hundredths % 100).padStart(2, "0")}` : clock;
}

export function mountVideoDemo(panel) {
  const video = panel.querySelector("video");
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

  function seek(time) {
    video.currentTime = time;
    showPlayhead(time);
  }

  function showPlayhead(time = video.currentTime) {
    scrub.value = String(time);
    timeline.style.setProperty("--progress", `${time / video.duration * 100}%`);
    scrub.setAttribute("aria-valuetext", formatTime(time, true));
    currentLabel.textContent = formatTime(time);
  }

  function showSelection() {
    const start = startHandle.valueAsNumber;
    const end = endHandle.valueAsNumber;
    timeline.style.setProperty("--start", `${start / video.duration * 100}%`);
    timeline.style.setProperty("--end", `${end / video.duration * 100}%`);
    startHandle.setAttribute("aria-valuetext", formatTime(start, true));
    endHandle.setAttribute("aria-valuetext", formatTime(end, true));
    selectionLabel.textContent = `${formatTime(start, true)} – ${formatTime(end, true)}`;
  }

  function setTrimPoint(handle, boundary) {
    video.pause();
    const time = boundary === "start"
      ? Math.min(handle.valueAsNumber, endHandle.valueAsNumber - minimumSelection)
      : Math.max(handle.valueAsNumber, startHandle.valueAsNumber + minimumSelection);
    handle.value = time.toFixed(2);
    showSelection();
    seek(handle.valueAsNumber);
  }

  function showPlayButton() {
    const playing = !video.paused && !video.ended;
    const label = playing ? "Pause" : "Play";
    play.setAttribute("aria-label", label);
    play.title = label;
    playIcon.setAttribute("href", playing ? "#i-pause" : "#i-play");
  }

  function prepare() {
    if (!Number.isFinite(video.duration) || video.duration <= minimumSelection) return;
    for (const slider of [scrub, startHandle, endHandle]) {
      slider.max = String(video.duration);
    }
    startHandle.value = "0";
    endHandle.value = String(video.duration);
    durationLabel.textContent = formatTime(video.duration);
    video.controls = false;
    showSelection();
    showPlayhead();
    controls.hidden = false;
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
      message.textContent = "";
    } catch (error) {
      if (error.name !== "AbortError") message.textContent = "Could not play the sample.";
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

  function showLoadError() {
    controls.hidden = true;
    message.textContent = "Could not load the sample.";
  }

  video.addEventListener("error", showLoadError);
  if (video.error) showLoadError();
  else if (video.readyState >= 1) prepare();
  else video.addEventListener("loadedmetadata", prepare, { once: true });

  return video;
}
