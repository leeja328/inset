#include <pebble.h>

static Window *s_window;
static Layer *s_canvas_layer;
static int s_hour;    // 0-23
static int s_minute;
static int s_mday;    // 1-31
static int s_wday;    // 0 = Sunday

#define SETTINGS_KEY 1

enum { WEIGHT_THIN = 0, WEIGHT_REGULAR = 1, WEIGHT_THICK = 2, WEIGHT_COUNT };

typedef struct {
  GColor background_color;
  GColor tick_color;
  GColor hand_color;
  GColor time_color;
  uint8_t time_weight;
  // Added later; kept at the end so settings saved by older versions still load
  bool minute_ticks;
  GColor progress_color;
  bool show_date;  // Day of week over day of month instead of hour over minute
  GColor hour_tick_color;
  bool hour_numbers;  // Thin numerals in place of the hour ticks
  bool thin_minute_ticks;  // Crisp single-pixel minute ticks
  bool rounded_digits;  // Round watches: digits curve to fill the circle inside the ticks
} Settings;

static Settings s_settings;

// ---------------------------------------------------------------------------------------------
// Digits: the same block seven-segment font as Momentous
// ---------------------------------------------------------------------------------------------

// Segment bits: a=top, b=top-right, c=bottom-right, d=bottom, e=bottom-left, f=top-left, g=middle
// Letters add a center column (top / bottom half) and the stepped leg of an R
enum {
  SEG_A = 1, SEG_B = 2, SEG_C = 4, SEG_D = 8, SEG_E = 16, SEG_F = 32, SEG_G = 64,
  SEG_CT = 128, SEG_CB = 256, SEG_RLEG = 512,
};

static const uint8_t s_digit_segments[10] = {
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F,         // 0
  SEG_B | SEG_C,                                         // 1 (drawn as a single bar)
  SEG_A | SEG_B | SEG_G | SEG_E | SEG_D,                 // 2
  SEG_A | SEG_B | SEG_G | SEG_C | SEG_D,                 // 3
  SEG_F | SEG_G | SEG_B | SEG_C,                         // 4
  SEG_A | SEG_F | SEG_G | SEG_C | SEG_D,                 // 5
  SEG_A | SEG_F | SEG_G | SEG_E | SEG_C | SEG_D,         // 6
  SEG_A | SEG_B | SEG_C,                                 // 7
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G, // 8
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_F | SEG_G,         // 9
};

// Block letters for the two-letter day names, in the same style as the digits
static uint16_t prv_letter_segments(char ch) {
  switch (ch) {
    case 'A': return SEG_A | SEG_B | SEG_C | SEG_E | SEG_F | SEG_G;
    case 'E': return SEG_A | SEG_D | SEG_E | SEG_F | SEG_G;
    case 'F': return SEG_A | SEG_E | SEG_F | SEG_G;
    case 'H': return SEG_B | SEG_C | SEG_E | SEG_F | SEG_G;
    case 'M': return SEG_A | SEG_B | SEG_C | SEG_E | SEG_F | SEG_CT;
    case 'O': return SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F;
    case 'R': return SEG_A | SEG_B | SEG_E | SEG_F | SEG_G | SEG_RLEG;
    case 'S': return SEG_A | SEG_C | SEG_D | SEG_F | SEG_G;
    case 'T': return SEG_A | SEG_CT | SEG_CB;
    case 'U': return SEG_B | SEG_C | SEG_D | SEG_E | SEG_F;
    case 'W': return SEG_B | SEG_C | SEG_D | SEG_E | SEG_F | SEG_CB;
    default: return 0;
  }
}

static void prv_draw_glyph(GContext *ctx, uint16_t segs, GRect box, int16_t t) {
  const int16_t x = box.origin.x, y = box.origin.y;
  const int16_t w = box.size.w, h = box.size.h;
  const int16_t mid = y + (h - t) / 2;
  const int16_t cx = x + (w - t) / 2;

  if (segs & SEG_CT) graphics_fill_rect(ctx, GRect(cx, y, t, mid - y + t), 0, GCornerNone);
  if (segs & SEG_CB) graphics_fill_rect(ctx, GRect(cx, mid, t, y + h - mid), 0, GCornerNone);
  if (segs & SEG_RLEG) {
    // Steps down from the middle bar: center column, across, then the right edge to the bottom
    const int16_t step = mid + (y + h - mid - t) / 2;
    graphics_fill_rect(ctx, GRect(cx, mid, t, step - mid + t), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(cx, step, x + w - cx, t), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(x + w - t, step, t, y + h - step), 0, GCornerNone);
  }
  if (segs & SEG_A) graphics_fill_rect(ctx, GRect(x, y, w, t), 0, GCornerNone);
  if (segs & SEG_D) graphics_fill_rect(ctx, GRect(x, y + h - t, w, t), 0, GCornerNone);
  if (segs & SEG_G) graphics_fill_rect(ctx, GRect(x, mid, w, t), 0, GCornerNone);
  if (segs & SEG_F) graphics_fill_rect(ctx, GRect(x, y, t, mid - y + t), 0, GCornerNone);
  if (segs & SEG_B) graphics_fill_rect(ctx, GRect(x + w - t, y, t, mid - y + t), 0, GCornerNone);
  if (segs & SEG_E) graphics_fill_rect(ctx, GRect(x, mid, t, y + h - mid), 0, GCornerNone);
  if (segs & SEG_C) graphics_fill_rect(ctx, GRect(x + w - t, mid, t, y + h - mid), 0, GCornerNone);
}

static void prv_draw_digit(GContext *ctx, int digit, GRect box, int16_t t) {
  if (digit == 1) {
    graphics_fill_rect(ctx, GRect(box.origin.x + box.size.w - t, box.origin.y, t, box.size.h), 0,
                       GCornerNone);
    return;
  }
  prv_draw_glyph(ctx, s_digit_segments[digit], box, t);
}

// Two-digit number filling area, digits side by side
static void prv_draw_number(GContext *ctx, int value, GRect area, int16_t gap, int16_t stroke) {
  const int16_t digit_w = (area.size.w - gap) / 2;
  prv_draw_digit(ctx, value / 10, GRect(area.origin.x, area.origin.y, digit_w, area.size.h),
                 stroke);
  prv_draw_digit(ctx, value % 10,
                 GRect(area.origin.x + area.size.w - digit_w, area.origin.y, digit_w,
                       area.size.h), stroke);
}

// Two letters filling area, side by side
static void prv_draw_letters(GContext *ctx, const char *text, GRect area, int16_t gap,
                             int16_t stroke) {
  const int16_t letter_w = (area.size.w - gap) / 2;
  prv_draw_glyph(ctx, prv_letter_segments(text[0]),
                 GRect(area.origin.x, area.origin.y, letter_w, area.size.h), stroke);
  prv_draw_glyph(ctx, prv_letter_segments(text[1]),
                 GRect(area.origin.x + area.size.w - letter_w, area.origin.y, letter_w,
                       area.size.h), stroke);
}

// ---------------------------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------------------------

// Point at distance dist from center along angle (0 = 12 o'clock, clockwise)
static GPoint prv_polar(GPoint center, int32_t angle, int32_t dist) {
  return GPoint(center.x + sin_lookup(angle) * dist / TRIG_MAX_RATIO,
                center.y - cos_lookup(angle) * dist / TRIG_MAX_RATIO);
}

// Distance from center along angle to the edge of a box with the given half extents (or circle)
static int32_t prv_edge_distance(int32_t angle, int16_t half_w, int16_t half_h) {
#if defined(PBL_ROUND)
  (void)half_h;
  return half_w;
#else
  const int32_t s = abs(sin_lookup(angle));
  const int32_t c = abs(cos_lookup(angle));
  int32_t dist = INT32_MAX;
  if (s > 0) dist = (int32_t)half_w * TRIG_MAX_RATIO / s;
  if (c > 0) {
    const int32_t d = (int32_t)half_h * TRIG_MAX_RATIO / c;
    if (d < dist) dist = d;
  }
  return dist;
#endif
}

typedef struct {
  GPoint center;
  int16_t tick_len;
  int16_t tick_w;
  int16_t half_w;  // half the screen width / height
  int16_t half_h;
} Face;

static Face prv_face(GRect bounds) {
  const int16_t base = bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h;
  return (Face) {
    .center = grect_center_point(&bounds),
    .tick_len = base * 26 / 200,
    .tick_w = base >= 180 ? 3 : 2,
    .half_w = bounds.size.w / 2,
    .half_h = bounds.size.h / 2,
  };
}

// ---------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------

// Draws the tick at minute position i (0-59); hour positions are every 5th
static void prv_draw_tick(GContext *ctx, Face f, int i, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  graphics_context_set_stroke_color(ctx, color);
  const GPoint c = f.center;
  const int32_t angle = TRIG_MAX_ANGLE * i / 60;

  if (i % 5 != 0) {
    // Minute tick: shorter and thinner than the hour ticks
    // Thin ones are a single pixel without antialiasing, which would otherwise smear them wider
    const int16_t len = f.tick_len / 2;
    const bool thin = s_settings.thin_minute_ticks;
    graphics_context_set_stroke_width(ctx, thin ? 1 : (f.tick_w > 2 ? f.tick_w - 1 : 1));
    graphics_context_set_antialiased(ctx, !thin);
    graphics_draw_line(ctx, prv_polar(c, angle, prv_edge_distance(angle, f.half_w - len,
                                                                  f.half_h - len)),
                       prv_polar(c, angle, prv_edge_distance(angle, f.half_w, f.half_h) + 2));
    graphics_context_set_antialiased(ctx, true);
    return;
  }

  const int16_t t = f.tick_w, len = f.tick_len;
  const int32_t outer = prv_edge_distance(angle, f.half_w, f.half_h) + t;
  if (i == 0) {
    // Double tick at 12
    const int16_t gap = t + 1;
    const int16_t top = c.y - outer;
    graphics_fill_rect(ctx, GRect(c.x - gap / 2 - t - (gap & 1), top, t, len + t), 0,
                       GCornerNone);
    graphics_fill_rect(ctx, GRect(c.x + gap / 2 + 1, top, t, len + t), 0, GCornerNone);
    return;
  }
#if !defined(PBL_ROUND)
  // Straight ticks are filled rectangles so they stay crisp
  if (i == 15 || i == 45) {
    const int16_t x = i == 15 ? 2 * f.half_w - len : 0;
    graphics_fill_rect(ctx, GRect(x, c.y - t / 2, len, t), 0, GCornerNone);
    return;
  }
  if (i == 30) {
    graphics_fill_rect(ctx, GRect(c.x - t / 2, 2 * f.half_h - len, t, len), 0, GCornerNone);
    return;
  }
#endif
  graphics_context_set_stroke_width(ctx, t);
  graphics_draw_line(ctx,
                     prv_polar(c, angle, prv_edge_distance(angle, f.half_w - len, f.half_h - len)),
                     prv_polar(c, angle, outer));
}

// Maps a point in a numeral's own frame (u to its right, v toward its bottom, in pixels from its
// center) onto the screen. The numeral's bottom faces along angle, away from the center.
typedef struct {
  GPoint origin;
  int32_t sin_a, cos_a;
} NumeralFrame;

static GPoint prv_numeral_point(const NumeralFrame *nf, int32_t u, int32_t v) {
  // v axis = (sin a, -cos a), u axis = (-cos a, -sin a)
  const int32_t half = TRIG_MAX_RATIO / 2;
  const int32_t dx = -u * nf->cos_a + v * nf->sin_a;
  const int32_t dy = -u * nf->sin_a - v * nf->cos_a;
  return GPoint(nf->origin.x + (dx >= 0 ? dx + half : dx - half) / TRIG_MAX_RATIO,
                nf->origin.y + (dy >= 0 ? dy + half : dy - half) / TRIG_MAX_RATIO);
}

static void prv_numeral_line(GContext *ctx, const NumeralFrame *nf, int32_t u0, int32_t v0,
                             int32_t u1, int32_t v1) {
  graphics_draw_line(ctx, prv_numeral_point(nf, u0, v0), prv_numeral_point(nf, u1, v1));
}

// One digit as line strokes in the box [x0, x1] x [y0, y1] of the numeral's frame
static void prv_draw_numeral_digit(GContext *ctx, const NumeralFrame *nf, int digit, int32_t x0,
                                   int32_t y0, int32_t x1, int32_t y1) {
  if (digit == 1) {
    const int32_t xm = (x0 + x1) / 2;
    prv_numeral_line(ctx, nf, xm, y0, xm, y1);
    return;
  }
  const int32_t ym = (y0 + y1) / 2;
  const uint8_t segs = s_digit_segments[digit];
  if (segs & SEG_A) prv_numeral_line(ctx, nf, x0, y0, x1, y0);
  if (segs & SEG_D) prv_numeral_line(ctx, nf, x0, y1, x1, y1);
  if (segs & SEG_G) prv_numeral_line(ctx, nf, x0, ym, x1, ym);
  if (segs & SEG_F) prv_numeral_line(ctx, nf, x0, y0, x0, ym);
  if (segs & SEG_B) prv_numeral_line(ctx, nf, x1, y0, x1, ym);
  if (segs & SEG_E) prv_numeral_line(ctx, nf, x0, ym, x0, y1);
  if (segs & SEG_C) prv_numeral_line(ctx, nf, x1, ym, x1, y1);
}

// Draws the hour at position i (every 5th minute) as thin numerals in the tick's place, the top
// of the numerals pointing at the center and the bottom at the edge
static void prv_draw_hour_number(GContext *ctx, Face f, int i, GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 1);
  const int hour = i == 0 ? 12 : i / 5;
  const int32_t angle = TRIG_MAX_ANGLE * i / 60;

  // Every number is about as wide as the others: two-digit hours squeeze their digits
  const int32_t h = f.tick_len - 1;
  const int32_t w = hour >= 10 ? h * 13 / 40 : h * 10 / 40;
  const int32_t outer = prv_edge_distance(angle, f.half_w, f.half_h);
  // 9 through 12 are turned around so their tops face the edge instead
  const int32_t flip = hour >= 9 ? -1 : 1;
  const NumeralFrame nf = {
    .origin = prv_polar(f.center, angle, outer - h / 2 - 2),
    .sin_a = flip * sin_lookup(angle),
    .cos_a = flip * cos_lookup(angle),
  };
  const int32_t x0 = -w / 2, x1 = x0 + w, y0 = -h / 2, y1 = y0 + h;
  if (hour < 10) {
    prv_draw_numeral_digit(ctx, &nf, hour, x0, y0, x1, y1);
  } else {
    // The leading 1 is a single line, so the second digit gets nearly the full width
    const int32_t gap = 2;
    prv_numeral_line(ctx, &nf, x0, y0, x0, y1);
    prv_draw_numeral_digit(ctx, &nf, hour % 10, x0 + gap, y0, x1, y1);
  }
}

static void prv_draw_hour_mark(GContext *ctx, Face f, int i, GColor color) {
  if (s_settings.hour_numbers) {
    prv_draw_hour_number(ctx, f, i, color);
  } else {
    prv_draw_tick(ctx, f, i, color);
  }
}

static void prv_draw_ticks(GContext *ctx, Face f) {
  // When the two colors match (always on black-and-white watches) the bar can't show by color,
  // so minute ticks past the current minute are left out instead
  const bool same_color = gcolor_equal(s_settings.progress_color, s_settings.tick_color);
  for (int i = 0; i < 60; i++) {
    if (s_settings.minute_ticks) {
      // Every tick up to the current minute lights up like a progress bar
      const bool passed = i <= s_minute;
      if (same_color && !passed && i % 5 != 0) {
        continue;
      }
      if (i % 5 == 0) {
        prv_draw_hour_mark(ctx, f, i,
                           passed ? s_settings.progress_color : s_settings.hour_tick_color);
      } else {
        prv_draw_tick(ctx, f, i, passed ? s_settings.progress_color : s_settings.tick_color);
      }
    } else if (i % 5 == 0) {
      prv_draw_hour_mark(ctx, f, i, s_settings.hour_tick_color);
    }
  }
}

// The square inside the ticks that the digital time fills
static GRect prv_time_area(Face f) {
  const int16_t margin = f.tick_len / 4 + 2;
#if defined(PBL_ROUND)
  // Largest square in the circle inside the ticks
  const int16_t r = f.half_w - f.tick_len - margin;
  const int16_t half = r * 707 / 1000;
  return GRect(f.center.x - half, f.center.y - half, half * 2, half * 2);
#else
  const int16_t inset = f.tick_len + margin;
  return GRect(inset, inset, 2 * f.half_w - 2 * inset, 2 * f.half_h - 2 * inset);
#endif
}

#if defined(PBL_ROUND)
// ---------------------------------------------------------------------------------------------
// Wrapped digits: each glyph fills a quarter of the circle, its outer edges following the arc
// ---------------------------------------------------------------------------------------------

// Coordinates within a quadrant are distances from the center: u sideways, v up or down
typedef struct {
  GPoint center;
  int16_t radius;
  int16_t gap;     // Distance from the center lines to the glyph
  int16_t stroke;
  bool left, top;
} Quadrant;

static int16_t prv_isqrt(int32_t n) {
  int16_t root = 0;
  while ((int32_t)(root + 1) * (root + 1) <= n) root++;
  return root;
}

// How far the circle reaches along one axis at the given distance along the other
static int16_t prv_quadrant_reach(const Quadrant *q, int16_t dist) {
  return prv_isqrt((int32_t)q->radius * q->radius - (int32_t)dist * dist);
}

static void prv_quadrant_rect(GContext *ctx, const Quadrant *q, int16_t u0, int16_t v0,
                              int16_t u1, int16_t v1) {
  if (u1 <= u0 || v1 <= v0) return;
  graphics_fill_rect(ctx, GRect(q->left ? q->center.x - u1 : q->center.x + u0,
                                q->top ? q->center.y - v1 : q->center.y + v0,
                                u1 - u0, v1 - v0), 0, GCornerNone);
}

// Piece of the outer ring between two elevations (0 = level with the center, 90 degrees = above
// or below it)
static void prv_quadrant_arc(GContext *ctx, const Quadrant *q, int32_t from, int32_t to) {
  const int32_t level = q->left ? DEG_TO_TRIGANGLE(270) : DEG_TO_TRIGANGLE(90);
  const bool clockwise = q->left == q->top;
  const GRect circle = GRect(q->center.x - q->radius, q->center.y - q->radius,
                             2 * q->radius, 2 * q->radius);
  graphics_fill_radial(ctx, circle, GOvalScaleModeFitCircle, q->stroke,
                       clockwise ? level + from : level - to,
                       clockwise ? level + to : level - from);
}

static void prv_draw_wrapped_glyph(GContext *ctx, const Quadrant *q, uint16_t segs) {
  const int16_t r = q->radius, g = q->gap, t = q->stroke;
  const int16_t inner = g + t;
  const int16_t mid = (g + r - t) / 2;  // Near edge of the middle bar
  const int16_t col = (g + r - t) / 2;  // Near edge of the center column

  // Which segments lie on the arc depends on the quadrant
  const uint16_t arc_h = q->top ? SEG_A : SEG_D;
  const uint16_t flat_h = q->top ? SEG_D : SEG_A;
  const uint16_t upper_out = q->left ? SEG_F : SEG_B, lower_out = q->left ? SEG_E : SEG_C;
  const uint16_t upper_in = q->left ? SEG_B : SEG_F, lower_in = q->left ? SEG_C : SEG_E;
  const uint16_t arc_far = q->top ? upper_out : lower_out;
  const uint16_t arc_near = q->top ? lower_out : upper_out;
  const uint16_t in_far = q->top ? upper_in : lower_in;
  const uint16_t in_near = q->top ? lower_in : upper_in;

  const int32_t tip = atan2_lookup(g, r);
  const int32_t mid_low = atan2_lookup(mid, prv_quadrant_reach(q, mid));
  const int32_t mid_high = atan2_lookup(mid + t, prv_quadrant_reach(q, mid + t));

  if (segs & arc_h) prv_quadrant_arc(ctx, q, DEG_TO_TRIGANGLE(45), TRIG_MAX_ANGLE / 4 - tip);
  if (segs & arc_far) prv_quadrant_arc(ctx, q, mid_low, DEG_TO_TRIGANGLE(62));
  if (segs & arc_near) prv_quadrant_arc(ctx, q, tip, mid_high);

  // Straight bars stop where their outer corner meets the circle
  if (segs & flat_h) prv_quadrant_rect(ctx, q, g, g, prv_quadrant_reach(q, inner), inner);
  if (segs & SEG_G) prv_quadrant_rect(ctx, q, g, mid, prv_quadrant_reach(q, mid + t), mid + t);
  if (segs & in_far) prv_quadrant_rect(ctx, q, g, mid, inner, prv_quadrant_reach(q, inner));
  if (segs & in_near) prv_quadrant_rect(ctx, q, g, g, inner, mid + t);

  // Letters only (always in the top half)
  const int16_t col_top = prv_quadrant_reach(q, col + t);
  if (segs & SEG_CT) prv_quadrant_rect(ctx, q, col, mid, col + t, col_top);
  if (segs & SEG_CB) prv_quadrant_rect(ctx, q, col, g, col + t, mid + t);
  if (segs & SEG_RLEG) {
    const int16_t step = (g + mid) / 2;
    const int16_t end = r - t;
    prv_quadrant_rect(ctx, q, col, step, col + t, mid + t);
    prv_quadrant_rect(ctx, q, col, step, end, step + t);
    prv_quadrant_rect(ctx, q, end - t, g, end, step + t);
  }
}

static void prv_draw_wrapped_digit(GContext *ctx, const Quadrant *q, int digit) {
  if (digit == 1) {
    // A single bar down the middle of the quadrant
    const int16_t u = (q->gap + q->radius - q->stroke) / 2;
    prv_quadrant_rect(ctx, q, u, q->gap, u + q->stroke, prv_quadrant_reach(q, u + q->stroke));
    return;
  }
  if (digit == 7 && q->top && !q->left) {
    // On the arc alone a 7 is a bare quarter circle here, so it gets a slanted leg instead
    const int16_t r = q->radius, g = q->gap, t = q->stroke;
    prv_quadrant_arc(ctx, q, DEG_TO_TRIGANGLE(40), TRIG_MAX_ANGLE / 4 - atan2_lookup(g, r));
    const int16_t top_u = r * 766 / 1000, top_v = r * 643 / 1000;  // The arc's end at 40 degrees
    const int16_t foot_u = r * 3 / 10;
    const int16_t w = t * 5 / 4;  // Horizontal width that makes the slanted stroke t thick
    GPoint points[4] = {
      GPoint(q->center.x + top_u, q->center.y - top_v),
      GPoint(q->center.x + foot_u + w, q->center.y - g),
      GPoint(q->center.x + foot_u, q->center.y - g),
      GPoint(q->center.x + top_u - w, q->center.y - top_v),
    };
    GPath leg = { .num_points = 4, .points = points };
    gpath_draw_filled(ctx, &leg);
    return;
  }
  prv_draw_wrapped_glyph(ctx, q, s_digit_segments[digit]);
}

// Draws the top row as the given letters, or as the number top when letters is NULL
static void prv_draw_wrapped_time(GContext *ctx, Face f, const char *letters, int top, int bottom,
                                  int16_t weight) {
  Quadrant q = {
    .center = f.center,
    .radius = f.half_w - f.tick_len - (f.tick_len / 4 + 2),
  };
  q.gap = q.radius / 20;
  q.stroke = (q.radius - q.gap) * weight / 62;
  for (int i = 0; i < 4; i++) {
    q.top = i < 2;
    q.left = i % 2 == 0;
    if (q.top && letters) {
      prv_draw_wrapped_glyph(ctx, &q, prv_letter_segments(letters[i]));
    } else {
      const int value = q.top ? top : bottom;
      prv_draw_wrapped_digit(ctx, &q, q.left ? value / 10 : value % 10);
    }
  }
}
#endif

static void prv_draw_time(GContext *ctx, Face f) {
  const GRect area = prv_time_area(f);
  const int16_t row_gap = area.size.h * 8 / 156;
  const int16_t digit_gap = area.size.w * 8 / 132;
  const int16_t row_h = (area.size.h - row_gap) / 2;
  const int16_t digit_w = (area.size.w - digit_gap) / 2;
  static const int16_t weights[WEIGHT_COUNT] = { 5, 8, 14 };
  const uint8_t weight = s_settings.time_weight < WEIGHT_COUNT ? s_settings.time_weight
                                                                : WEIGHT_REGULAR;
  int16_t stroke = digit_w * weights[weight] / 62;
  if (stroke < 1) stroke = 1;

  const GRect top_row = GRect(area.origin.x, area.origin.y, area.size.w, row_h);
  const GRect bottom_row =
      GRect(area.origin.x, area.origin.y + area.size.h - row_h, area.size.w, row_h);
  graphics_context_set_fill_color(ctx, s_settings.time_color);

  static const char *const day_names[7] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
  const char *letters = s_settings.show_date ? day_names[s_wday % 7] : NULL;
  int hour = s_hour;
  if (!clock_is_24h_style()) {
    hour %= 12;
    if (hour == 0) hour = 12;
  }
  const int bottom = s_settings.show_date ? s_mday : s_minute;

#if defined(PBL_ROUND)
  if (s_settings.rounded_digits) {
    prv_draw_wrapped_time(ctx, f, letters, hour, bottom, weights[weight]);
    return;
  }
#endif

  if (letters) {
    prv_draw_letters(ctx, letters, top_row, digit_gap, stroke);
  } else {
    prv_draw_number(ctx, hour, top_row, digit_gap, stroke);
  }
  prv_draw_number(ctx, bottom, bottom_row, digit_gap, stroke);
}

// A hand floats free of the center: it runs from start to end along angle
static void prv_draw_hand(GContext *ctx, GPoint c, int32_t angle, int16_t start, int16_t end,
                          int16_t width) {
  const GPoint a = prv_polar(c, angle, start);
  const GPoint b = prv_polar(c, angle, end);
  // Background-colored outline keeps the hand readable over the digits
  graphics_context_set_stroke_color(ctx, s_settings.background_color);
  graphics_context_set_stroke_width(ctx, width + 4);
  graphics_draw_line(ctx, a, b);
  graphics_context_set_stroke_color(ctx, s_settings.hand_color);
  graphics_context_set_stroke_width(ctx, width);
  graphics_draw_line(ctx, a, b);
}

static void prv_draw_hands(GContext *ctx, Face f) {
  const int16_t base = f.half_w < f.half_h ? f.half_w * 2 : f.half_h * 2;
  const int16_t width = base >= 180 ? 7 : 5;
  const int16_t start = base * 14 / 200;
  const int32_t reach = prv_edge_distance(0, f.half_w - f.tick_len, f.half_h - f.tick_len);

  const int32_t minute_angle = TRIG_MAX_ANGLE * s_minute / 60;
  const int32_t hour_angle = TRIG_MAX_ANGLE * ((s_hour % 12) * 60 + s_minute) / 720;

  // Minute hand reaches the inner ends of the ticks, hour hand a bit over halfway
  prv_draw_hand(ctx, f.center, minute_angle, start,
                prv_edge_distance(minute_angle, f.half_w - f.tick_len, f.half_h - f.tick_len) - 4,
                width);
  prv_draw_hand(ctx, f.center, hour_angle, start, reach * 60 / 100, width);

  // Small pivot dot, matching the hands
  graphics_context_set_fill_color(ctx, s_settings.hand_color);
  graphics_fill_circle(ctx, f.center, base >= 180 ? 3 : 2);
}

static void prv_canvas_update_proc(Layer *layer, GContext *ctx) {
  graphics_context_set_antialiased(ctx, true);
  const Face f = prv_face(layer_get_bounds(layer));
  prv_draw_ticks(ctx, f);
  prv_draw_time(ctx, f);
  prv_draw_hands(ctx, f);
}

// ---------------------------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------------------------

static void prv_default_settings(void) {
  s_settings.background_color = GColorBlack;
  s_settings.tick_color = PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite);
  s_settings.hand_color = GColorWhite;
  s_settings.time_color = PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite);
  s_settings.time_weight = WEIGHT_REGULAR;
  s_settings.minute_ticks = false;
  s_settings.progress_color = PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite);
  s_settings.show_date = false;
  s_settings.hour_tick_color = s_settings.tick_color;
  s_settings.hour_numbers = false;
  s_settings.thin_minute_ticks = false;
  s_settings.rounded_digits = false;
}

static void prv_load_settings(void) {
  prv_default_settings();
  const int read = persist_read_data(SETTINGS_KEY, &s_settings, sizeof(s_settings));
  if (read > 0 && read < (int)offsetof(Settings, hour_numbers)) {
    // Saved before hour ticks had their own color: keep them matching the other ticks
    s_settings.hour_tick_color = s_settings.tick_color;
  }
}

// Clay sends select values as strings, other values as integers
static int32_t prv_tuple_int(const Tuple *tuple) {
  return tuple->type == TUPLE_CSTRING ? atoi(tuple->value->cstring) : tuple->value->int32;
}

static void prv_read_color(DictionaryIterator *iter, uint32_t key, GColor *out) {
  Tuple *t = dict_find(iter, key);
  if (t) {
    *out = GColorFromHEX(t->value->int32);
  }
}

static void prv_inbox_received_handler(DictionaryIterator *iter, void *context) {
  prv_read_color(iter, MESSAGE_KEY_BackgroundColor, &s_settings.background_color);
  prv_read_color(iter, MESSAGE_KEY_TickColor, &s_settings.tick_color);
  prv_read_color(iter, MESSAGE_KEY_HandColor, &s_settings.hand_color);
  prv_read_color(iter, MESSAGE_KEY_TimeColor, &s_settings.time_color);
  prv_read_color(iter, MESSAGE_KEY_ProgressColor, &s_settings.progress_color);
  prv_read_color(iter, MESSAGE_KEY_HourTickColor, &s_settings.hour_tick_color);
  Tuple *thin_minute_t = dict_find(iter, MESSAGE_KEY_ThinMinuteTicks);
  if (thin_minute_t) {
    s_settings.thin_minute_ticks = prv_tuple_int(thin_minute_t) == 1;
  }
  Tuple *rounded_digits_t = dict_find(iter, MESSAGE_KEY_RoundedDigits);
  if (rounded_digits_t) {
    s_settings.rounded_digits = prv_tuple_int(rounded_digits_t) == 1;
  }
  Tuple *hour_numbers_t = dict_find(iter, MESSAGE_KEY_HourNumbers);
  if (hour_numbers_t) {
    s_settings.hour_numbers = prv_tuple_int(hour_numbers_t) == 1;
  }
  Tuple *minute_ticks_t = dict_find(iter, MESSAGE_KEY_MinuteTicks);
  if (minute_ticks_t) {
    s_settings.minute_ticks = prv_tuple_int(minute_ticks_t) == 1;
  }
  Tuple *show_date_t = dict_find(iter, MESSAGE_KEY_ShowDate);
  if (show_date_t) {
    s_settings.show_date = prv_tuple_int(show_date_t) == 1;
  }
  Tuple *weight_t = dict_find(iter, MESSAGE_KEY_TimeWeight);
  if (weight_t) {
    s_settings.time_weight = prv_tuple_int(weight_t);
  }

  persist_write_data(SETTINGS_KEY, &s_settings, sizeof(s_settings));
  window_set_background_color(s_window, s_settings.background_color);
  if (s_canvas_layer) {
    layer_mark_dirty(s_canvas_layer);
  }
}

// ---------------------------------------------------------------------------------------------
// App lifecycle
// ---------------------------------------------------------------------------------------------

static void prv_update_time(void) {
  time_t now = time(NULL);
  struct tm *tick_time = localtime(&now);
  s_hour = tick_time->tm_hour;
  s_minute = tick_time->tm_min;
  s_mday = tick_time->tm_mday;
  s_wday = tick_time->tm_wday;
  if (s_canvas_layer) {
    layer_mark_dirty(s_canvas_layer);
  }
}

static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  prv_update_time();
}

static void prv_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  s_canvas_layer = layer_create(layer_get_bounds(window_layer));
  layer_set_update_proc(s_canvas_layer, prv_canvas_update_proc);
  layer_add_child(window_layer, s_canvas_layer);
  prv_update_time();
}

static void prv_window_unload(Window *window) {
  layer_destroy(s_canvas_layer);
  s_canvas_layer = NULL;
}

static void prv_init(void) {
  prv_load_settings();

  s_window = window_create();
  window_set_background_color(s_window, s_settings.background_color);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
  app_message_register_inbox_received(prv_inbox_received_handler);
  app_message_open(256, 64);
}

static void prv_deinit(void) {
  tick_timer_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}
