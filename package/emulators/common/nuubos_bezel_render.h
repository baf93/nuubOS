/* nuubOS bezel: what the GL and the Vulkan drivers draw alike (the bezel
 * on the CPU into an RGBA buffer; each driver uploads and draws it). */
#ifndef NUUBOS_BEZEL_H
#define NUUBOS_BEZEL_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * nuubOS bezel (replaces the bezel shader passes): the picture keeps the
 * presentation RetroArch gives it without a bezel, and the bezel fills the
 * rest of the screen. It is drawn on the CPU (the look of the former
 * bezel.glsl: nuubOS matte tinted with the system colour, lip, accent line,
 * platform silhouette, face buttons) into a texture only when the
 * screen or the picture rectangle changes; every frame copies it into the
 * bands around the picture (scissor) with the stock shader. The two
 * full-screen shader passes cost N64 and PSP games up to 40 % of their
 * speed on the H700's Mali-G31 (God of War 30.6 -> 48 fps without them).
 * Enabled by the session manager with NUUBOS_RA_BEZEL="r g b style icon
 * logo bg_r bg_g bg_b text_r text_g text_b accent_r accent_g accent_b"
 * (colours 0..1, style 1 = handheld body, icon "-" = none).
 */
static struct
{
   bool parsed, enabled;
   float sys[3], bg[3], text[3], accent[3];
   bool handheld;
   struct texture_image icon, logo;
   unsigned w, h;
   int vx, vy, vw, vh;
} nuubos_bezel;

static void nuubos_bezel_parse(void)
{
   char icon[512], logo[512];
   const char *env = getenv("NUUBOS_RA_BEZEL");
   int style       = 0;

   nuubos_bezel.parsed = true;
   if (!env || sscanf(env, "%f %f %f %d %511s %511s %f %f %f %f %f %f %f %f %f",
            &nuubos_bezel.sys[0], &nuubos_bezel.sys[1], &nuubos_bezel.sys[2],
            &style, icon, logo,
            &nuubos_bezel.bg[0], &nuubos_bezel.bg[1], &nuubos_bezel.bg[2],
            &nuubos_bezel.text[0], &nuubos_bezel.text[1], &nuubos_bezel.text[2],
            &nuubos_bezel.accent[0], &nuubos_bezel.accent[1], &nuubos_bezel.accent[2]) != 15)
      return;
   nuubos_bezel.handheld = style == 1;
   if (strcmp(icon, "-") && !image_texture_load(&nuubos_bezel.icon, icon))
      memset(&nuubos_bezel.icon, 0, sizeof(nuubos_bezel.icon));
   if (!image_texture_load(&nuubos_bezel.logo, logo))
      return;
   nuubos_bezel.enabled = true;
}

static float nb_clamp(float v, float lo, float hi)
{
   return v < lo ? lo : v > hi ? hi : v;
}

static float nb_smooth(float e0, float e1, float x)
{
   float t = nb_clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
   return t * t * (3.0f - 2.0f * t);
}

static void nb_mix(float *c, const float *o, float a)
{
   c[0] += (o[0] - c[0]) * a;
   c[1] += (o[1] - c[1]) * a;
   c[2] += (o[2] - c[2]) * a;
}

/* Signed distance to a rounded box of half size (bx, by), radius r. */
static float nb_round_box(float px, float py, float bx, float by, float r)
{
   float qx = fabsf(px) - bx + r, qy = fabsf(py) - by + r;
   float mx = qx > 0.0f ? qx : 0.0f, my = qy > 0.0f ? qy : 0.0f;
   float in = qx > qy ? qx : qy;
   return sqrtf(mx * mx + my * my) + (in < 0.0f ? in : 0.0f) - r;
}

/* Coverage of the system icon drawn in a box of side b at (ox, oy): its
 * alpha averaged over the pixel's footprint (the shader used mipmaps). */
static float nb_stamp(float px, float py, float ox, float oy, float b)
{
   const struct texture_image *im = &nuubos_bezel.icon;
   float u = (px - ox) / b, v = (py - oy) / b;
   float fx, fy;
   int x0, x1, y0, y1, x, y, n = 0;
   unsigned sum = 0;

   if (!im->pixels || u < 0.0f || v < 0.0f || u > 1.0f || v > 1.0f)
      return 0.0f;
   fx = (float)im->width / b;
   fy = (float)im->height / b;
   x0 = (int)(u * im->width - fx * 0.5f);
   x1 = (int)(u * im->width + fx * 0.5f);
   y0 = (int)(v * im->height - fy * 0.5f);
   y1 = (int)(v * im->height + fy * 0.5f);
   for (y = y0; y <= y1; y++)
      for (x = x0; x <= x1; x++)
      {
         if (x < 0 || y < 0 || x >= (int)im->width || y >= (int)im->height)
            continue;
         sum += im->pixels[y * im->width + x] >> 24;
         n++;
      }
   return n ? (float)sum / (255.0f * n) : 0.0f;
}

/* The dot-matrix logo at dot pitch k; (qx, qy) in logo pixels (x along
 * the word, y down the letters). Returns the coverage, rgb the colour. */
static float nb_logo(float qx, float qy, float k, float *rgb)
{
   const struct texture_image *im = &nuubos_bezel.logo;
   float cx = floorf(qx / k), cy = floorf(qy / k), s, d;
   uint32_t t;

   if (cx < 0.0f || cy < 0.0f || cx >= (float)im->width || cy >= (float)im->height)
      return 0.0f;
   t = im->pixels[(unsigned)cy * im->width + (unsigned)cx];
   if ((t >> 24) < 128)
      return 0.0f;
   s = k - (floorf(k / 6.0f) > 1.0f ? floorf(k / 6.0f) : 1.0f);
   d = nb_round_box(qx - cx * k - s * 0.5f, qy - cy * k - s * 0.5f,
         s * 0.5f, s * 0.5f, s * 0.25f);
   memcpy(rgb, nuubos_bezel.text, sizeof(float) * 3);
   nb_mix(rgb, nuubos_bezel.accent, ((t >> 8) & 0xFF) / 255.0f);
   return nb_clamp(0.5f - d, 0.0f, 1.0f);
}

/* The four face-button dots, south one filled. */
static float nb_dots(float px, float py, float cx, float cy, float r, float aa,
      float *filled)
{
   float g = r * 2.6f, qx = px - cx, qy = py - cy, best;
   float n = fabsf(sqrtf(qx * qx + (qy + g) * (qy + g)) - r * 0.78f);
   float w = fabsf(sqrtf((qx + g) * (qx + g) + qy * qy) - r * 0.78f);
   float e = fabsf(sqrtf((qx - g) * (qx - g) + qy * qy) - r * 0.78f);
   best = n < w ? n : w;
   best = best < e ? best : e;
   *filled = 1.0f - nb_smooth(r - aa, r + aa, sqrtf(qx * qx + (qy - g) * (qy - g)));
   return 1.0f - nb_smooth(r * 0.22f - aa, r * 0.22f + aa, best);
}

/* nuubOS's own bezel of a W x H screen around the picture at (ox, oy) size
 * sw x sh (top-left origin), RGBA, picture pixels left untouched. */
static void nb_default_render(uint8_t *out, int W, int H,
      float ox, float oy, float sw, float sh)
{
   float u      = H / 480.0f, aa = 0.75f;
   float cx     = ox + sw * 0.5f, cy = oy + sh * 0.5f;
   float left   = ox > 0.0f ? ox : 0.0f;
   float right  = W - ox - sw > 0.0f ? W - ox - sw : 0.0f;
   float top    = oy > 0.0f ? oy : 0.0f;
   float bottom = H - oy - sh > 0.0f ? H - oy - sh : 0.0f;
   float panel  = left < right ? left : right;
   bool sides   = panel >= 56.0f * u;
   /* nuubOS Picture Position: the strip is the larger band (the bottom
    * one when they are equal), the accent line on its side */
   bool above   = top > bottom;
   float band   = above ? top : bottom;
   bool strip   = band >= 26.0f * u;
   float lip    = (nuubos_bezel.handheld ? 5.0f : 3.0f) * u;
   float base[3], ink[3], one[3] = { 1.0f, 1.0f, 1.0f }, dark[3] = { 0.02f, 0.02f, 0.02f };
   int x, y;

   if (nuubos_bezel.handheld)
   {
      base[0] = 0.17f; base[1] = 0.18f; base[2] = 0.19f;
      nb_mix(base, nuubos_bezel.sys, 0.34f);
   }
   else
   {
      memcpy(base, nuubos_bezel.bg, sizeof(base));
      nb_mix(base, nuubos_bezel.sys, 0.14f);
   }
   memcpy(ink, nuubos_bezel.sys, sizeof(ink));
   nb_mix(ink, one, 0.30f);

   for (y = 0; y < H; y++)
      for (x = 0; x < W; x++)
      {
         float px = x + 0.5f, py = y + 0.5f;
         float ux = px / W - 0.5f, uy = py / H - 0.5f;
         float col[3], shade, d, under;
         uint8_t *o = out + ((size_t)y * W + x) * 4;

         if (px >= ox && py >= oy && px < ox + sw && py < oy + sh)
            continue;
         shade  = 1.06f - 0.16f * (py / H) - 0.35f * (ux * ux + uy * uy);
         col[0] = base[0] * shade; col[1] = base[1] * shade; col[2] = base[2] * shade;
         /* lip around the picture: a darker recess, softly shadowed */
         d = nb_round_box(px - cx, py - cy, sw * 0.5f, sh * 0.5f, 2.0f * u);
         {
            float s = nb_smooth(lip, lip + 6.0f * u, d);
            float k = 0.45f + 0.55f * s;
            col[0] *= k; col[1] *= k; col[2] *= k;
         }
         nb_mix(col, dark, 1.0f - nb_smooth(0.0f, lip, d));
         /* the Mood's accent line under the picture (over it when the
          * strip is above) */
         under = above ? oy - py : py - (oy + sh);
         if (band >= 6.0f * u && under >= 0.0f)
         {
            float line = 1.0f - nb_smooth(1.5f * u - aa, 1.5f * u + aa, fabsf(under - 3.0f * u));
            float span = 1.0f - nb_smooth(sw * 0.5f - 1.0f, sw * 0.5f + 1.0f, fabsf(px - cx));
            nb_mix(col, nuubos_bezel.accent, line * span);
         }
         if (sides && py >= oy && py < oy + sh)
         {
            if (px < left)
            {
               float box = panel * 0.86f < sh * 0.62f ? panel * 0.86f : sh * 0.62f;
               nb_mix(col, ink, 0.92f * nb_stamp(px, py, (left - box) * 0.5f, cy - box * 0.5f, box));
            }
            else
            {
               /* the face buttons */
               float filled, ring, ink2[3] = { ink[0] * 0.85f, ink[1] * 0.85f, ink[2] * 0.85f };
               float r = fminf(right * 0.085f, 10.0f * u);
               ring = nb_dots(px, py, W - right * 0.5f, cy, r, aa, &filled);
               nb_mix(col, ink2, ring);
               nb_mix(col, nuubos_bezel.accent, filled);
            }
         }
         else if (strip && (above ? py < oy : py > oy + sh))
         {
            /* the strip: silhouette at the left end, the face buttons at the
             * right one (unless the side panels show them) */
            float y0 = (above ? 0.0f : oy + sh) + 6.0f * u, h = band - 12.0f * u;
            if (!sides)
            {
               float box = fminf(h, 64.0f * u), r = box * 0.12f, filled, ring;
               nb_mix(col, ink, 0.92f * nb_stamp(px, py, left + 10.0f * u, y0 + (h - box) * 0.5f, box));
               ring = nb_dots(px, py, W - right - 10.0f * u - box * 0.5f, y0 + h * 0.5f, r, aa, &filled);
               nb_mix(col, ink, 0.92f * ring);
               nb_mix(col, nuubos_bezel.accent, filled);
            }
         }
         o[0] = (uint8_t)(nb_clamp(col[0], 0.0f, 1.0f) * 255.0f + 0.5f);
         o[1] = (uint8_t)(nb_clamp(col[1], 0.0f, 1.0f) * 255.0f + 0.5f);
         o[2] = (uint8_t)(nb_clamp(col[2], 0.0f, 1.0f) * 255.0f + 0.5f);
         o[3] = 255;
      }
}

/*
 * The console of the system around its game: its shell, the glass of its
 * screen, its stripes, d-pad or stick at the left and buttons at the right,
 * without any maker's name or logo. Drawn from one line of bezels.conf (what
 * the fields are is said there), which emud hands over in
 * NUUBOS_RA_BEZEL_CONSOLE; without it nuubOS's plain bezel above is used.
 */
#define NB_COLOURS 6
static struct
{
   bool parsed, on;
   float body[3], glass[3];
   bool has_glass;
   char finish[12], left[12], right[12];
   int buttons, stripes;
   float button[NB_COLOURS][3], stripe[NB_COLOURS][3];
} nb_con;

static bool nb_hex(const char *s, float *c)
{
   unsigned v;
   if (*s != '#' || sscanf(s + 1, "%6x", &v) != 1)
      return false;
   c[0] = ((v >> 16) & 0xFF) / 255.0f;
   c[1] = ((v >> 8) & 0xFF) / 255.0f;
   c[2] = (v & 0xFF) / 255.0f;
   return true;
}

static int nb_hexes(const char *s, float c[NB_COLOURS][3])
{
   int n = 0;
   while (s && n < NB_COLOURS && nb_hex(s, c[n]))
   {
      n++;
      if ((s = strchr(s, ',')))
         s++;
   }
   return n;
}

static void nb_console_parse(void)
{
   const char *env = getenv("NUUBOS_RA_BEZEL_CONSOLE");
   char f[7][64];

   nb_con.parsed = true;
   memset(f, 0, sizeof(f));
   if (!env || sscanf(env, "%63[^|]|%63[^|]|%63[^|]|%63[^|]|%63[^|]|%63[^|]|%63[^|\n]",
            f[0], f[1], f[2], f[3], f[4], f[5], f[6]) < 6 || !nb_hex(f[0], nb_con.body))
      return;
   nb_con.has_glass = nb_hex(f[1], nb_con.glass);
   snprintf(nb_con.finish, sizeof(nb_con.finish), "%.11s", f[2]);
   snprintf(nb_con.left, sizeof(nb_con.left), "%.11s", f[3]);
   snprintf(nb_con.right, sizeof(nb_con.right), "%.11s", f[4]);
   nb_con.buttons = nb_hexes(f[5], nb_con.button);
   nb_con.stripes = nb_hexes(f[6], nb_con.stripe);
   nb_con.on = true;
}

/* What everything is painted on: the screen without the picture. */
struct nb_canvas { uint8_t *out; int W, H; float ox, oy, sw, sh, u; };

static bool nb_in_picture(float px, float py, float ox, float oy, float sw, float sh);
static void nb_put(uint8_t *o, const float *rgb, float a);

/* A rounded box (a disc when hw = hh = r) turned by ROT, from colour A at its
 * top to B at its bottom; SOFT > 1 blurs its edge (shadows, glows). */
static void nb_box(const struct nb_canvas *c, float cx, float cy, float hw, float hh, float r,
      float rot, const float *a, const float *b, float alpha, float soft)
{
   float co = cosf(rot), si = sinf(rot), e = soft + 1.0f;
   float ex = fabsf(hw * co) + fabsf(hh * si) + e, ey = fabsf(hw * si) + fabsf(hh * co) + e;
   int x0 = (int)fmaxf(cx - ex, 0.0f), x1 = (int)fminf(cx + ex + 1.0f, c->W);
   int y0 = (int)fmaxf(cy - ey, 0.0f), y1 = (int)fminf(cy + ey + 1.0f, c->H), x, y;

   for (y = y0; y < y1; y++)
      for (x = x0; x < x1; x++)
      {
         float px = x + 0.5f - cx, py = y + 0.5f - cy, rgb[3], d;
         float lx = px * co + py * si, ly = -px * si + py * co;

         if (nb_in_picture(x + 0.5f, y + 0.5f, c->ox, c->oy, c->sw, c->sh))
            continue;
         d = 0.5f - nb_round_box(lx, ly, hw, hh, r) / soft;
         if (d <= 0.0f)
            continue;
         memcpy(rgb, a, sizeof(rgb));
         nb_mix(rgb, b, nb_clamp(0.5f + py / (2.0f * (ey - e)), 0.0f, 1.0f));
         nb_put(c->out + ((size_t)y * c->W + x) * 4, rgb, (d < 1.0f ? d : 1.0f) * alpha);
      }
}

static const float nb_black[3] = { 0.0f, 0.0f, 0.0f }, nb_white[3] = { 1.0f, 1.0f, 1.0f };

/* C made lighter (K > 0) or darker (K < 0). */
static void nb_tone(float *out, const float *c, float k)
{
   memcpy(out, c, sizeof(float) * 3);
   nb_mix(out, k > 0.0f ? nb_white : nb_black, fabsf(k));
}

static float nb_light(const float *c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

/* A button of radius R standing out of the shell (hw > r: a pill). */
static void nb_button(const struct nb_canvas *c, float x, float y, float hw, float r, float rot, const float *col)
{
   float hi[3], lo[3];
   nb_tone(hi, col, 0.16f); nb_tone(lo, col, -0.30f);
   nb_box(c, x, y + r * 0.22f, hw + r * 0.12f, r * 1.12f, r * 1.12f, rot, nb_black, nb_black, 0.45f, r * 0.5f + 1.0f);
   nb_box(c, x, y, hw + r * 0.10f, r * 1.10f, r * 1.10f, rot, nb_black, nb_black, 0.55f, 1.0f);
   nb_box(c, x, y, hw, r, r, rot, hi, lo, 1.0f, 1.0f);
   nb_box(c, x, y, hw - r * 0.16f, r * 0.84f, r * 0.84f, rot, lo, hi, 0.55f, 1.0f);
   nb_box(c, x - r * 0.18f, y - r * 0.40f, hw - r * 0.62f, r * 0.24f, r * 0.24f, rot, nb_white, nb_white, 0.20f, r * 0.3f + 1.0f);
}

/* A dent in the shell the buttons stand in. */
static void nb_dent(const struct nb_canvas *c, float x, float y, float hw, float hh, float r, float rot)
{
   nb_box(c, x, y + 1.2f * c->u, hw, hh, r, rot, nb_white, nb_white, 0.10f, 1.0f);
   nb_box(c, x, y, hw, hh, r, rot, nb_black, nb_black, 0.20f, 1.0f);
}

static void nb_cross(const struct nb_canvas *c, float x, float y, float s, const float *col)
{
   float a = s * 0.46f, w = s * 0.155f, r = w * 0.35f, hi[3], lo[3], k;
   int i;
   nb_tone(hi, col, 0.12f); nb_tone(lo, col, -0.25f);
   nb_dent(c, x, y, s * 0.5f, s * 0.5f, s * 0.5f, 0.0f);
   k = s * 0.035f;
   nb_box(c, x, y + k, a, w, r, 0.0f, nb_black, nb_black, 0.6f, k * 2.0f + 1.0f);
   nb_box(c, x, y + k, w, a, r, 0.0f, nb_black, nb_black, 0.6f, k * 2.0f + 1.0f);
   nb_box(c, x, y, w, a, r, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_box(c, x, y, a, w, r, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_box(c, x, y, w * 0.9f, a * 0.95f, r, 0.0f, hi, lo, 1.0f, 1.0f);
   /* the middle and a groove on each arm */
   nb_box(c, x, y, w * 0.62f, w * 0.62f, w * 0.62f, 0.0f, lo, hi, 0.8f, 1.0f);
   for (i = 0; i < 4; i++)
   {
      float dx = i == 0 ? -1.0f : i == 1 ? 1.0f : 0.0f, dy = i == 2 ? -1.0f : i == 3 ? 1.0f : 0.0f;
      float t = a * 0.72f, l = w * 0.42f, h = fmaxf(w * 0.09f, 0.5f);
      nb_box(c, x + dx * t, y + dy * t, dx != 0.0f ? h : l, dx != 0.0f ? l : h, h, 0.0f, nb_black, nb_black, 0.45f, 1.0f);
   }
}

/* A thumb stick seen from above. */
static void nb_stick(const struct nb_canvas *c, float x, float y, float s, const float *col)
{
   float hi[3], lo[3];
   nb_tone(hi, col, 0.18f); nb_tone(lo, col, -0.35f);
   nb_dent(c, x, y, s * 0.5f, s * 0.5f, s * 0.5f, 0.0f);
   nb_box(c, x, y, s * 0.44f, s * 0.44f, s * 0.44f, 0.0f, nb_black, nb_black, 0.55f, 1.0f);
   nb_box(c, x, y + s * 0.05f, s * 0.36f, s * 0.36f, s * 0.36f, 0.0f, nb_black, nb_black, 0.6f, s * 0.12f + 1.0f);
   nb_box(c, x, y, s * 0.33f, s * 0.33f, s * 0.33f, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_box(c, x, y, s * 0.25f, s * 0.25f, s * 0.25f, 0.0f, lo, hi, 1.0f, 1.0f);
   nb_box(c, x, y, s * 0.17f, s * 0.17f, s * 0.17f, 0.0f, lo, hi, 0.7f, 1.0f);
}

/* An arcade ball top on its plate. */
static void nb_ball(const struct nb_canvas *c, float x, float y, float s, const float *col)
{
   float hi[3], lo[3], g[3] = { 0.42f, 0.43f, 0.46f }, d[3] = { 0.10f, 0.10f, 0.12f };
   nb_tone(hi, col, 0.25f); nb_tone(lo, col, -0.45f);
   nb_box(c, x, y + s * 0.16f, s * 0.40f, s * 0.30f, s * 0.16f, 0.0f, nb_black, nb_black, 0.35f, s * 0.08f + 1.0f);
   nb_box(c, x, y + s * 0.14f, s * 0.24f, s * 0.24f, s * 0.24f, 0.0f, d, nb_black, 1.0f, 1.0f);
   nb_box(c, x, y + s * 0.03f, s * 0.045f, s * 0.16f, s * 0.02f, 0.0f, g, d, 1.0f, 1.0f);
   nb_box(c, x, y - s * 0.16f, s * 0.225f, s * 0.225f, s * 0.225f, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_box(c, x - s * 0.07f, y - s * 0.25f, s * 0.07f, s * 0.05f, s * 0.05f, -0.5f, nb_white, nb_white, 0.55f, s * 0.05f + 1.0f);
}

/* The joystick of the first home consoles: a square base, a black stick, one
 * button in the corner. */
static void nb_joystick(const struct nb_canvas *c, float x, float y, float s, const float *col)
{
   float hi[3] = { 0.20f, 0.20f, 0.21f }, lo[3] = { 0.07f, 0.07f, 0.08f }, g[3] = { 0.30f, 0.30f, 0.31f };
   nb_box(c, x, y + s * 0.04f, s * 0.44f, s * 0.44f, s * 0.07f, 0.0f, nb_black, nb_black, 0.5f, s * 0.08f + 1.0f);
   nb_box(c, x, y, s * 0.42f, s * 0.42f, s * 0.06f, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_button(c, x - s * 0.28f, y - s * 0.28f, s * 0.075f, s * 0.075f, 0.0f, col);
   nb_box(c, x + s * 0.05f, y + s * 0.05f, s * 0.24f, s * 0.24f, s * 0.24f, 0.0f, lo, hi, 1.0f, 1.0f);
   nb_box(c, x + s * 0.05f, y + s * 0.05f, s * 0.17f, s * 0.17f, s * 0.17f, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_box(c, x + s * 0.05f, y + s * 0.04f, s * 0.085f, s * 0.085f, s * 0.085f, 0.0f, g, lo, 1.0f, 1.0f);
}

/* A knob to turn. */
static void nb_knob(const struct nb_canvas *c, float x, float y, float s, const float *col)
{
   float hi[3], lo[3], p[3] = { 0.92f, 0.92f, 0.90f };
   int i;
   nb_tone(hi, col, 0.2f); nb_tone(lo, col, -0.4f);
   for (i = -4; i <= 4; i++)
      nb_box(c, x + s * 0.47f * sinf(i * 0.6f), y - s * 0.47f * cosf(i * 0.6f), s * 0.012f + 0.4f, s * 0.03f, 0.0f, i * 0.6f, p, p, 0.55f, 1.0f);
   nb_box(c, x, y + s * 0.04f, s * 0.40f, s * 0.40f, s * 0.40f, 0.0f, nb_black, nb_black, 0.5f, s * 0.08f + 1.0f);
   nb_box(c, x, y, s * 0.38f, s * 0.38f, s * 0.38f, 0.0f, hi, lo, 1.0f, 1.0f);
   nb_box(c, x, y, s * 0.29f, s * 0.29f, s * 0.29f, 0.0f, lo, hi, 1.0f, 1.0f);
   nb_box(c, x + s * 0.12f, y - s * 0.17f, s * 0.02f + 0.4f, s * 0.12f, s * 0.02f, 0.62f, p, p, 0.95f, 1.0f);
}

/* Slots of a loudspeaker, leaning like on the handhelds. */
static void nb_grille(const struct nb_canvas *c, float x, float y, float s)
{
   float t = fmaxf(s * 0.030f, 0.8f);
   int i;
   for (i = -3; i <= 3; i++)
   {
      float l = s * (0.40f - 0.018f * i * i);
      nb_box(c, x + i * s * 0.125f + t * 0.5f, y + t * 0.5f, t, l, t, 0.42f, nb_white, nb_white, 0.10f, 1.0f);
      nb_box(c, x + i * s * 0.125f, y, t, l, t, 0.42f, nb_black, nb_black, 0.60f, 1.0f);
   }
}

/* Rows of keys: ROWS x COLS, the function keys in the second colour. */
static void nb_keys(const struct nb_canvas *c, float x, float y, float w, float h, int cols, int rows,
      const float *col, const float *fn)
{
   float kw = w / cols, kh = h / rows;
   int i, j;
   nb_dent(c, x, y, w * 0.5f + kw * 0.12f, h * 0.5f + kh * 0.12f, kw * 0.2f, 0.0f);
   for (j = 0; j < rows; j++)
      for (i = 0; i < cols; i++)
      {
         const float *k = (cols > 4 && (i == 0 || (i == cols - 1))) ? fn : col;
         float hi[3], lo[3], kx = x - w * 0.5f + (i + 0.5f) * kw, ky = y - h * 0.5f + (j + 0.5f) * kh;
         nb_tone(hi, k, 0.10f); nb_tone(lo, k, -0.35f);
         nb_box(c, kx, ky + kh * 0.04f, kw * 0.44f, kh * 0.44f, kw * 0.12f, 0.0f, nb_black, nb_black, 0.55f, 1.5f);
         nb_box(c, kx, ky, kw * 0.42f, kh * 0.42f, kw * 0.10f, 0.0f, lo, lo, 1.0f, 1.0f);
         nb_box(c, kx, ky - kh * 0.05f, kw * 0.32f, kh * 0.31f, kw * 0.09f, 0.0f, k, hi, 1.0f, 1.0f);
      }
}

/* A disc, with the colours light makes on it. */
static void nb_disc(const struct nb_canvas *c, float x, float y, float s)
{
   float r = s * 0.46f;
   int px, py;
   nb_box(c, x, y + s * 0.03f, r, r, r, 0.0f, nb_black, nb_black, 0.5f, s * 0.08f + 1.0f);
   for (py = (int)fmaxf(y - r - 1.0f, 0.0f); py < y + r + 1.0f && py < c->H; py++)
      for (px = (int)fmaxf(x - r - 1.0f, 0.0f); px < x + r + 1.0f && px < c->W; px++)
      {
         float dx = px + 0.5f - x, dy = py + 0.5f - y, d = sqrtf(dx * dx + dy * dy), t, l, rgb[3];
         if (d > r + 0.5f || nb_in_picture(px + 0.5f, py + 0.5f, c->ox, c->oy, c->sw, c->sh))
            continue;
         t = 2.0f * atan2f(dy, dx);
         l = 0.62f + 0.18f * cosf(t + 0.9f) + 0.10f * cosf(2.0f * t + 1.0f);
         rgb[0] = l + 0.12f * cosf(t + d / r * 3.0f);
         rgb[1] = l + 0.12f * cosf(t + d / r * 3.0f + 2.1f);
         rgb[2] = l + 0.12f * cosf(t + d / r * 3.0f + 4.2f) + 0.03f;
         if (d < r * 0.34f)
            rgb[0] = rgb[1] = rgb[2] = d < r * 0.13f ? 0.08f : d < r * 0.30f ? 0.70f : 0.45f;
         nb_put(c->out + ((size_t)py * c->W + px) * 4, rgb, nb_clamp(r + 0.5f - d, 0.0f, 1.0f) * 0.92f);
      }
}

/* What stands at one end: NAME in a box S high and at most W wide. */
static float nb_part_wide(const char *name)
{
   return !strcmp(name, "keys") ? 1.95f : !strcmp(name, "arcade6") ? 1.35f : !strcmp(name, "abc") ||
      !strcmp(name, "abcxyz") || !strcmp(name, "abc64") ? 1.25f : 1.0f;
}

static void nb_part(const struct nb_canvas *c, const char *name, float x, float y, float s)
{
   static const float dark[3] = { 0.13f, 0.13f, 0.15f };
   int n = nb_con.buttons, i;
   const float *k[NB_COLOURS];

   for (i = 0; i < NB_COLOURS; i++)
      k[i] = n ? nb_con.button[i % n] : dark;
   if (!strcmp(name, "dpad"))
   {
      /* seen on a black shell too */
      float d[3];
      nb_tone(d, dark, nb_light(nb_con.body) < 0.28f ? 0.17f : 0.0f);
      nb_cross(c, x, y, s, d);
   }
   else if (!strcmp(name, "dpadgrey"))
   {
      float g[3] = { 0.42f, 0.42f, 0.45f };
      nb_cross(c, x, y, s, g);
   }
   else if (!strcmp(name, "stick"))
      nb_stick(c, x, y, s, k[n - 1 > 0 ? n - 1 : 0]);
   else if (!strcmp(name, "ball"))
      nb_ball(c, x, y, s, k[0]);
   else if (!strcmp(name, "joystick"))
      nb_joystick(c, x, y, s, k[0]);
   else if (!strcmp(name, "knob"))
      nb_knob(c, x, y, s, k[0]);
   else if (!strcmp(name, "grille"))
      nb_grille(c, x, y, s);
   else if (!strcmp(name, "disc"))
      nb_disc(c, x, y, s);
   else if (!strcmp(name, "keys"))
      nb_keys(c, x, y, s * 1.85f, s * 0.90f, 7, 4, k[0], k[1]);
   else if (!strcmp(name, "keypad"))
      nb_keys(c, x, y, s * 0.72f, s * 0.94f, 3, 4, k[0], k[1]);
   else if (!strcmp(name, "ab"))
   {
      /* two on a slope, in a dent as long as them */
      nb_dent(c, x, y, s * 0.47f, s * 0.235f, s * 0.235f, -0.42f);
      nb_button(c, x - s * 0.225f, y + s * 0.10f, s * 0.175f, s * 0.175f, 0.0f, k[0]);
      nb_button(c, x + s * 0.225f, y - s * 0.10f, s * 0.175f, s * 0.175f, 0.0f, k[1]);
   }
   else if (!strcmp(name, "ab2"))
   {
      /* two side by side, each in its light square */
      float g[3] = { 0.72f, 0.71f, 0.68f };
      for (i = 0; i < 2; i++)
      {
         float bx = x + (i ? 0.245f : -0.245f) * s;
         nb_box(c, bx, y, s * 0.215f, s * 0.215f, s * 0.03f, 0.0f, g, g, 0.95f, 1.0f);
         nb_button(c, bx, y, s * 0.155f, s * 0.155f, 0.0f, k[i]);
      }
   }
   else if (!strcmp(name, "abxy"))
   {
      float d = s * 0.29f, r = s * 0.155f;
      nb_dent(c, x, y, s * 0.5f, s * 0.5f, s * 0.5f, 0.0f);
      nb_button(c, x, y - d, r, r, 0.0f, k[0]);
      nb_button(c, x - d, y, r, r, 0.0f, k[1]);
      nb_button(c, x + d, y, r, r, 0.0f, k[2]);
      nb_button(c, x, y + d, r, r, 0.0f, k[3]);
   }
   else if (!strcmp(name, "abc") || !strcmp(name, "abcxyz"))
   {
      bool six = name[3] != 0;
      for (i = 0; i < 3; i++)
      {
         float bx = x + (i - 1) * s * 0.39f, by = y + (1 - i) * s * 0.11f;
         nb_button(c, bx, by + (six ? s * 0.17f : 0.0f), s * 0.165f, s * 0.165f, 0.0f, k[i]);
         if (six)
            nb_button(c, bx - s * 0.03f, by - s * 0.23f, s * 0.115f, s * 0.115f, 0.0f, k[3 + i]);
      }
   }
   else if (!strcmp(name, "abc64"))
   {
      /* two large and four small ones */
      float d = s * 0.135f, cx = x + s * 0.34f, cy = y - s * 0.16f;
      nb_button(c, x - s * 0.13f, y + s * 0.24f, s * 0.15f, s * 0.15f, 0.0f, k[0]);
      nb_button(c, x - s * 0.36f, y + s * 0.02f, s * 0.15f, s * 0.15f, 0.0f, k[1]);
      for (i = 0; i < 4; i++)
         nb_button(c, cx + (i == 0 ? -d : i == 1 ? d : 0.0f) * 1.3f, cy + (i == 2 ? -d : i == 3 ? d : 0.0f) * 1.3f,
               s * 0.095f, s * 0.095f, 0.0f, k[2]);
   }
   else if (!strcmp(name, "arcade4"))
      for (i = 0; i < 4; i++)
         nb_button(c, x + (i - 1.5f) * s * 0.27f, y + (i == 0 ? 0.14f : i == 3 ? 0.02f : -0.08f) * s, s * 0.115f, s * 0.115f, 0.0f, k[i]);
   else if (!strcmp(name, "arcade6"))
      for (i = 0; i < 6; i++)
         nb_button(c, x + ((i % 3) - 1) * s * 0.40f, y + (i < 3 ? -0.21f : 0.21f) * s - (i % 3 ? 0.04f * s : 0.0f),
               s * 0.155f, s * 0.155f, 0.0f, k[i]);
   else if (!strcmp(name, "pills"))
      for (i = 0; i < 2; i++)
      {
         float bx = x + (i ? 0.24f : -0.24f) * s;
         nb_dent(c, bx, y, s * 0.20f, s * 0.085f, s * 0.085f, -0.42f);
         nb_box(c, bx, y, s * 0.15f, s * 0.045f, s * 0.045f, -0.42f, dark, nb_black, 0.95f, 1.0f);
      }
}

/* The same number for the same place, 0..1. */
static float nb_noise(int x, int y)
{
   unsigned n = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
   n = (n ^ (n >> 13)) * 1274126177u;
   return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0f;
}

static float nb_noise_smooth(float x, float y)
{
   int ix = (int)floorf(x), iy = (int)floorf(y);
   float fx = x - ix, fy = y - iy;
   float a = nb_noise(ix, iy) * (1.0f - fx) + nb_noise(ix + 1, iy) * fx;
   float b = nb_noise(ix, iy + 1) * (1.0f - fx) + nb_noise(ix + 1, iy + 1) * fx;
   return a * (1.0f - fy) + b * fy;
}

/* The shell and the glass. */
static void nb_shell(const struct nb_canvas *c, float g)
{
   const bool wood = !strcmp(nb_con.finish, "wood"), ridges = !strcmp(nb_con.finish, "ridges");
   const float u = c->u, cx = c->ox + c->sw * 0.5f, cy = c->oy + c->sh * 0.5f;
   int x, y;

   for (y = 0; y < c->H; y++)
   {
      float py = y + 0.5f, v = py / c->H, row = 1.05f - 0.20f * v;
      if (ridges)
      {
         float t = fmodf(py, 7.0f * u) / u;
         row *= t < 1.2f ? 0.72f : t < 2.2f ? 1.10f : 1.0f;
      }
      for (x = 0; x < c->W; x++)
      {
         float px = x + 0.5f, col[3], shade = row, d;

         if (nb_in_picture(px, py, c->ox, c->oy, c->sw, c->sh))
            continue;
         if (wood)
         {
            float n = nb_noise_smooth(px / (90.0f * u), py / (5.0f * u));
            shade *= 0.74f + 0.34f * n + 0.10f * nb_noise_smooth(px / (30.0f * u), py / (1.3f * u))
               - 0.16f * nb_smooth(0.86f, 1.0f, fabsf(sinf((py / u + 14.0f * n) * 0.23f)));
         }
         else
            shade += 0.030f * (nb_noise(x, y) - 0.5f); /* the grain of plastic */
         col[0] = nb_con.body[0] * shade; col[1] = nb_con.body[1] * shade; col[2] = nb_con.body[2] * shade;
         d = nb_round_box(px - cx, py - cy, c->sw * 0.5f + g, c->sh * 0.5f + g, g > 0.0f ? g * 0.9f : 1.0f);
         if (nb_con.has_glass)
         {
            /* an edge of light, then the dark glass */
            nb_mix(col, nb_white, 0.22f * (1.0f - nb_smooth(0.0f, 1.6f * u, fabsf(d - 0.8f * u))));
            if (d < 1.0f)
            {
               float gl[3], in = nb_round_box(px - cx, py - cy, c->sw * 0.5f, c->sh * 0.5f, 0.0f);
               nb_tone(gl, nb_con.glass, 0.05f * (1.0f - v));
               nb_mix(gl, nb_black, 0.75f * (1.0f - nb_smooth(0.0f, 3.0f * u, in)));
               nb_mix(col, gl, nb_clamp(0.5f - d, 0.0f, 1.0f));
            }
         }
         else
         {
            /* a slope down to the picture */
            nb_mix(col, nb_black, 0.50f * (1.0f - nb_smooth(0.0f, 9.0f * u, d)));
            nb_mix(col, nb_black, 0.85f * (1.0f - nb_smooth(0.0f, 2.0f * u, d)));
         }
         nb_put(c->out + ((size_t)y * c->W + x) * 4, col, 1.0f);
      }
   }
}

/* The lines of colour, along the edge of the glass; returns their height. */
static float nb_lines(const struct nb_canvas *c, bool vertical, float at, float dir, float room)
{
   float t = 2.2f * c->u, gap = 1.0f * c->u;
   int i, n = nb_con.stripes;
   /* a quarter of the room at most */
   while (n > 1 && (t + gap) * n > room * 0.25f)
      n--;
   for (i = 0; i < n; i++)
   {
      float p = at + dir * (gap + (t + gap) * i + t * 0.5f);
      const float *k = nb_con.stripe[i];
      if (vertical)
         nb_box(c, p, c->H * 0.5f, t * 0.5f, c->H * 0.5f + 2.0f, 0.0f, 0.0f, k, k, 0.92f, 1.0f);
      else
         nb_box(c, c->W * 0.5f, p, c->W * 0.5f + 2.0f, t * 0.5f, 0.0f, 0.0f, k, k, 0.92f, 1.0f);
   }
   return n ? gap + (t + gap) * n : 0.0f;
}

/* The small keys between the hands: of a pad or a handheld only. */
static bool nb_has_pills(void)
{
   return (!strncmp(nb_con.left, "dpad", 4) || !strcmp(nb_con.left, "stick")) && strncmp(nb_con.right, "key", 3);
}

static void nb_console_render(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh)
{
   const float u = (W < H ? W : H) / 480.0f; /* a screen on its side too */
   struct nb_canvas c = { out, W, H, ox, oy, sw, sh, u };
   float l = ox > 0.0f ? ox : 0.0f, r = W - ox - sw > 0.0f ? W - ox - sw : 0.0f;
   float t = oy > 0.0f ? oy : 0.0f, b = H - oy - sh > 0.0f ? H - oy - sh : 0.0f;
   float side = l < r ? l : r, band = t > b ? t : b;
   float most = side > band ? side : band;
   float g = nb_con.has_glass ? fminf(9.0f * u, most * 0.14f) : 0.0f;

   nb_shell(&c, g);
   if (side >= 30.0f * u && side * sh >= band * sw)
   {
      /* room at the sides: the two hands of the console */
      float room = side - g, line, s, w;
      line = nb_lines(&c, true, l - g, -1.0f, room);
      nb_lines(&c, true, ox + sw + g, 1.0f, room);
      room -= line;
      w = fmaxf(nb_part_wide(nb_con.left), 1.0f);
      s = fminf(room * 0.86f / w, 120.0f * u);
      nb_part(&c, nb_con.left, room * 0.5f, oy + sh * 0.36f, s);
      if (!strcmp(nb_con.right, "keys")) /* too wide to be seen here */
         strcpy(nb_con.right, "keypad");
      w = fmaxf(nb_part_wide(nb_con.right), 1.0f);
      s = fminf(room * 0.86f / w, 120.0f * u);
      nb_part(&c, nb_con.right, W - room * 0.5f, oy + sh * 0.36f, s);
      nb_part(&c, "grille", room * 0.5f, oy + sh * 0.78f, fminf(room * 0.62f, 60.0f * u));
      if (nb_has_pills())
         nb_part(&c, "pills", W - room * 0.5f, oy + sh * 0.78f, fminf(room * 0.80f, 80.0f * u));
      else
         nb_part(&c, "grille", W - room * 0.5f, oy + sh * 0.78f, fminf(room * 0.62f, 60.0f * u));
   }
   else if (band >= 24.0f * u)
   {
      bool above = t > b;
      float y0 = above ? 0.0f : oy + sh + g, y1 = above ? oy - g : (float)H;
      float line = nb_lines(&c, false, above ? oy - g : oy + sh + g, above ? -1.0f : 1.0f, band - g);
      float m, h, s, cy, wl, wr, edge, mid0, mid1;
      if (above) y1 -= line; else y0 += line;
      h  = y1 - y0;
      cy = (y0 + y1) * 0.5f;
      m  = h > 60.0f * u ? 7.0f * u : 3.0f * u;
      s  = fminf(h - 2.0f * m, 132.0f * u);
      /* the two hands leave a third of the width free */
      s  = fminf(s, W * 0.62f / (nb_part_wide(nb_con.left) + nb_part_wide(nb_con.right)));
      wl = s * nb_part_wide(nb_con.left); wr = s * nb_part_wide(nb_con.right);
      edge = fminf(m + h * 0.10f + 6.0f * u, 34.0f * u);
      nb_part(&c, nb_con.left, edge + wl * 0.5f, cy, s);
      nb_part(&c, nb_con.right, W - edge - wr * 0.5f, cy, s);
      mid0 = edge + wl; mid1 = W - edge - wr;
      /* between the hands: the two small keys, or the loudspeaker */
      if (h > 50.0f * u && mid1 - mid0 > s * 0.5f)
         nb_part(&c, nb_has_pills() ? "pills" : "grille", (mid0 + mid1) * 0.5f, cy + h * (nb_has_pills() ? 0.14f : 0.0f),
               fminf(fminf(s * 0.7f, (mid1 - mid0) * 0.7f), nb_has_pills() ? 80.0f * u : 64.0f * u));
   }
}

/*
 * nuubOS theme bezel (patch 0019): the parts of the user's theme, read
 * from the file NUUBOS_RA_THEME_BEZEL names (written by emud for the
 * session, absolute paths, one part a line):
 *   matte solid R G B | matte gradient R G B R G B ANGLE
 *   matte texture PATH      tiled, over the colours above where transparent
 *   tint R G B              every image after it is multiplied by the colour
 *                           (white pictures in the colour of the theme's mood)
 *   frame PATH T R B L      9-slice image around the picture, borders in
 *                           image pixels drawn at 480-line scale
 *   decor SIDE MIN WHAT ALT left/right/top/bottom; WHAT when the gap is at
 *                           least MIN (480-line px), else ALT; a path,
 *                           "logo" (the dot-matrix logo) or "-"; a fifth
 *                           word "stand": on the bottom edge, not centred
 *   edge top|bottom HEIGHT PATH  a picture repeated from side to side,
 *                           hanging from the top of the room around the game
 *                           (lights) or lying on its bottom (snow)
 *   full ASPECT PATH        a whole-screen image with a hole, used on a
 *                           screen of that aspect when the hole leaves the
 *                           whole picture visible (else the parts)
 * Without a matte nuubOS's bezel stays under the frame and decorations.
 * Like the default bezel it is drawn once per screen/picture change.
 */
#define NB_DECORS 8
#define NB_FULLS 4
static struct
{
   bool parsed;
   int matte; /* 0 none, 1 solid, 2 gradient, 3 texture */
   bool tinted;
   float tint[3];
   float m0[3], m1[3], angle;
   struct texture_image texture, frame, edge[2]; /* edge: top, bottom */
   float edge_h[2];
   int slice[4]; /* top, right, bottom, left */
   int decors, fulls;
   struct
   {
      int side; /* 0 left, 1 right, 2 top, 3 bottom */
      float min;
      bool stand;
      int what[2]; /* 0 none, 1 image, 2 logo */
      struct texture_image img[2];
   } decor[NB_DECORS];
   struct
   {
      float aspect;
      struct texture_image img;
   } full[NB_FULLS];
} nb_theme;

static int nb_theme_image(struct texture_image *im, const char *path)
{
   memset(im, 0, sizeof(*im));
   if (!strcmp(path, "logo"))
      return 2;
   if (!strcmp(path, "-") || !image_texture_load(im, path) || !im->pixels)
   {
      memset(im, 0, sizeof(*im));
      return 0;
   }
   if (nb_theme.tinted)
   {
      size_t i, n = (size_t)im->width * im->height;
      for (i = 0; i < n; i++)
      {
         uint32_t p = im->pixels[i];
         im->pixels[i] = (p & 0xFF000000u)
            | (uint32_t)(((p >> 16) & 0xFF) * nb_theme.tint[0]) << 16
            | (uint32_t)(((p >> 8) & 0xFF) * nb_theme.tint[1]) << 8
            | (uint32_t)((p & 0xFF) * nb_theme.tint[2]);
      }
   }
   return 1;
}

static void nb_theme_parse(void)
{
   static const char *const sides[] = { "left", "right", "top", "bottom" };
   char line[1200], p[512], q[512], side[16];
   const char *file = getenv("NUUBOS_RA_THEME_BEZEL");
   FILE *fp;

   nb_theme.parsed = true;
   if (!file || !(fp = fopen(file, "r")))
      return;
   while (fgets(line, sizeof(line), fp))
   {
      float f[7];
      int s[4], i;

      if (sscanf(line, "matte solid %f %f %f", &f[0], &f[1], &f[2]) == 3)
      {
         nb_theme.matte = 1;
         memcpy(nb_theme.m0, f, sizeof(nb_theme.m0));
      }
      else if (sscanf(line, "matte gradient %f %f %f %f %f %f %f",
               &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6]) == 7)
      {
         nb_theme.matte = 2;
         memcpy(nb_theme.m0, f, sizeof(nb_theme.m0));
         memcpy(nb_theme.m1, f + 3, sizeof(nb_theme.m1));
         nb_theme.angle = f[6] * 3.14159265f / 180.0f;
      }
      else if (sscanf(line, "tint %f %f %f", &f[0], &f[1], &f[2]) == 3)
      {
         nb_theme.tinted = true;
         for (i = 0; i < 3; i++)
            nb_theme.tint[i] = nb_clamp(f[i], 0.0f, 1.0f);
      }
      else if (sscanf(line, "matte texture %511s", p) == 1)
      {
         if (nb_theme_image(&nb_theme.texture, p) == 1 && !nb_theme.matte)
            nb_theme.matte = 3;
      }
      else if (sscanf(line, "edge %15s %f %511s", side, &f[0], p) == 3)
      {
         i = !strcmp(side, "bottom");
         if ((i || !strcmp(side, "top")) && f[0] > 0.0f && !nb_theme.edge[i].pixels
               && nb_theme_image(&nb_theme.edge[i], p) == 1)
            nb_theme.edge_h[i] = f[0];
      }
      else if (sscanf(line, "frame %511s %d %d %d %d", p, &s[0], &s[1], &s[2], &s[3]) == 5)
      {
         if (nb_theme_image(&nb_theme.frame, p) == 1
               && s[0] >= 0 && s[1] >= 0 && s[2] >= 0 && s[3] >= 0
               && s[1] + s[3] < (int)nb_theme.frame.width
               && s[0] + s[2] < (int)nb_theme.frame.height)
            memcpy(nb_theme.slice, s, sizeof(s));
         else
         {
            image_texture_free(&nb_theme.frame);
            memset(&nb_theme.frame, 0, sizeof(nb_theme.frame));
         }
      }
      else if (sscanf(line, "decor %15s %f %511s %511s", side, &f[0], p, q) == 4
            && nb_theme.decors < NB_DECORS)
      {
         for (i = 0; i < 4 && strcmp(side, sides[i]); i++);
         if (i < 4)
         {
            int n = nb_theme.decors++;
            nb_theme.decor[n].side    = i;
            nb_theme.decor[n].min     = f[0];
            nb_theme.decor[n].stand   = sscanf(line, "%*s %*s %*s %*s %*s %15s", side) == 1 && !strcmp(side, "stand");
            nb_theme.decor[n].what[0] = nb_theme_image(&nb_theme.decor[n].img[0], p);
            nb_theme.decor[n].what[1] = nb_theme_image(&nb_theme.decor[n].img[1], q);
         }
      }
      else if (sscanf(line, "full %f %511s", &f[0], p) == 2 && nb_theme.fulls < NB_FULLS)
      {
         if (nb_theme_image(&nb_theme.full[nb_theme.fulls].img, p) == 1)
            nb_theme.full[nb_theme.fulls++].aspect = f[0];
      }
   }
   fclose(fp);
}

/* ARGB texel channels */
#define NB_A(p) (((p) >> 24) / 255.0f)
#define NB_R(p) ((((p) >> 16) & 0xFF) / 255.0f)
#define NB_G(p) ((((p) >> 8) & 0xFF) / 255.0f)
#define NB_B(p) (((p) & 0xFF) / 255.0f)

/* The image over the footprint [x0, x1) x [y0, y1) in image pixels: the
 * average of its texels when the footprint is larger than one (a smaller
 * drawing), bilinear otherwise. rgb not premultiplied; returns the alpha. */
static float nb_sample(const struct texture_image *im, float x0, float y0,
      float x1, float y1, float *rgb)
{
   float a = 0.0f, c[3] = { 0.0f, 0.0f, 0.0f }, n = 0.0f;
   int iw = (int)im->width, ih = (int)im->height, x, y;

   if (x1 - x0 > 1.5f || y1 - y0 > 1.5f)
   {
      int ax = (int)floorf(x0), bx = (int)ceilf(x1), ay = (int)floorf(y0), by = (int)ceilf(y1);
      int step = (bx - ax) > 8 || (by - ay) > 8 ? 2 : 1;
      for (y = ay; y < by; y += step)
         for (x = ax; x < bx; x += step)
         {
            uint32_t p;
            float pa;
            if (x < 0 || y < 0 || x >= iw || y >= ih)
               continue;
            p  = im->pixels[y * iw + x];
            pa = NB_A(p);
            a += pa;
            c[0] += NB_R(p) * pa; c[1] += NB_G(p) * pa; c[2] += NB_B(p) * pa;
            n += 1.0f;
         }
   }
   else
   {
      float sx = (x0 + x1) * 0.5f - 0.5f, sy = (y0 + y1) * 0.5f - 0.5f, fx, fy;
      int xa, ya, xb, yb, k;
      sx = nb_clamp(sx, 0.0f, iw - 1.0f);
      sy = nb_clamp(sy, 0.0f, ih - 1.0f);
      xa = (int)sx; ya = (int)sy;
      xb = xa + 1 < iw ? xa + 1 : xa; yb = ya + 1 < ih ? ya + 1 : ya;
      fx = sx - xa; fy = sy - ya;
      for (k = 0; k < 4; k++)
      {
         uint32_t p = im->pixels[(k < 2 ? ya : yb) * iw + (k & 1 ? xb : xa)];
         float w    = (k & 1 ? fx : 1.0f - fx) * (k < 2 ? 1.0f - fy : fy);
         float pa   = NB_A(p) * w;
         a += pa;
         c[0] += NB_R(p) * pa; c[1] += NB_G(p) * pa; c[2] += NB_B(p) * pa;
      }
      n = 1.0f;
   }
   if (n <= 0.0f || a <= 0.0f)
      return 0.0f;
   rgb[0] = c[0] / a; rgb[1] = c[1] / a; rgb[2] = c[2] / a;
   return a / n;
}

static void nb_put(uint8_t *o, const float *rgb, float a)
{
   int i;
   for (i = 0; i < 3; i++)
   {
      float v = o[i] / 255.0f;
      v += (nb_clamp(rgb[i], 0.0f, 1.0f) - v) * a;
      o[i] = (uint8_t)(v * 255.0f + 0.5f);
   }
   o[3] = 255;
}

static bool nb_in_picture(float px, float py, float ox, float oy, float sw, float sh)
{
   return px >= ox && py >= oy && px < ox + sw && py < oy + sh;
}

/* The repeated image at a point of it, bilinear; returns the alpha. */
static float nb_sample_tiled(const struct texture_image *t, float x, float y, float *rgb)
{
   int w = (int)t->width, h = (int)t->height, k;
   float a = 0.0f, c[3] = { 0.0f, 0.0f, 0.0f }, fx, fy;
   int ix = (int)floorf(x - 0.5f), iy = (int)floorf(y - 0.5f);
   fx = x - 0.5f - ix; fy = y - 0.5f - iy;
   for (k = 0; k < 4; k++)
   {
      uint32_t p = t->pixels[(((iy + (k >> 1)) % h + h) % h) * w + ((ix + (k & 1)) % w + w) % w];
      float pa = NB_A(p) * (k & 1 ? fx : 1.0f - fx) * (k < 2 ? 1.0f - fy : fy);
      a += pa;
      c[0] += NB_R(p) * pa; c[1] += NB_G(p) * pa; c[2] += NB_B(p) * pa;
   }
   if (a <= 0.0f)
      return 0.0f;
   rgb[0] = c[0] / a; rgb[1] = c[1] / a; rgb[2] = c[2] / a;
   return a;
}

static void nb_matte(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh, float u)
{
   const struct texture_image *t = &nb_theme.texture;
   float dx = sinf(nb_theme.angle), dy = -cosf(nb_theme.angle);
   float ext = fabsf(W * dx) + fabsf(H * dy);
   int x, y;

   for (y = 0; y < H; y++)
      for (x = 0; x < W; x++)
      {
         float px = x + 0.5f, py = y + 0.5f, col[3];
         uint8_t *o = out + ((size_t)y * W + x) * 4;

         if (nb_in_picture(px, py, ox, oy, sw, sh))
            continue;
         if (nb_theme.matte == 3)
            memset(col, 0, sizeof(col));
         else
         {
            float k = nb_theme.matte == 2 && ext > 0.0f
               ? nb_clamp(0.5f + ((px - W * 0.5f) * dx + (py - H * 0.5f) * dy) / ext, 0.0f, 1.0f) : 0.0f;
            memcpy(col, nb_theme.m0, sizeof(col));
            nb_mix(col, nb_theme.m1, k);
         }
         if (t->pixels) /* tiled at 480-line scale */
         {
            float rgb[3], a = nb_sample_tiled(t, px / u, py / u, rgb);
            if (a > 0.0f)
               nb_mix(col, rgb, a);
         }
         nb_put(o, col, 1.0f);
      }
}

/* One axis of the 9-slice: screen p to image coordinate, the picture from
 * o (size s), borders a/b image pixels shown at k, image size n. */
static float nb_slice_axis(float p, float o, float s, float a, float b, float n, float k)
{
   if (p < o)
      return a - (o - p) / k;
   if (p >= o + s)
      return n - b + (p - o - s) / k;
   return a + (p - o) / s * (n - a - b);
}

static void nb_frame(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh, float k)
{
   const struct texture_image *im = &nb_theme.frame;
   const int *s = nb_theme.slice;
   int x0 = (int)floorf(ox - s[3] * k), x1 = (int)ceilf(ox + sw + s[1] * k);
   int y0 = (int)floorf(oy - s[0] * k), y1 = (int)ceilf(oy + sh + s[2] * k);
   int x, y;

   x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0;
   x1 = x1 > W ? W : x1; y1 = y1 > H ? H : y1;
   for (y = y0; y < y1; y++)
      for (x = x0; x < x1; x++)
      {
         float px = x + 0.5f, py = y + 0.5f, rgb[3], a, ix, iy, ex, ey;
         if (nb_in_picture(px, py, ox, oy, sw, sh))
            continue;
         ix = nb_slice_axis(px, ox, sw, s[3], s[1], im->width, k);
         iy = nb_slice_axis(py, oy, sh, s[0], s[2], im->height, k);
         /* the footprint of the pixel in the image */
         ex = (px < ox || px >= ox + sw) ? 0.5f / k : 0.5f * (im->width - s[1] - s[3]) / sw;
         ey = (py < oy || py >= oy + sh) ? 0.5f / k : 0.5f * (im->height - s[0] - s[2]) / sh;
         a  = nb_sample(im, ix - ex, iy - ey, ix + ex, iy + ey, rgb);
         if (a > 0.0f)
            nb_put(out + ((size_t)y * W + x) * 4, rgb, a);
      }
}

/* An image fitted (contain) in the box, centred or standing on its bottom. */
static void nb_image_in(uint8_t *out, int W, const struct texture_image *im,
      float bx, float by, float bw, float bh, bool stand)
{
   float sc = fminf(bw / im->width, bh / im->height), dw, dh, x0, y0;
   int x, y;

   if (sc <= 0.0f)
      return;
   dw = im->width * sc; dh = im->height * sc;
   x0 = floorf(bx + (bw - dw) * 0.5f); y0 = floorf(by + (bh - dh) * (stand ? 1.0f : 0.5f));
   for (y = (int)y0; y < (int)ceilf(y0 + dh); y++)
      for (x = (int)x0; x < (int)ceilf(x0 + dw); x++)
      {
         float ix = (x - x0) / sc, iy = (y - y0) / sc, rgb[3], a;
         a = nb_sample(im, ix, iy, ix + 1.0f / sc, iy + 1.0f / sc, rgb);
         if (a > 0.0f)
            nb_put(out + ((size_t)y * W + x) * 4, rgb, a);
      }
}

/* The dot-matrix logo fitted in the box: along a top/bottom band, reading
 * upwards on a side panel (as nuubOS's own bezel). */
static void nb_logo_in(uint8_t *out, int W, bool vertical,
      float bx, float by, float bw, float bh, float u)
{
   const float lw = (float)nuubos_bezel.logo.width, lh = (float)nuubos_bezel.logo.height;
   float k, w, h, lx, ly;
   int x, y;

   if (!nuubos_bezel.logo.pixels || lw <= 0.0f)
      return;
   k = vertical ? floorf(fminf(bw / lh, bh * 0.72f / lw))
                : floorf(fminf(fminf(bh * 0.5f, 28.0f * u) / lh, bw / lw));
   if (k < 2.0f)
      return;
   w  = vertical ? lh * k : lw * k;
   h  = vertical ? lw * k : lh * k;
   lx = floorf(bx + (bw - w) * 0.5f); ly = floorf(by + (bh - h) * 0.5f);
   for (y = (int)ly; y < (int)(ly + h); y++)
      for (x = (int)lx; x < (int)(lx + w); x++)
      {
         float px = x + 0.5f, py = y + 0.5f, rgb[3], a;
         a = vertical ? nb_logo(ly + h - py, px - lx, k, rgb) : nb_logo(px - lx, py - ly, k, rgb);
         if (a > 0.0f)
            nb_put(out + ((size_t)y * W + x) * 4, rgb, a);
      }
}

/* Where a theme's edges are in the room around the game: at the sides from the
 * top of the screen to its bottom; with room only above or below, in the larger
 * band, the top one alone in the band above when both are wide. Heights are
 * those of 480 lines, a third of a band at most. */
struct nb_edges { float top, bottom, top_h, bottom_h; };
static struct nb_edges nb_edges_of(int H, float ox, float oy, float sw, float sh, int W, float u)
{
   struct nb_edges e = { 0.0f, (float)H, nb_theme.edge_h[0] * u, nb_theme.edge_h[1] * u };
   /* the bands outside the frame */
   float ft = nb_theme.frame.pixels ? nb_theme.slice[0] * u : 0.0f, fb = nb_theme.frame.pixels ? nb_theme.slice[2] * u : 0.0f;
   float side = fmaxf(ox, W - ox - sw), t = fmaxf(oy - ft, 0.0f), b = fmaxf(H - oy - sh - fb, 0.0f);

   if (side < 20.0f * u)
   {
      if (fminf(t, b) >= 26.0f * u)
      {
         e.top_h = fminf(e.top_h, t * 0.8f); e.bottom_h = fminf(e.bottom_h, b * 0.34f);
      }
      else
      {
         float gap = fmaxf(t, b);
         e.top    = t > b ? 0.0f : oy + sh + fb;
         e.bottom = t > b ? oy - ft : (float)H;
         e.top_h  = fminf(e.top_h, gap * 0.34f); e.bottom_h = fminf(e.bottom_h, gap * 0.34f);
      }
   }
   if (!nb_theme.edge[0].pixels) e.top_h = 0.0f;
   if (!nb_theme.edge[1].pixels) e.bottom_h = 0.0f;
   return e;
}

static void nb_edge(uint8_t *out, int W, int H, const struct texture_image *im, float y0, float h,
      float ox, float oy, float sw, float sh)
{
   float sc = h / im->height, wide = im->width * sc;
   int x, y;

   if (h < 3.0f)
      return;
   for (y = (int)fmaxf(floorf(y0), 0.0f); y < (int)ceilf(y0 + h) && y < H; y++)
      for (x = 0; x < W; x++)
      {
         float rgb[3], a, ix, iy = (y - y0) / sc;
         if (nb_in_picture(x + 0.5f, y + 0.5f, ox, oy, sw, sh))
            continue;
         ix = fmodf(x - W * 0.5f + wide * 64.0f, wide) / sc;
         a  = nb_sample(im, ix, iy, ix + 1.0f / sc, iy + 1.0f / sc, rgb);
         if (a > 0.0f)
            nb_put(out + ((size_t)y * W + x) * 4, rgb, a);
      }
}

/* Decorations of the sides on a screen with no room there (a GBA game on a
 * square screen: all of it is under the picture): the left one at the left end
 * of the larger band above or below, the right one beside it; the middle of
 * the band for one alone. A strip needs half the room (min) of a side: what is
 * in it is seen at full width. Themes that decorate the top or the bottom say
 * themselves what goes there. */
static void nb_decors_in_strip(uint8_t *out, int W, float y, float gap, float u, float ground)
{
   float m = (gap < 60.0f * u ? 4.0f : 8.0f) * u, h = gap - 2.0f * m, x0 = m, x1 = W - m;
   int n = 0, side, i;

   if (h < 4.0f * u)
      return;
   for (i = 0; i < nb_theme.decors; i++)
      n += nb_theme.decor[i].what[gap >= nb_theme.decor[i].min * 0.5f * u ? 0 : 1] != 0;
   for (side = 0; side < 2; side++)
      for (i = 0; i < nb_theme.decors; i++)
      {
         int pick = gap >= nb_theme.decor[i].min * 0.5f * u ? 0 : 1;
         const struct texture_image *im = &nb_theme.decor[i].img[pick];
         float w;
         if (nb_theme.decor[i].side != side || nb_theme.decor[i].what[pick] != 1)
            continue;
         w = n > 1 ? fminf(h * im->width / im->height, W * 0.36f) : x1 - x0;
         if (w > x1 - x0)
            continue;
         if (nb_theme.decor[i].stand)
            /* its feet in the bottom edge; as tall as the room */
            nb_image_in(out, W, im, side ? x1 - w : x0, y + m * 0.5f, w, gap - m * 0.5f - ground * 0.3f, true);
         else
            nb_image_in(out, W, im, side ? x1 - w : x0, y + m, w, h, false);
         if (side) x1 -= w + m;
         else      x0 += w + m;
      }
   for (i = 0; i < nb_theme.decors; i++)
      if (nb_theme.decor[i].what[gap >= nb_theme.decor[i].min * 0.5f * u ? 0 : 1] == 2)
      {
         /* a thin strip: more of its height for the word */
         float lh = h < 60.0f * u ? h * 1.4f : h;
         nb_logo_in(out, W, false, x0, y + m + (h - lh) * 0.5f, x1 - x0, lh, u);
         break;
      }
}

static void nb_decors(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh, float u,
      const struct nb_edges *e)
{
   const int *s = nb_theme.slice;
   bool fr      = nb_theme.frame.pixels != NULL;
   /* the bands outside the frame */
   float l = fmaxf(ox - (fr ? s[3] * u : 0.0f), 0.0f);
   float r = fmaxf(W - ox - sw - (fr ? s[1] * u : 0.0f), 0.0f);
   float t = fmaxf(oy - (fr ? s[0] * u : 0.0f), 0.0f);
   float b = fmaxf(H - oy - sh - (fr ? s[2] * u : 0.0f), 0.0f);
   float m = 8.0f * u;
   int i;

   for (i = 0; i < nb_theme.decors && nb_theme.decor[i].side < 2; i++);
   if (i == nb_theme.decors && fmaxf(l, r) < 2.0f * m + 4.0f * u)
   {
      nb_decors_in_strip(out, W, t > b ? 0.0f : H - b, fmaxf(t, b), u, e->bottom >= H - 1.0f || t > b ? e->bottom_h : 0.0f);
      return;
   }
   for (i = 0; i < nb_theme.decors; i++)
   {
      int side = nb_theme.decor[i].side, pick, what;
      float gap = side == 0 ? l : side == 1 ? r : side == 2 ? t : b;
      float bx, by, bw, bh;

      m = (side < 2 && gap < 44.0f * u ? 3.0f : 8.0f) * u;
      if (gap < 2.0f * m + 4.0f * u)
         continue;
      pick = gap >= nb_theme.decor[i].min * u ? 0 : 1;
      what = nb_theme.decor[i].what[pick];
      if (side < 2)
      {
         bx = (side == 0 ? 0.0f : W - r) + m; bw = gap - 2.0f * m;
         by = oy + m;                         bh = sh - 2.0f * m;
      }
      else
      {
         bx = m;                                  bw = W - 2.0f * m;
         by = (side == 2 ? 0.0f : H - b) + m;     bh = gap - 2.0f * m;
      }
      if (what == 1)
      {
         bool stand = nb_theme.decor[i].stand && side < 2;
         nb_image_in(out, W, &nb_theme.decor[i].img[pick], bx, by, bw,
               stand ? e->bottom - e->bottom_h * 0.3f - by : bh, stand);
      }
      else if (what == 2)
         nb_logo_in(out, W, side < 2, bx, by, bw, bh, u);
   }
}

/* The full image for this screen's aspect whose hole shows the whole
 * picture (its alpha there sampled on a grid), NULL if none. */
static const struct texture_image *nb_full(int W, int H, float ox, float oy, float sw, float sh)
{
   float aspect = (float)W / H;
   int i, gx, gy;

   for (i = 0; i < nb_theme.fulls; i++)
   {
      const struct texture_image *im = &nb_theme.full[i].img;
      float sx = (float)im->width / W, sy = (float)im->height / H;
      bool clear = true;
      if (fabsf(nb_theme.full[i].aspect - aspect) > aspect * 0.03f)
         continue;
      for (gy = 0; gy <= 8 && clear; gy++)
         for (gx = 0; gx <= 8 && clear; gx++)
         {
            int x = (int)((ox + 1.0f + (sw - 2.0f) * gx / 8.0f) * sx);
            int y = (int)((oy + 1.0f + (sh - 2.0f) * gy / 8.0f) * sy);
            if (x >= 0 && y >= 0 && x < (int)im->width && y < (int)im->height
                  && (im->pixels[y * im->width + x] >> 24) > 24)
               clear = false;
         }
      if (clear)
         return im;
      fprintf(stderr, "[nuubOS] theme bezel: the full image covers the picture, parts used\n");
   }
   return NULL;
}

static void nb_full_draw(uint8_t *out, int W, int H, const struct texture_image *im,
      float ox, float oy, float sw, float sh)
{
   float sx = (float)im->width / W, sy = (float)im->height / H;
   int x, y;

   for (y = 0; y < H; y++)
      for (x = 0; x < W; x++)
      {
         float rgb[3], a;
         if (nb_in_picture(x + 0.5f, y + 0.5f, ox, oy, sw, sh))
            continue;
         a = nb_sample(im, x * sx, y * sy, (x + 1) * sx, (y + 1) * sy, rgb);
         if (a > 0.0f)
            nb_put(out + ((size_t)y * W + x) * 4, rgb, a);
      }
}

/* The bezel of a W x H screen around the picture at (ox, oy) size sw x sh
 * (top-left origin), RGBA, picture pixels left untouched: nuubOS's or the
 * theme's matte, then the theme's full image or its frame and decorations. */
static void nuubos_bezel_render(uint8_t *out, int W, int H,
      float ox, float oy, float sw, float sh)
{
   float u = H / 480.0f;
   const struct texture_image *full;
   struct nb_edges e;

   if (!nb_theme.parsed)
      nb_theme_parse();
   if (!nb_con.parsed)
      nb_console_parse();
   if (nb_con.on && !nb_theme.matte && !nb_theme.frame.pixels && !nb_theme.decors
         && !nb_theme.edge[0].pixels && !nb_theme.edge[1].pixels)
      nb_console_render(out, W, H, ox, oy, sw, sh);
   else if (nb_theme.matte)
      nb_matte(out, W, H, ox, oy, sw, sh, u);
   else
      nb_default_render(out, W, H, ox, oy, sw, sh);
   if ((full = nb_full(W, H, ox, oy, sw, sh)))
   {
      nb_full_draw(out, W, H, full, ox, oy, sw, sh);
      return;
   }
   e = nb_edges_of(H, ox, oy, sw, sh, W, u);
   nb_edge(out, W, H, &nb_theme.edge[0], e.top, e.top_h, ox, oy, sw, sh);
   nb_edge(out, W, H, &nb_theme.edge[1], e.bottom - e.bottom_h, e.bottom_h, ox, oy, sw, sh);
   if (nb_theme.frame.pixels)
      nb_frame(out, W, H, ox, oy, sw, sh, u);
   nb_decors(out, W, H, ox, oy, sw, sh, u, &e);
}

/* The bezel for a W x H screen with the picture at (x, y, w, h), y from the
 * top, as a new W * H * 4 RGBA buffer (free() it); NULL when disabled or
 * out of memory. */
static uint8_t *nuubos_bezel_buffer(int W, int H, float x, float y, float w, float h)
{
   uint8_t *buf;

   if (!nuubos_bezel.parsed)
      nuubos_bezel_parse();
   if (!nuubos_bezel.enabled || !(buf = (uint8_t*)calloc((size_t)W * H, 4)))
      return NULL;
   nuubos_bezel_render(buf, W, H, x, y, w, h);
   return buf;
}

#endif
