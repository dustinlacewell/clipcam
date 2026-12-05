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

export function paintMark(context, mark) {
  context.strokeStyle = context.fillStyle = mark.color;
  context.lineWidth = 4;
  context.lineJoin = context.lineCap = "round";
  if (mark.tool === "pen") {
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
  if (mark.fill) context.fill();
  context.stroke();
}
