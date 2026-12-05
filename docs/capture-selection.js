const minimumSide = 16;

function clamp(value, low, high) {
  return Math.min(high, Math.max(low, value));
}

export function captureTarget(mode, width, height) {
  if (mode === "screen") return { left: 0, top: 0, right: width, bottom: height };
  const [left, top, right, bottom] = mode === "window" ? [.07, .18, .93, .95] : [.14, .27, .86, .88];
  return {
    left: Math.round(width * left), top: Math.round(height * top),
    right: Math.round(width * right), bottom: Math.round(height * bottom),
  };
}

export function containsPoint(box, point) {
  return point.x >= box.left && point.x <= box.right && point.y >= box.top && point.y <= box.bottom;
}

function nearestEdge(position, start, end, reach) {
  const fromStart = Math.abs(position - start);
  const fromEnd = Math.abs(position - end);
  if (Math.min(fromStart, fromEnd) > reach) return 0;
  return fromStart <= fromEnd ? -1 : 1;
}

export function selectionGesture(box, point, reach, grip) {
  if (grip) {
    const xEdge = grip.includes("w") ? -1 : Number(grip.includes("e"));
    const yEdge = grip.includes("n") ? -1 : Number(grip.includes("s"));
    return { type: "resize", box, point, xEdge, yEdge };
  }
  const withinWidth = point.x >= box.left - reach && point.x <= box.right + reach;
  const withinHeight = point.y >= box.top - reach && point.y <= box.bottom + reach;
  const xEdge = withinHeight ? nearestEdge(point.x, box.left, box.right, reach) : 0;
  const yEdge = withinWidth ? nearestEdge(point.y, box.top, box.bottom, reach) : 0;
  const type = xEdge || yEdge ? "resize" : containsPoint(box, point) ? "move" : "new";
  return { type, box, point, xEdge, yEdge };
}

export function dragSelection(gesture, point, width, height) {
  const { type, box, point: start, xEdge, yEdge } = gesture;
  const dx = point.x - start.x;
  const dy = point.y - start.y;
  if (type === "new") {
    const left = Math.min(point.x, start.x);
    const top = Math.min(point.y, start.y);
    const right = Math.max(point.x, start.x);
    const bottom = Math.max(point.y, start.y);
    return right - left >= minimumSide && bottom - top >= minimumSide ? { left, top, right, bottom } : box;
  }
  if (type === "move") {
    const x = clamp(dx, -box.left, width - box.right);
    const y = clamp(dy, -box.top, height - box.bottom);
    return { left: box.left + x, top: box.top + y, right: box.right + x, bottom: box.bottom + y };
  }
  const result = { ...box };
  if (xEdge < 0) result.left = clamp(box.left + dx, 0, box.right - minimumSide);
  if (xEdge > 0) result.right = clamp(box.right + dx, box.left + minimumSide, width);
  if (yEdge < 0) result.top = clamp(box.top + dy, 0, box.bottom - minimumSide);
  if (yEdge > 0) result.bottom = clamp(box.bottom + dy, box.top + minimumSide, height);
  return result;
}
