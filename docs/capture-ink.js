function paintPen(context, [first, ...rest]) {
  context.beginPath();
  if (rest.length === 0) {
    context.arc(first.x, first.y, context.lineWidth / 2, 0, Math.PI * 2);
    context.fill();
    return;
  }
  context.moveTo(first.x, first.y);
  for (const point of rest) context.lineTo(point.x, point.y);
  context.stroke();
}

export function paintOpacity(paint) {
  return paint.enabled ? paint.opacity / 100 : 0;
}

export function paintMark(context, mark) {
  const { outline, fill, width } = mark.ink;
  const outlineAlpha = paintOpacity(outline);
  context.strokeStyle = outline.color;
  context.lineWidth = width;
  context.lineJoin = context.lineCap = "round";
  if (mark.tool === "pen") {
    context.globalAlpha = outlineAlpha;
    context.fillStyle = outline.color;
    paintPen(context, mark.points);
    return;
  }
  const [from, to] = mark.points;
  if (!to) return;
  const dx = to.x - from.x;
  const dy = to.y - from.y;
  context.beginPath();
  if (mark.tool === "rectangle") {
    context.rect(from.x, from.y, dx, dy);
  } else if (mark.tool === "ellipse") {
    context.ellipse(from.x + dx / 2, from.y + dy / 2, Math.abs(dx) / 2, Math.abs(dy) / 2, 0, 0, Math.PI * 2);
  } else {
    context.moveTo(from.x, from.y);
    context.lineTo(to.x, to.y);
    if (mark.tool === "arrow") {
      const angle = Math.atan2(dy, dx);
      const size = Math.min(20, Math.hypot(dx, dy) / 2);
      for (const arm of [angle - Math.PI / 6, angle + Math.PI / 6]) {
        context.moveTo(to.x, to.y);
        context.lineTo(to.x - size * Math.cos(arm), to.y - size * Math.sin(arm));
      }
    }
  }
  const isShape = mark.tool === "rectangle" || mark.tool === "ellipse";
  if (isShape && paintOpacity(fill) > 0) {
    context.globalAlpha = paintOpacity(fill);
    context.fillStyle = fill.color;
    context.fill();
  }
  if (outlineAlpha > 0) {
    context.globalAlpha = outlineAlpha;
    context.stroke();
  }
}
