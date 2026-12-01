// LibreSprite preview shader stack
// Copyright (C) 2026
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License version 2 as
// published by the Free Software Foundation.

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "app/ui/preview_shader_stack.h"

#include "app/pref/preferences.h"
#include "doc/color.h"
#include "doc/image.h"
#include "doc/pixel_format.h"
#include "render/zoom.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>
#include <vector>

namespace app {

namespace {

int clamp_channel(int value)
{
  return std::max(0, std::min(255, value));
}

double clamp_strength(double value)
{
  return std::max(0.0, std::min(2.0, value));
}

double clamp_param(double value, double minValue, double maxValue)
{
  return std::max(minValue, std::min(maxValue, value));
}

std::string to_lower(std::string value)
{
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return char(std::tolower(ch));
  });
  return value;
}

std::vector<std::string> crt_layer_order(const std::string& value)
{
  const char* defaults[] = { "blur", "scanlines", "bloom", "rgb_cells" };
  std::vector<std::string> result;
  std::string token;

  auto add = [&result](const std::string& name) {
    std::string lower = to_lower(name);
    if (lower == "rgb" || lower == "rgbcells")
      lower = "rgb_cells";
    if ((lower == "blur" || lower == "scanlines" ||
         lower == "bloom" || lower == "rgb_cells") &&
        std::find(result.begin(), result.end(), lower) == result.end())
      result.push_back(lower);
  };

  for (char ch : value) {
    if (ch == ',') {
      add(token);
      token.clear();
    }
    else if (!std::isspace(static_cast<unsigned char>(ch)))
      token += ch;
  }
  add(token);
  for (const char* name : defaults)
    add(name);
  return result;
}

std::string join_crt_layer_order(const std::vector<std::string>& order)
{
  std::string result;
  for (const std::string& name : order) {
    if (!result.empty())
      result += ",";
    result += name;
  }
  return result;
}

void put_rgb(doc::Image* image, int x, int y, int r, int g, int b)
{
  image->putPixel(x, y, doc::rgba(
    uint8_t(clamp_channel(r)),
    uint8_t(clamp_channel(g)),
    uint8_t(clamp_channel(b)),
    255));
}

struct RgbF {
  double r;
  double g;
  double b;
};

double screen_radius(double sourceRadius, const render::Zoom& zoom)
{
  return clamp_param(sourceRadius * zoom.scale(), 0.0, 256.0);
}

void apply_preferences_to_effect(PreviewShaderStack::Effect& effect)
{
  auto& preview = Preferences::instance().preview;
  effect.enabled = preview.crtEnabled();
  effect.strength = clamp_strength(preview.crtStrength());
  effect.horizontalBlurEnabled = preview.crtHorizontalBlurEnabled();
  effect.horizontalBlurRadius = clamp_param(preview.crtHorizontalBlurRadius(), 0.0, 256.0);
  effect.scanlineEnabled = preview.crtScanlineEnabled();
  effect.scanlineStrength = clamp_param(preview.crtScanlineStrength(), 0.0, 1.0);
  effect.scanlinePower = clamp_param(preview.crtScanlinePower(), 0.1, 8.0);
  effect.scanlineBrightnessCompensation = clamp_param(preview.crtScanlineBrightnessCompensation(), 0.0, 1.0);
  effect.bloomEnabled = preview.crtBloomEnabled();
  effect.bloomStrength = clamp_param(preview.crtBloomStrength(), 0.0, 1.5);
  effect.bloomRadius = clamp_param(preview.crtBloomRadius(), 0.0, 32.0);
  effect.bloomThreshold = clamp_param(preview.crtBloomThreshold(), 0.0, 255.0);
  effect.rgbCellsEnabled = preview.crtRgbCellsEnabled();
  effect.rgbCellsFadeStartZoom = clamp_param(preview.crtRgbCellsFadeStartZoom(), 1.0, 64.0);
  effect.rgbCellsFadePerZoom = clamp_param(preview.crtRgbCellsFadePerZoom(), 0.0, 10.0);
  effect.rgbCellsMinStrength = clamp_param(preview.crtRgbCellsMinStrength(), 0.0, 1.0);
  effect.rgbCellsBrightnessCompensation = clamp_param(preview.crtRgbCellsBrightnessCompensation(), 0.0, 1.0);
  effect.rgbCellsDotSize = clamp_param(preview.crtRgbCellsDotSize(), 0.25, 8.0);
  effect.layerOrder = join_crt_layer_order(crt_layer_order(preview.crtLayerOrder()));
}

void save_effect_to_preferences(const PreviewShaderStack::Effect& effect)
{
  auto& preview = Preferences::instance().preview;
  preview.crtEnabled(effect.enabled);
  preview.crtStrength(clamp_strength(effect.strength));
  preview.crtHorizontalBlurEnabled(effect.horizontalBlurEnabled);
  preview.crtHorizontalBlurRadius(clamp_param(effect.horizontalBlurRadius, 0.0, 256.0));
  preview.crtScanlineEnabled(effect.scanlineEnabled);
  preview.crtScanlineStrength(clamp_param(effect.scanlineStrength, 0.0, 1.0));
  preview.crtScanlinePower(clamp_param(effect.scanlinePower, 0.1, 8.0));
  preview.crtScanlineBrightnessCompensation(clamp_param(effect.scanlineBrightnessCompensation, 0.0, 1.0));
  preview.crtBloomEnabled(effect.bloomEnabled);
  preview.crtBloomStrength(clamp_param(effect.bloomStrength, 0.0, 1.5));
  preview.crtBloomRadius(clamp_param(effect.bloomRadius, 0.0, 32.0));
  preview.crtBloomThreshold(clamp_param(effect.bloomThreshold, 0.0, 255.0));
  preview.crtRgbCellsEnabled(effect.rgbCellsEnabled);
  preview.crtRgbCellsFadeStartZoom(clamp_param(effect.rgbCellsFadeStartZoom, 1.0, 64.0));
  preview.crtRgbCellsFadePerZoom(clamp_param(effect.rgbCellsFadePerZoom, 0.0, 10.0));
  preview.crtRgbCellsMinStrength(clamp_param(effect.rgbCellsMinStrength, 0.0, 1.0));
  preview.crtRgbCellsBrightnessCompensation(clamp_param(effect.rgbCellsBrightnessCompensation, 0.0, 1.0));
  preview.crtRgbCellsDotSize(clamp_param(effect.rgbCellsDotSize, 0.25, 8.0));
  preview.crtLayerOrder(effect.layerOrder);
}

void apply_horizontal_blur(doc::Image* image, double radius)
{
  radius = clamp_param(radius, 0.0, 256.0);
  if (radius <= 0.0)
    return;

  const int w = image->width();
  const int h = image->height();
  std::unique_ptr<doc::Image> src(doc::Image::createCopy(image));
  std::vector<double> prefixWeight(w+1);
  std::vector<double> prefixWR(w+1);
  std::vector<double> prefixWG(w+1);
  std::vector<double> prefixWB(w+1);
  constexpr double kBrightBias = 0.20;

  for (int y=0; y<h; ++y) {
    prefixWeight[0] = 0.0;
    prefixWR[0] = 0.0;
    prefixWG[0] = 0.0;
    prefixWB[0] = 0.0;
    for (int x=0; x<w; ++x) {
      uint32_t c = src->getPixel(x, y);
      double luma = double(doc::rgb_luma(
        doc::rgba_getr(c), doc::rgba_getg(c), doc::rgba_getb(c))) / 255.0;
      double weight = 1.0 + kBrightBias * luma;
      prefixWeight[x+1] = prefixWeight[x] + weight;
      prefixWR[x+1] = prefixWR[x] + doc::rgba_getr(c) * weight;
      prefixWG[x+1] = prefixWG[x] + doc::rgba_getg(c) * weight;
      prefixWB[x+1] = prefixWB[x] + doc::rgba_getb(c) * weight;
    }

    for (int x=0; x<w; ++x) {
      // Interpolate continuously between neighboring integer box kernels.
      // The old implementation rounded the radius up to an integer, so many
      // slider positions produced exactly the same image.
      int lowerRadius;
      int upperRadius;
      double blend;
      if (radius < 1.0) {
        lowerRadius = 0;
        upperRadius = 1;
        blend = radius;
      }
      else {
        lowerRadius = int(std::floor(radius));
        upperRadius = lowerRadius + 1;
        blend = radius - lowerRadius;
      }

      auto box_sample = [&](int boxRadius) {
        const int x0 = std::max(0, x-boxRadius);
        const int x1 = std::min(w-1, x+boxRadius);
        const double weight = prefixWeight[x1+1] - prefixWeight[x0];
        RgbF result {
          (prefixWR[x1+1] - prefixWR[x0]) / weight,
          (prefixWG[x1+1] - prefixWG[x0]) / weight,
          (prefixWB[x1+1] - prefixWB[x0]) / weight
        };
        return result;
      };

      const RgbF a = box_sample(lowerRadius);
      const RgbF b = box_sample(upperRadius);
      put_rgb(image, x,
        y,
        int(a.r + (b.r-a.r) * blend),
        int(a.g + (b.g-a.g) * blend),
        int(a.b + (b.b-a.b) * blend));
    }
  }
}

int source_pixel_height_at(const render::Zoom& zoom, int spriteY)
{
  int y0 = zoom.apply(spriteY);
  int y1 = zoom.apply(spriteY+1);
  return std::max(1, y1-y0);
}

double pixel_row_taper_amount(
  const render::Zoom& zoom, int zoomedY, double strength, double power)
{
  if (zoom.scale() < 2.0)
    return 1.0;

  int spriteY = zoom.remove(zoomedY);
  int y0 = zoom.apply(spriteY);
  int pixelHeight = source_pixel_height_at(zoom, spriteY);
  double phase = (double(zoomedY - y0) + 0.5) / double(pixelHeight);
  double edge = std::abs(phase - 0.5) * 2.0;
  double amount = clamp_param(strength, 0.0, 1.0) *
    std::pow(clamp_param(edge, 0.0, 1.0), std::max(0.1, power));
  return 1.0 - amount;
}

void apply_row_taper(
  doc::Image* image,
  const gfx::Point& zoomedSpriteOrigin,
  const render::Zoom& zoom,
  double strength,
  double power,
  double brightnessCompensation)
{
  const int w = image->width();
  const int h = image->height();
  const double compensation = clamp_param(brightnessCompensation, 0.0, 1.0);
  const double boost = 1.0 + compensation * clamp_param(strength, 0.0, 1.0);

  // Compensation belongs underneath the scanline mask.  Brighten the input
  // first, then apply the normal scanline taper so the taper itself is not
  // weakened by the compensation control.
  if (boost > 1.0) {
    for (int y=0; y<h; ++y) {
      for (int x=0; x<w; ++x) {
        uint32_t c = image->getPixel(x, y);
        put_rgb(image, x, y,
          int(doc::rgba_getr(c) * boost),
          int(doc::rgba_getg(c) * boost),
          int(doc::rgba_getb(c) * boost));
      }
    }
  }

  for (int y=0; y<h; ++y) {
    double row = pixel_row_taper_amount(
      zoom, zoomedSpriteOrigin.y + y, strength, power);
    for (int x=0; x<w; ++x) {
      uint32_t c = image->getPixel(x, y);
      put_rgb(image, x, y,
        int(doc::rgba_getr(c) * row),
        int(doc::rgba_getg(c) * row),
        int(doc::rgba_getb(c) * row));
    }
  }
}

void apply_bloom(doc::Image* image, double radius, double strength, double threshold)
{
  radius = clamp_param(radius, 0.0, 256.0);
  strength = clamp_param(strength, 0.0, 1.5);
  threshold = clamp_param(threshold, 0.0, 255.0);
  if (radius < 0.5 || strength <= 0.0)
    return;

  const int w = image->width();
  const int h = image->height();
  const int r = int(std::ceil(radius));
  std::vector<RgbF> bright(w*h);
  std::vector<RgbF> temp(w*h);
  std::vector<RgbF> blur(w*h);
  std::vector<double> prefixR(std::max(w, h)+1);
  std::vector<double> prefixG(std::max(w, h)+1);
  std::vector<double> prefixB(std::max(w, h)+1);

  for (int y=0; y<h; ++y) {
    for (int x=0; x<w; ++x) {
      uint32_t c = image->getPixel(x, y);
      int luma = doc::rgb_luma(doc::rgba_getr(c), doc::rgba_getg(c), doc::rgba_getb(c));
      double gate = threshold >= 255.0 ? 0.0:
        clamp_param((double(luma) - threshold) / (255.0 - threshold), 0.0, 1.0);
      bright[y*w+x] = {
        doc::rgba_getr(c) * gate,
        doc::rgba_getg(c) * gate,
        doc::rgba_getb(c) * gate
      };
    }
  }

  for (int y=0; y<h; ++y) {
    prefixR[0] = 0.0;
    prefixG[0] = 0.0;
    prefixB[0] = 0.0;
    for (int x=0; x<w; ++x) {
      RgbF c = bright[y*w+x];
      prefixR[x+1] = prefixR[x] + c.r;
      prefixG[x+1] = prefixG[x] + c.g;
      prefixB[x+1] = prefixB[x] + c.b;
    }
    for (int x=0; x<w; ++x) {
      int x0 = std::max(0, x-r);
      int x1 = std::min(w-1, x+r);
      double count = double(x1 - x0 + 1);
      temp[y*w+x] = {
        (prefixR[x1+1] - prefixR[x0]) / count,
        (prefixG[x1+1] - prefixG[x0]) / count,
        (prefixB[x1+1] - prefixB[x0]) / count
      };
    }
  }

  for (int x=0; x<w; ++x) {
    prefixR[0] = 0.0;
    prefixG[0] = 0.0;
    prefixB[0] = 0.0;
    for (int y=0; y<h; ++y) {
      RgbF c = temp[y*w+x];
      prefixR[y+1] = prefixR[y] + c.r;
      prefixG[y+1] = prefixG[y] + c.g;
      prefixB[y+1] = prefixB[y] + c.b;
    }

    for (int y=0; y<h; ++y) {
      int y0 = std::max(0, y-r);
      int y1 = std::min(h-1, y+r);
      double count = double(y1 - y0 + 1);
      blur[y*w+x] = {
        (prefixR[y1+1] - prefixR[y0]) / count,
        (prefixG[y1+1] - prefixG[y0]) / count,
        (prefixB[y1+1] - prefixB[y0]) / count
      };
    }
  }

  for (int y=0; y<h; ++y) {
    for (int x=0; x<w; ++x) {
      uint32_t c = image->getPixel(x, y);
      RgbF b = blur[y*w+x];
      put_rgb(image, x, y,
        int(doc::rgba_getr(c) + b.r * strength),
        int(doc::rgba_getg(c) + b.g * strength),
        int(doc::rgba_getb(c) + b.b * strength));
    }
  }
}

void apply_rgb_cells(
  doc::Image* image,
  const gfx::Point& zoomedSpriteOrigin,
  const render::Zoom& zoom,
  double strength,
  double fadeStartZoom,
  double fadePerZoom,
  double minStrength,
  double brightnessCompensation,
  double dotSize)
{
  const int w = image->width();
  const int h = image->height();
  const double scale = zoom.scale();
  strength = clamp_strength(strength);
  fadeStartZoom = clamp_param(fadeStartZoom, 1.0, 64.0);
  fadePerZoom = clamp_param(fadePerZoom, 0.0, 10.0);
  minStrength = clamp_param(minStrength, 0.0, 1.0);
  dotSize = clamp_param(dotSize, 0.25, 8.0);
  const double zoomLoss = std::max(0.0, fadeStartZoom - scale) * fadePerZoom / 100.0;
  // The minimum is a floor only while the fade is still above zero.  With a
  // minimum of 0, the cells must really disappear once the configured fade
  // has consumed all of their strength; using max(0, ...) here also avoids
  // leaving a residual darkening pass at small zoom levels.
  const double fadedStrength = std::max(0.0, 1.0 - zoomLoss);
  const double cellStrength = strength * std::max(minStrength, fadedStrength);
  if (cellStrength <= 0.0)
    return;

  const double compensation = clamp_param(brightnessCompensation, 0.0, 1.0);
  const double boost = 1.0 + compensation * cellStrength;
  if (boost > 1.0) {
    for (int y=0; y<h; ++y) {
      for (int x=0; x<w; ++x) {
        uint32_t c = image->getPixel(x, y);
        put_rgb(image, x, y,
          int(doc::rgba_getr(c) * boost),
          int(doc::rgba_getg(c) * boost),
          int(doc::rgba_getb(c) * boost));
      }
    }
  }

  std::unique_ptr<doc::Image> src(doc::Image::createCopy(image));
  // Dot spacing is expressed in source-pixel units, then magnified with the
  // preview.  This keeps the mask independent of source-pixel boundaries
  // without making it a fixed-size screen overlay.
  const double diameter = std::max(0.5, dotSize * zoom.scale());
  // Dot size controls lattice pitch.  The dots nearly fill the hexagonal
  // spacing, leaving only a narrow black aperture between neighboring dots.
  // Keep a small physical gap so adjacent colors never bleed together.
  const double radius = diameter * 0.42;
  const double rowStep = diameter * std::sqrt(3.0) * 0.5;
  const double colStep = diameter;
  const double aa = std::max(0.25, diameter * 0.055);
  // Four samples are enough now that each sample contributes to its own RGB
  // channel.  The old 8x8 path was much more expensive without materially
  // improving the averaged result.
  constexpr int coverageSamples = 4;
  const double invCoverageSamples = 1.0 / coverageSamples;
  const double invAaWidth = 1.0 / (2.0 * aa);
  const double outerRadius = radius + aa;
  const double outerRadiusSquared = outerRadius * outerRadius;

  // Staggered close-packed dots create the honeycomb shadow-mask geometry.
  // The phase is based only on preview-screen coordinates, independent of
  // the source-pixel grid.
  for (int y=0; y<h; ++y) {
    for (int x=0; x<w; ++x) {
      const double screenX = double(zoomedSpriteOrigin.x + x) + 0.5;
      const double screenY = double(zoomedSpriteOrigin.y + y) + 0.5;
      double dotLight[3] = { 0.0, 0.0, 0.0 };
      for (int sy=0; sy<coverageSamples; ++sy) {
        for (int sx=0; sx<coverageSamples; ++sx) {
          const double sampleX = screenX - 0.5 +
            (double(sx) + 0.5) * invCoverageSamples;
          const double sampleY = screenY - 0.5 +
            (double(sy) + 0.5) * invCoverageSamples;
          const int row = int(std::floor(sampleY / rowStep));
          const double rowY = row * rowStep;
          const double offset = (row & 1) ? colStep * 0.5 : 0.0;
          const int col = int(std::floor((sampleX - offset) / colStep));
          const double centerX = col * colStep + offset + colStep * 0.5;
          const double centerY = rowY + rowStep * 0.5;
          const double dx = sampleX - centerX;
          const double dy = sampleY - centerY;
          const double distanceSquared = dx*dx + dy*dy;
          if (distanceSquared >= outerRadiusSquared)
            continue;
          const double distance = std::sqrt(distanceSquared);
          const double coverage = clamp_param(
            (outerRadius - distance) * invAaWidth, 0.0, 1.0);
          if (coverage <= 0.0)
            continue;

          // Explicit two-row RGB arrangement.  Re-evaluate the channel for
          // every sub-sample so minified pixels average neighboring dots.
          const int baseChannel = ((col % 3) + 3) % 3;
          const int dotChannel = (row & 1) ? ((baseChannel + 2) % 3) : baseChannel;
          const int dotX = MID(0, int(std::round(centerX - zoomedSpriteOrigin.x - 0.5)), w-1);
          const int dotY = MID(0, int(std::round(centerY - zoomedSpriteOrigin.y - 0.5)), h-1);
          const uint32_t dotColor = src->getPixel(dotX, dotY);
          const double dotValue[3] = {
            double(doc::rgba_getr(dotColor)),
            double(doc::rgba_getg(dotColor)),
            double(doc::rgba_getb(dotColor))
          };
          dotLight[dotChannel] += dotValue[dotChannel] * coverage;
        }
      }
      const double sampleCount = double(coverageSamples * coverageSamples);
      for (double& value : dotLight)
        value /= sampleCount;

      const uint32_t original = src->getPixel(x, y);
      const double source[3] = {
        double(doc::rgba_getr(original)),
        double(doc::rgba_getg(original)),
        double(doc::rgba_getb(original))
      };
      // Preserve both endpoints: the source image at zero strength and the
      // black-aperture RGB mask at full strength.  In between, add a modest
      // screen-like lift, which makes the dots read as light rather than a
      // grey overlay while avoiding a brightness jump at either endpoint.
      double output[3];
      for (int channel=0; channel<3; ++channel) {
        const double linear = source[channel] * (1.0 - cellStrength) +
          dotLight[channel] * cellStrength;
        const double screen = 255.0 -
          (255.0 - source[channel]) * (255.0 - dotLight[channel]) / 255.0;
        output[channel] = linear +
          0.65 * cellStrength * (1.0 - cellStrength) * (screen - linear);
      }

      // The intermediate RGB mask removes two channels before the dots are
      // fully established, which can make bright source pixels turn grey.
      // Recover that lost luminance only in the fade's middle range.  The
      // multiplier is exactly 1.0 at both endpoints, so zero strength still
      // reproduces the source and full strength still produces the real
      // black-aperture mask.
      const double sourceLuma =
        0.2126 * source[0] + 0.7152 * source[1] + 0.0722 * source[2];
      const double outputLuma =
        0.2126 * output[0] + 0.7152 * output[1] + 0.0722 * output[2];
      if (cellStrength > 0.0 && cellStrength < 1.0 &&
          outputLuma > 0.0 && outputLuma < sourceLuma) {
        const double middleFade = 4.0 * cellStrength * (1.0 - cellStrength);
        const double recovery = 1.0 +
          (sourceLuma / outputLuma - 1.0) * middleFade;
        for (double& value : output)
          value = std::min(255.0, value * recovery);
      }
      put_rgb(image, x, y,
        int(output[0]), int(output[1]), int(output[2]));
    }
  }

}

void apply_crt(
  doc::Image* image,
  const gfx::Point& zoomedSpriteOrigin,
  const render::Zoom& zoom,
  const PreviewShaderStack::Effect& effect)
{
  for (const std::string& layer : crt_layer_order(effect.layerOrder)) {
    if (layer == "blur" && effect.horizontalBlurEnabled)
      apply_horizontal_blur(image, screen_radius(effect.horizontalBlurRadius, zoom));
    else if (layer == "scanlines" && effect.scanlineEnabled)
      apply_row_taper(
        image,
        zoomedSpriteOrigin,
        zoom,
        effect.scanlineStrength * clamp_strength(effect.strength),
        effect.scanlinePower,
        effect.scanlineBrightnessCompensation);
    else if (layer == "bloom" && effect.bloomEnabled)
      apply_bloom(
        image,
        screen_radius(effect.bloomRadius, zoom),
        effect.bloomStrength * clamp_strength(effect.strength),
        effect.bloomThreshold);
    else if (layer == "rgb_cells" && effect.rgbCellsEnabled)
      apply_rgb_cells(
        image,
        zoomedSpriteOrigin,
        zoom,
        clamp_strength(effect.strength),
        effect.rgbCellsFadeStartZoom,
        effect.rgbCellsFadePerZoom,
        effect.rgbCellsMinStrength,
        effect.rgbCellsBrightnessCompensation,
        effect.rgbCellsDotSize);
  }
}

} // anonymous namespace

PreviewShaderStack::PreviewShaderStack()
  : m_enabled(true)
{
}

PreviewShaderStack::Effect PreviewShaderStack::preset(EffectType type)
{
  Effect effect;
  effect.name = typeName(type);
  effect.type = type;
  effect.enabled = true;
  effect.strength = 1.0;
  effect.horizontalBlurEnabled = true;
  effect.scanlineEnabled = true;
  effect.bloomEnabled = true;
  effect.horizontalBlurRadius = 1.0;
  effect.scanlineStrength = 0.50;
  effect.scanlinePower = 5.83;
  effect.scanlineBrightnessCompensation = 0.0;
  effect.bloomStrength = 0.40;
  effect.bloomRadius = 2.6;
  effect.bloomThreshold = 27.0;
  effect.rgbCellsEnabled = true;
  effect.rgbCellsFadeStartZoom = 24.0;
  effect.rgbCellsFadePerZoom = 5.0;
  effect.rgbCellsMinStrength = 0.10;
  effect.rgbCellsBrightnessCompensation = 0.0;
  effect.rgbCellsDotSize = 1.0;
  effect.layerOrder = "blur,scanlines,bloom,rgb_cells";
  return effect;
}

const char* PreviewShaderStack::typeName(EffectType type)
{
  switch (type) {
    case EffectType::Crt: return "CRT";
    case EffectType::Scanlines: return "Scanlines";
    case EffectType::LcdMatrix: return "LCD Matrix";
    case EffectType::Vignette: return "Vignette";
    case EffectType::Grayscale: return "Grayscale";
    case EffectType::Invert: return "Invert";
  }
  return "CRT";
}

void PreviewShaderStack::addPreset(EffectType type)
{
  Effect effect = preset(type);
  if (type == EffectType::Crt)
    apply_preferences_to_effect(effect);
  m_effects.push_back(effect);
}

const PreviewShaderStack::Effect& PreviewShaderStack::crtEffect()
{
  return ensureCrtEffect();
}

PreviewShaderStack::Effect& PreviewShaderStack::ensureCrtEffect()
{
  for (Effect& effect : m_effects) {
    if (effect.type == EffectType::Crt)
      return effect;
  }

  Effect effect = preset(EffectType::Crt);
  apply_preferences_to_effect(effect);
  m_effects.push_back(effect);
  return m_effects.back();
}

void PreviewShaderStack::clear()
{
  m_effects.clear();
}

void PreviewShaderStack::remove(int index)
{
  if (index >= 0 && index < size())
    m_effects.erase(m_effects.begin()+index);
}

void PreviewShaderStack::moveUp(int index)
{
  if (index > 0 && index < size())
    std::swap(m_effects[index], m_effects[index-1]);
}

void PreviewShaderStack::moveDown(int index)
{
  if (index >= 0 && index+1 < size())
    std::swap(m_effects[index], m_effects[index+1]);
}

void PreviewShaderStack::toggle(int index)
{
  if (index >= 0 && index < size())
    m_effects[index].enabled = !m_effects[index].enabled;
}

void PreviewShaderStack::setStrength(int index, double strength)
{
  if (index >= 0 && index < size())
    m_effects[index].strength = clamp_strength(strength);
}

void PreviewShaderStack::setCrtEnabled(bool enabled)
{
  m_enabled = true;
  ensureCrtEffect().enabled = enabled;
}

void PreviewShaderStack::setCrtLayerEnabled(const std::string& layer, bool enabled)
{
  Effect& effect = ensureCrtEffect();
  std::string lower = to_lower(layer);
  if (lower == "blur")
    effect.horizontalBlurEnabled = enabled;
  else if (lower == "scanlines")
    effect.scanlineEnabled = enabled;
  else if (lower == "bloom")
    effect.bloomEnabled = enabled;
  else if (lower == "rgb_cells" || lower == "rgb")
    effect.rgbCellsEnabled = enabled;
}

void PreviewShaderStack::setCrtParameter(const std::string& key, double value)
{
  Effect& effect = ensureCrtEffect();
  std::string lower = to_lower(key);
  if (lower == "strength")
    effect.strength = clamp_strength(value);
  else if (lower == "horizontal_blur_radius")
    effect.horizontalBlurRadius = clamp_param(value, 0.0, 256.0);
  else if (lower == "scanline_strength")
    effect.scanlineStrength = clamp_param(value, 0.0, 1.0);
  else if (lower == "scanline_power")
    effect.scanlinePower = clamp_param(value, 0.1, 8.0);
  else if (lower == "scanline_brightness_compensation")
    effect.scanlineBrightnessCompensation = clamp_param(value, 0.0, 1.0);
  else if (lower == "bloom_strength")
    effect.bloomStrength = clamp_param(value, 0.0, 1.5);
  else if (lower == "bloom_radius")
    effect.bloomRadius = clamp_param(value, 0.0, 32.0);
  else if (lower == "bloom_threshold")
    effect.bloomThreshold = clamp_param(value, 0.0, 255.0);
  else if (lower == "rgb_cells_fade_start_zoom")
    effect.rgbCellsFadeStartZoom = clamp_param(value, 1.0, 64.0);
  else if (lower == "rgb_cells_fade_per_zoom")
    effect.rgbCellsFadePerZoom = clamp_param(value, 0.0, 10.0);
  else if (lower == "rgb_cells_min_strength")
    effect.rgbCellsMinStrength = clamp_param(value, 0.0, 1.0);
  else if (lower == "rgb_cells_brightness_compensation")
    effect.rgbCellsBrightnessCompensation = clamp_param(value, 0.0, 1.0);
  else if (lower == "rgb_cells_dot_size")
    effect.rgbCellsDotSize = clamp_param(value, 0.25, 8.0);
}

int PreviewShaderStack::requiredMargin(const render::Zoom& zoom) const
{
  int margin = 0;
  for (const Effect& effect : m_effects) {
    if (!effect.enabled)
      continue;

    switch (effect.type) {
      case EffectType::Crt:
        margin = std::max(
          margin,
          int(std::ceil((effect.horizontalBlurRadius + 2.0 * effect.bloomRadius) * zoom.scale())));
        break;
      default:
        break;
    }
  }
  return margin;
}

int PreviewShaderStack::dirtyPixelPadding() const
{
  return int(clamp_param(
    Preferences::instance().preview.crtRedrawPadding(), 0, 8));
}

void PreviewShaderStack::apply(
  doc::Image* image,
  const gfx::Point& zoomedSpriteOrigin,
  const render::Zoom& zoom) const
{
  if (m_effects.empty() || !image ||
      image->pixelFormat() != doc::IMAGE_RGB)
    return;

  for (const Effect& effect : m_effects) {
    if (!effect.enabled)
      continue;
    if (effect.type != EffectType::Crt)
      continue;

    apply_crt(image, zoomedSpriteOrigin, zoom, effect);
  }
}

void PreviewShaderStack::loadConfig()
{
  loadPreferences();
}

void PreviewShaderStack::loadPreferences()
{
  m_enabled = true;
  m_effects.clear();

  Effect effect = preset(EffectType::Crt);
  apply_preferences_to_effect(effect);
  m_effects.push_back(effect);
}

void PreviewShaderStack::saveConfig() const
{
  for (const Effect& effect : m_effects) {
    if (effect.type == EffectType::Crt) {
      save_effect_to_preferences(effect);
      break;
    }
  }
}

} // namespace app
