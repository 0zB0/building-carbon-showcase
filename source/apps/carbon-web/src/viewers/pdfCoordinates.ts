import type { Base } from '@building-carbon/contracts';

export type PdfLocator = Extract<Base.SourceLocator, { kind: 'pdf' }>;
export type PdfBox = Readonly<{ view: readonly number[]; rotate: number; userUnit: number }>;
type Viewport = {
  convertToViewportPoint(x: number, y: number): number[];
  convertToPdfPoint(x: number, y: number): number[];
};

function dimensions(page: PdfBox) {
  const [left, bottom, right, top] = page.view;
  if (
    ![left, bottom, right, top].every(Number.isFinite) ||
    right <= left ||
    top <= bottom ||
    page.userUnit !== 1
  )
    throw new Error('Mere ali merilo strani niso podprti za natančen dokazni lokator.');
  return { left, bottom, width: right - left, height: top - bottom };
}
function same(a: number, b: number) {
  return Number.isFinite(a) && Math.abs(a - b) <= Math.max(0.01, b * 0.00001);
}

/** Locator coordinates are relative to the unrotated declared page box. */
export function anchorRectangles(locator: PdfLocator, page: PdfBox, viewport: Viewport) {
  const box = dimensions(page);
  if (
    !same(Number(locator.page_width), box.width) ||
    !same(Number(locator.page_height), box.height)
  )
    throw new Error(
      `Dokazni ${locator.box_type} se ne ujema z vidnim poljem PDF. Označba ni bila prilagojena na pamet.`,
    );
  if (locator.rotation_degrees !== ((page.rotate % 360) + 360) % 360)
    throw new Error('Zasuk dokaznega lokatorja se ne ujema s stranjo PDF.');
  return locator.rectangles.map((rectangle) => {
    const x = Number(rectangle.x),
      y = Number(rectangle.y),
      w = Number(rectangle.width),
      h = Number(rectangle.height);
    if (
      ![x, y, w, h].every(Number.isFinite) ||
      x < 0 ||
      y < 0 ||
      w <= 0 ||
      h <= 0 ||
      x + w > box.width + 0.01 ||
      y + h > box.height + 0.01
    )
      throw new Error('Dokazno območje leži zunaj pripete strani.');
    const bottom = locator.coordinate_origin === 'top_left' ? box.height - y - h : y;
    const [x1, y1] = viewport.convertToViewportPoint(box.left + x, box.bottom + bottom);
    const [x2, y2] = viewport.convertToViewportPoint(box.left + x + w, box.bottom + bottom + h);
    return {
      left: Math.min(x1, x2),
      top: Math.min(y1, y2),
      width: Math.abs(x2 - x1),
      height: Math.abs(y2 - y1),
    };
  });
}

const decimal = (value: number) => value.toFixed(6).replace(/\.?0+$/u, '') || '0';

export function regionFromViewport(
  pageIndex: number,
  page: PdfBox,
  viewport: Viewport,
  start: number[],
  end: number[],
): PdfLocator {
  const box = dimensions(page);
  const first = viewport.convertToPdfPoint(start[0], start[1]),
    last = viewport.convertToPdfPoint(end[0], end[1]);
  const x1 = Math.max(0, Math.min(box.width, Math.min(first[0], last[0]) - box.left));
  const x2 = Math.max(0, Math.min(box.width, Math.max(first[0], last[0]) - box.left));
  const y1 = Math.max(
    0,
    Math.min(box.height, box.height - (Math.max(first[1], last[1]) - box.bottom)),
  );
  const y2 = Math.max(
    0,
    Math.min(box.height, box.height - (Math.min(first[1], last[1]) - box.bottom)),
  );
  if (x2 - x1 < 0.000001 || y2 - y1 < 0.000001)
    throw new Error('Izberi območje s pozitivno širino in višino.');
  return {
    kind: 'pdf',
    page_index: pageIndex,
    page_width: decimal(box.width),
    page_height: decimal(box.height),
    coordinate_origin: 'top_left',
    rotation_degrees: (((page.rotate % 360) + 360) % 360) as PdfLocator['rotation_degrees'],
    box_type: 'crop_box',
    rectangles: [
      { x: decimal(x1), y: decimal(y1), width: decimal(x2 - x1), height: decimal(y2 - y1) },
    ],
  };
}
