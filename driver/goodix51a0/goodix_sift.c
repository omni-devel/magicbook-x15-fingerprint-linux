/*
 * GXFP51A0 adaptive54 + FAST/BRIEF/RANSAC wrapper
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "goodix_sift.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void
gx_secure_clear (void *ptr, gsize len)
{
  volatile guint8 *p = ptr;

  while (ptr && len-- > 0)
    *p++ = 0;
}

static void
gx_unsharp4 (guint8 *img, int w, int h)
{
  g_autofree guint8 *blurred = g_new (guint8, (gsize) w * h);

  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      {
        int sum = 0, weight = 0;

        for (int dy = -1; dy <= 1; dy++)
          {
            int yy = y + dy;
            if (yy < 0 || yy >= h)
              continue;
            for (int dx = -1; dx <= 1; dx++)
              {
                int xx = x + dx;
                int k;
                if (xx < 0 || xx >= w)
                  continue;
                k = (dx == 0 ? 2 : 1) * (dy == 0 ? 2 : 1);
                sum += k * img[yy * w + xx];
                weight += k;
              }
          }
        blurred[y * w + x] = (guint8) (sum / weight);
      }

  for (int i = 0; i < w * h; i++)
    {
      int value = 4 * (int) img[i] - 3 * (int) blurred[i];

      img[i] = (guint8) CLAMP (value, 0, 255);
    }
}

static void
gx_gauss3 (double *img, int w, int h)
{
  g_autofree double *tmp = g_new (double, (gsize) w * h);

  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      {
        double sum = 0.0, weight = 0.0;

        for (int dy = -1; dy <= 1; dy++)
          {
            int yy = y + dy;
            if (yy < 0 || yy >= h)
              continue;
            for (int dx = -1; dx <= 1; dx++)
              {
                int xx = x + dx;
                double k;
                if (xx < 0 || xx >= w)
                  continue;
                k = (dx == 0 ? 2.0 : 1.0) * (dy == 0 ? 2.0 : 1.0);
                sum += k * img[yy * w + xx];
                weight += k;
              }
          }
        tmp[y * w + x] = sum / weight;
      }

  memcpy (img, tmp, (gsize) w * h * sizeof (double));
}

GxSiftFeatures *
gx_sift_extract (const double *img, int w, int h)
{
  const gsize n = (gsize) w * (gsize) h;
  g_autofree double *work = NULL;
  g_autofree double *norm = NULL;
  g_autofree guint8 *pixels = NULL;
  GxSiftFeatures *features = NULL;
  double global_sum = 0.0, global_sq = 0.0, global_var = 0.0, eps = 0.0;

  if (!img || w <= 0 || h <= 0 || n == 0 ||
      n > G_MAXSIZE / sizeof (double))
    return NULL;

  work = g_new (double, n);
  norm = g_new (double, n);
  pixels = g_new (guint8, n);
  for (gsize i = 0; i < n; i++)
    {
      if (!isfinite (img[i]))
        return NULL;
      work[i] = img[i];
      global_sum += img[i];
      global_sq += img[i] * img[i];
    }

  global_var = (global_sq / (double) n) -
               (global_sum / (double) n) * (global_sum / (double) n);
  if (!(global_var > 1.0))
    return NULL;

  /* Light 3x3 Gaussian suppresses single-pixel ADC noise before local ridge extraction */
  gx_gauss3 (work, w, h);

  /* Local 11x11 high-pass + soft variance normalization: erases low-frequency
   * sensor shading/vignette domes and brings ~11 px fingerprint ridges to uniform
   * contrast across the entire 80x64 die. */
  eps = global_var * 0.08 + 1.0;
  for (int y = 0; y < h; y++)
    {
      int y0 = MAX (0, y - 5);
      int y1 = MIN (h - 1, y + 5);
      for (int x = 0; x < w; x++)
        {
          int x0 = MAX (0, x - 5);
          int x1 = MIN (w - 1, x + 5);
          double s = 0.0, s2 = 0.0;
          int cnt = 0;

          for (int yy = y0; yy <= y1; yy++)
            {
              const double *row = work + yy * w;
              for (int xx = x0; xx <= x1; xx++)
                {
                  double v = row[xx];
                  s += v;
                  s2 += v * v;
                  cnt++;
                }
            }
          double mean = s / (double) cnt;
          double var = (s2 / (double) cnt) - mean * mean;
          if (var < 0.0)
            var = 0.0;
          norm[y * w + x] = (work[y * w + x] - mean) / sqrt (var + eps);
        }
    }

  for (gsize i = 0; i < n; i++)
    {
      double value = (norm[i] + 2.2) * (255.0 / 4.4);

      value = CLAMP (value, 0.0, 255.0);
      pixels[i] = (guint8) lround (value);
    }

  gx_unsharp4 (pixels, w, h);
  features = sigfm_extract (pixels, w, h);

  gx_secure_clear (pixels, n);
  gx_secure_clear (norm, n * sizeof *norm);
  gx_secure_clear (work, n * sizeof *work);
  return features;
}

GxSiftFeatures *
gx_sift_rotate_extract (const GxSiftFeatures *features, double degrees)
{
  return sigfm_rotate_extract (features, degrees);
}

void
gx_sift_free (GxSiftFeatures *features)
{
  sigfm_free_info (features);
}

guint
gx_sift_keypoints (const GxSiftFeatures *features)
{
  int count = sigfm_keypoints_count ((GxSiftFeatures *) features);

  return count > 0 ? (guint) count : 0;
}

int
gx_sift_match (const GxSiftFeatures *a, const GxSiftFeatures *b)
{
  if (!a || !b)
    return 0;

  return MAX (0, sigfm_match_score ((GxSiftFeatures *) a,
                                    (GxSiftFeatures *) b));
}

int
gx_sift_match_mask (const GxSiftFeatures *probe,
                    const GxSiftFeatures *enrolled,
                    guint8 *probe_mask)
{
  if (!probe || !enrolled || !probe_mask)
    return 0;

  return MAX (0, sigfm_match_score_mask ((GxSiftFeatures *) probe,
                                         (GxSiftFeatures *) enrolled,
                                         probe_mask));
}

GxSiftFeatures *
gx_sift_copy (const GxSiftFeatures *features)
{
  return sigfm_copy_info ((GxSiftFeatures *) features);
}

GByteArray *
gx_sift_serialize (const GxSiftFeatures *features)
{
  int len = 0;
  guint8 *raw;
  GByteArray *result;

  raw = sigfm_serialize_binary ((GxSiftFeatures *) features, &len);
  if (!raw || len <= 0)
    return NULL;

  result = g_byte_array_sized_new ((guint) len);
  g_byte_array_append (result, raw, (guint) len);
  gx_secure_clear (raw, (gsize) len);
  g_free (raw);
  return result;
}



int
gx_sift_pixel_overlap_metrics (const GxSiftFeatures *probe,
                               const GxSiftFeatures *enrolled,
                               int *out_inliers,
                               int *out_overlap,
                               int *out_zncc_milli,
                               int *out_agree_permille)
{
  return sigfm_pixel_overlap_metrics ((SigfmImgInfo *) probe,
                                      (SigfmImgInfo *) enrolled,
                                      out_inliers, out_overlap,
                                      out_zncc_milli,
                                      out_agree_permille);
}

int
gx_sift_direct_zncc_match_views (const GxSiftFeatures *probe,
                                 GxSiftFeatures *const *views,
                                 int n_views,
                                 int *out_view,
                                 int *out_angle_deg,
                                 int *out_overlap,
                                 int *out_zncc_milli,
                                 int *out_agree_permille,
                                 int *out_sharpness)
{
  return sigfm_direct_zncc_match_views (probe, views, n_views,
                                        out_view, out_angle_deg,
                                        out_overlap, out_zncc_milli,
                                        out_agree_permille, out_sharpness);
}

GxSiftFeatures *
gx_sift_deserialize (const guint8 *data, gsize len)
{
  if (!data || len == 0 || len > INT_MAX)
    return NULL;

  return sigfm_deserialize_binary (data, (int) len);
}
