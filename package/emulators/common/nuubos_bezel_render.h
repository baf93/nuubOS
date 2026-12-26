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
 * platform silhouette, dot-matrix logo) into a texture only when the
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
   const float lw = (float)nuubos_bezel.logo.width;
   const float lh = (float)nuubos_bezel.logo.height;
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
               /* the logo standing on the right panel, reading upwards */
               float x0 = W - right;
               float k  = floorf(fminf((right - 24.0f * u) / lh, sh * 0.72f / lw));
               if (k >= 2.0f)
               {
                  float bw = lh * k, bh = lw * k, rgb[3], a;
                  float lx = x0 + floorf((right - bw) * 0.5f), ly = floorf(cy - bh * 0.5f);
                  a = nb_logo(ly + bh - py, px - lx, k, rgb);
                  nb_mix(col, rgb, a);
               }
               else
               {
                  float filled, ring, ink2[3] = { ink[0] * 0.85f, ink[1] * 0.85f, ink[2] * 0.85f };
                  float r = fminf(right * 0.085f, 10.0f * u);
                  ring = nb_dots(px, py, x0 + right * 0.5f, cy, r, aa, &filled);
                  nb_mix(col, ink2, ring);
                  nb_mix(col, nuubos_bezel.accent, filled);
               }
            }
         }
         else if (strip && (above ? py < oy : py > oy + sh))
         {
            /* the strip: silhouette at the left end (unless a side
             * panel shows it), the logo at the right end */
            float y0 = (above ? 0.0f : oy + sh) + 6.0f * u, h = band - 12.0f * u;
            float k  = fmaxf(floorf(fminf(h * 0.5f, 28.0f * u) / lh), 2.0f);
            float bw = lw * k, bh = lh * k, rgb[3], a;
            float lx = floorf(W - right - 10.0f * u - bw), ly = floorf(y0 + (h - bh) * 0.5f);
            if (!sides)
            {
               float box = fminf(h, 64.0f * u);
               nb_mix(col, ink, 0.92f * nb_stamp(px, py, left + 10.0f * u, y0 + (h - box) * 0.5f, box));
            }
            a = nb_logo(px - lx, py - ly, k, rgb);
            nb_mix(col, rgb, a);
         }
         o[0] = (uint8_t)(nb_clamp(col[0], 0.0f, 1.0f) * 255.0f + 0.5f);
         o[1] = (uint8_t)(nb_clamp(col[1], 0.0f, 1.0f) * 255.0f + 0.5f);
         o[2] = (uint8_t)(nb_clamp(col[2], 0.0f, 1.0f) * 255.0f + 0.5f);
         o[3] = 255;
      }
}

/*
 * nuubOS theme bezel (patch 0019): the parts of the user's theme, read
 * from the file NUUBOS_RA_THEME_BEZEL names (written by emud for the
 * session, absolute paths, one part a line):
 *   matte solid R G B | matte gradient R G B R G B ANGLE | matte texture PATH
 *   frame PATH T R B L      9-slice image around the picture, borders in
 *                           image pixels drawn at 480-line scale
 *   decor SIDE MIN WHAT ALT left/right/top/bottom; WHAT when the gap is at
 *                           least MIN (480-line px), else ALT; a path,
 *                           "logo" (the dot-matrix logo) or "-"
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
   float m0[3], m1[3], angle;
   struct texture_image texture, frame;
   int slice[4]; /* top, right, bottom, left */
   int decors, fulls;
   struct
   {
      int side; /* 0 left, 1 right, 2 top, 3 bottom */
      float min;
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
      else if (sscanf(line, "matte texture %511s", p) == 1)
      {
         if (nb_theme_image(&nb_theme.texture, p) == 1)
            nb_theme.matte = 3;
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
         {
            /* tiled at 480-line scale */
            float tx = fmodf(px / u, (float)t->width), ty = fmodf(py / u, (float)t->height);
            uint32_t p = t->pixels[(unsigned)ty * t->width + (unsigned)tx];
            col[0] = NB_R(p); col[1] = NB_G(p); col[2] = NB_B(p);
         }
         else
         {
            float k = nb_theme.matte == 2 && ext > 0.0f
               ? nb_clamp(0.5f + ((px - W * 0.5f) * dx + (py - H * 0.5f) * dy) / ext, 0.0f, 1.0f) : 0.0f;
            memcpy(col, nb_theme.m0, sizeof(col));
            nb_mix(col, nb_theme.m1, k);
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

/* An image fitted (contain) and centred in the box. */
static void nb_image_in(uint8_t *out, int W, const struct texture_image *im,
      float bx, float by, float bw, float bh)
{
   float sc = fminf(bw / im->width, bh / im->height), dw, dh, x0, y0;
   int x, y;

   if (sc <= 0.0f)
      return;
   dw = im->width * sc; dh = im->height * sc;
   x0 = floorf(bx + (bw - dw) * 0.5f); y0 = floorf(by + (bh - dh) * 0.5f);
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

static void nb_decors(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh, float u)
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

   for (i = 0; i < nb_theme.decors; i++)
   {
      int side = nb_theme.decor[i].side, pick, what;
      float gap = side == 0 ? l : side == 1 ? r : side == 2 ? t : b;
      float bx, by, bw, bh;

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
         nb_image_in(out, W, &nb_theme.decor[i].img[pick], bx, by, bw, bh);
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

   if (!nb_theme.parsed)
      nb_theme_parse();
   if (nb_theme.matte)
      nb_matte(out, W, H, ox, oy, sw, sh, u);
   else
      nb_default_render(out, W, H, ox, oy, sw, sh);
   if ((full = nb_full(W, H, ox, oy, sw, sh)))
   {
      nb_full_draw(out, W, H, full, ox, oy, sw, sh);
      return;
   }
   if (nb_theme.frame.pixels)
      nb_frame(out, W, H, ox, oy, sw, sh, u);
   nb_decors(out, W, H, ox, oy, sw, sh, u);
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
