/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   opentx - https://github.com/opentx/opentx
 *   th9x - http://code.google.com/p/th9x
 *   er9x - http://code.google.com/p/er9x
 *   gruvin9x - http://code.google.com/p/gruvin9x
 *
 * License GPLv2: http://www.gnu.org/licenses/gpl-2.0.html
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "startup_shutdown.h"

#include "edgetx.h"
#include "hal/abnormal_reboot.h"
#include "inactivity_timer.h"
#include "mainwindow.h"
#include "os/sleep.h"
#include "stamp.h"
#include "theme_manager.h"
#if defined(V12_NATIVE_UI)
#include "native_ui.h"
#include "ui_components.h"
#endif

constexpr const char* strip_leading_hyphen(const char* str) {
    return (str[0] == '-') ? str + 1 : str;
}

#if defined(VERSION_TAG)
const std::string ver_str = "" VERSION_TAG;
const std::string nam_str = "" CODENAME;
#else
const std::string ver_str = "" VERSION_PREFIX VERSION;
const std::string nam_str = strip_leading_hyphen("" VERSION_SUFFIX);
const std::string git_str = "(" GIT_STR ")";
#endif

const uint8_t __bmp_splash_logo[] __FLASH = {
#include "bmp_logo_edgetx_splash.lbm"
};

#if defined(V12_NATIVE_UI)
namespace {

class PowerSurface final : public Window
{
 public:
  enum class Mode { Startup, Shutdown, Error };

  PowerSurface(Mode mode, const char* message, const char* image = nullptr)
      : Window(MainWindow::instance(), {0, 0, LCD_W, LCD_H}),
        mode(mode), message(message ? message : ""),
        imageName(image ? image : "")
  {
    setWindowFlag(OPAQUE | NO_FOCUS | NO_SCROLL);
    lv_obj_remove_style_all(lvobj);
    setRect({0, 0, LCD_W, LCD_H});
    lv_obj_add_event_cb(lvobj, [](lv_event_t* event) {
      auto* page = static_cast<PowerSurface*>(lv_event_get_user_data(event));
      page->draw(lv_event_get_draw_ctx(event));
    }, LV_EVENT_DRAW_MAIN, this);
  }

  void update(uint32_t duration, uint32_t total, const char* caption)
  {
    percent = !total || duration >= total ? 100 : uint64_t(duration) * 100 / total;
    if (caption) message = caption;
    invalidate();
  }

  void animateStartup()
  {
    if (customImage) return;
    const unsigned frame = (get_tmr10ms() - createdAt) / 4;
    if (frame == startupFrame) return;
    startupFrame = frame;
    invalidate();
  }

 private:
  void drawStartup(lv_draw_ctx_t* ctx, v12::Painter& ui, lv_color_t background)
  {
    constexpr int center = LCD_W / 2;
    constexpr int markY = 72;
    v12::DesignCanvas canvas(ctx, design, v12::theme, background);
    const auto accent = v12::Theme::readableAccent(canvas.accent, background);
    const auto dim = lv_color_mix(accent, background, LV_OPA_20);
    const auto mid = lv_color_mix(accent, background, LV_OPA_60);

    canvas.arc(center, markY, 50, 9, 171, mid, 2);
    canvas.arc(center, markY, 50, 189, 351, mid, 2);
    canvas.arc(center, markY, 38, 18, 162, mid);
    canvas.arc(center, markY, 38, 213, 327, mid);
    canvas.line(center, markY - 55, center, markY - 44, accent);
    canvas.line(center, markY + 44, center, markY + 55, accent);
    const int sweep = 270 + startupFrame % 40 * 9;
    canvas.arc(center, markY, 50, sweep, sweep + 34, accent, 3);

    lv_draw_rect_dsc_t emblem;
    lv_draw_rect_dsc_init(&emblem);
    emblem.bg_opa = LV_OPA_COVER;
    emblem.bg_color = accent;
    for (int direction : {-1, 1}) {
      for (int tick : {44, 47, 50})
        canvas.line(center + direction * tick, markY - 3, center + direction * tick, markY + 3, mid);
      const int inner = center + direction * 55;
      const int elbow = center + direction * 68;
      const int outer = center + direction * 91;
      canvas.line(inner, markY + 4, elbow, markY + 4, mid);
      canvas.line(elbow, markY + 4, elbow + direction * 5, markY - 1, mid);
      canvas.line(elbow + direction * 5, markY - 1, outer, markY - 1, mid);
      const lv_point_t arm[] = {
          {lv_coord_t(center + direction * 34), markY - 18},
          {lv_coord_t(center + direction * 17), markY - 18},
          {lv_coord_t(center - direction), markY + 11},
          {lv_coord_t(center - direction), markY + 26},
          {lv_coord_t(center + direction * 24), markY - 7}};
      lv_draw_polygon(ctx, &emblem, arm, std::size(arm));
    }

    ui.label(16, 129, LCD_W - 32, 40, "EdgeTX", canvas.ink, FONT(LXL), LV_TEXT_ALIGN_CENTER);
    ui.label(16, 172, LCD_W - 32, 18, "HelloRadio V12", accent, FONT(STD), LV_TEXT_ALIGN_CENTER);

    constexpr int trackX = 38;
    constexpr int trackWidth = LCD_W - 2 * trackX;
    constexpr int trackY = 204;
    ui.box(trackX, trackY, trackWidth, 2, dim, dim);
    constexpr int segment = 15;
    const int head = int(startupFrame % 40) * (trackWidth + 4 * segment) / 39;
    for (int i = 0; i < 4; ++i) {
      const int first = std::clamp(head - (4 - i) * segment, 0, trackWidth);
      const int last = std::clamp(head - (3 - i) * segment, 0, trackWidth);
      const auto ink = lv_color_mix(accent, background, (i + 1) * LV_OPA_COVER / 4);
      ui.box(trackX + first, trackY, last - first, 2, ink, ink);
    }
    ui.label(16, 213, LCD_W - 32, 14, "STARTING", canvas.muted, FONT(XXS), LV_TEXT_ALIGN_CENTER);
  }

  void drawShutdownRing(lv_draw_ctx_t* ctx, v12::Painter& ui, lv_color_t button)
  {
    constexpr int center = LCD_W / 2;
    constexpr int ringY = 84;
    constexpr int radius = 49;
    v12::DesignCanvas canvas(ctx, design, v12::theme);
    const auto ink = v12::theme.text();
    canvas.dot(center, ringY, radius - 5, button);
    canvas.arc(center, ringY, radius, 0, 360, v12::theme.outline(), 3);
    if (percent == 100) {
      canvas.arc(center, ringY, radius, 0, 360, v12::theme.accent(), 4);
    } else if (percent) {
      canvas.arc(center, ringY, radius, 270, 270 + percent * 360 / 100, v12::theme.accent(), 4);
    }
    canvas.arc(center, ringY, 17, 305, 235, ink, 2);
    ui.box(center - 1, ringY - 20, 2, 13, ink, ink);
    ui.label(16, 145, LCD_W - 32, 29, "Power off", ink, FONT(L), LV_TEXT_ALIGN_CENTER);
    if (!message.empty() || percent < 100) {
      ui.label(16, 180, LCD_W - 32, 34, message.empty() ? "Hold power" : message.c_str(),
               message.empty() ? v12::theme.muted() : v12::theme.warm(), FONT(XS), LV_TEXT_ALIGN_CENTER);
    }
  }

  void draw(lv_draw_ctx_t* ctx)
  {
    v12::Painter ui(ctx, design);
    const auto& theme = v12::theme;
    const bool shutdown = mode == Mode::Shutdown;
    const auto background = shutdown ? theme.panelBackdrop() : theme.background();
    std::optional<lv_color_t> shutdownPanel;
    if (shutdown) shutdownPanel = theme.panel();
    ui.box(0, 0, LCD_W, LCD_H, background, background);
    customImage = images.draw(ctx, 0, imageName.c_str(), 0, 0, LCD_W, LCD_H);
    if (mode == Mode::Startup) {
      if (!customImage) drawStartup(ctx, ui, background);
    } else if (shutdown && design == v12::Design::Fusion) {
      drawShutdownRing(ctx, ui, *shutdownPanel);
    } else {
      ui.panel(19, 76, 282, 91, mode == Mode::Error, shutdownPanel);
      const auto ink = mode == Mode::Error ? v12::theme.warm() : v12::theme.accent();
      const char* title = mode == Mode::Error ? STR_WARNING : "Power off";
      ui.label(31, 86, 257, 32, title, ink, FONT(L));
      ui.label(32, 119, 252, 41, message.c_str(), v12::theme.text(), FONT(XS));
      if (shutdown) {
        ui.progressTrack(32, 155, 249, percent);
      }
    }
  }

  Mode mode;
  std::string message;
  std::string imageName;
  bool customImage = false;
  unsigned percent = 0;
  const tmr10ms_t createdAt = get_tmr10ms();
  unsigned startupFrame = 0;
  v12::Design design = V12NativeUI::surfaceDesign();
  v12::ImageCache images;
};

}  // namespace
#endif

static Window* splashScreen = nullptr;

void drawSplash()
{
  if (!sdMounted()) sdInit();

#if defined(V12_NATIVE_UI)
  v12::theme.load();
  const auto splashImage = v12::loadSplashImage();
  splashScreen = new PowerSurface(PowerSurface::Mode::Startup, nullptr, splashImage.c_str());
  lv_obj_set_parent(splashScreen->getLvObj(), lv_layer_top());
#else
  splashScreen = new Window(MainWindow::instance(), {0, 0, LCD_W, LCD_H});
  lv_obj_set_parent(splashScreen->getLvObj(), lv_layer_top());

  etx_solid_bg(splashScreen->getLvObj(), COLOR_BLACK_INDEX);

  auto bg = new StaticImage(splashScreen, {0, 0, LCD_W, LCD_H},
                            BITMAPS_PATH "/" SPLASH_FILE);
  bg->show(bg->hasImage());

  if (!bg->hasImage()) {
    LZ4Bitmap* logo = (LZ4Bitmap*)__bmp_splash_logo;
    coord_t x = (LANDSCAPE ? LCD_W / 3 : LCD_W / 2) - logo->width / 2;
    coord_t y = (LANDSCAPE ? LCD_H / 2 : LCD_H * 2 / 5) - logo->height / 2;
    new StaticLZ4Image(splashScreen, x, y, logo);

    coord_t w = LAYOUT_SCALE(200);
    x = (LANDSCAPE ? LCD_W * 4 / 5 : LCD_W / 2) - w / 2;
    y = LCD_H - EdgeTxStyles::STD_FONT_HEIGHT * 4;
    new StaticText(splashScreen, {x, y, w, EdgeTxStyles::STD_FONT_HEIGHT}, ver_str.c_str(), COLOR_GREY_INDEX, CENTERED);
    new StaticText(splashScreen, {x, y + EdgeTxStyles::STD_FONT_HEIGHT, w, EdgeTxStyles::STD_FONT_HEIGHT},
                   nam_str.c_str(), COLOR_GREY_INDEX, CENTERED);
#if !defined(VERSION_TAG)
    new StaticText(splashScreen, {x, y + EdgeTxStyles::STD_FONT_HEIGHT * 2, w, EdgeTxStyles::STD_FONT_HEIGHT},
                   git_str.c_str(), COLOR_GREY_INDEX, CENTERED);
#endif
  }
#endif

  // Refresh to show splash screen
  MainWindow::instance()->run();
}

static tmr10ms_t splashStartTime = 0;
static bool splashRunning = false;

void startSplash()
{
  if (!UNEXPECTED_SHUTDOWN()) {
    splashStartTime = get_tmr10ms();
    splashRunning = true;
    drawSplash();
  }
}

void cancelSplash()
{
  if (splashScreen) {
    splashScreen->closeWindow();
    splashScreen = nullptr;
    splashStartTime = 0;
  }
}

void waitSplash()
{
  // Handle color splash screen
  if (splashRunning) {
    inactivityCheckInputs();
    splashStartTime += SPLASH_TIMEOUT;

#if defined(PWR_BUTTON_PRESS)
    // Wait for the power button(s) to be released,
    // otherwise pwrCheck() starts the shutdown countdown
    while (pwrPressed()) {
      WDG_RESET();
      sleep_ms(10);
    }
#if defined(PWR_BUTTON_DUAL)
    // Kill SYS and/or MDL events
    killAllEvents();
#endif
    MainWindow::instance()->run();
#endif

    MainWindow::instance()->blockUntilClose(true, [=]() {
      if (splashStartTime < get_tmr10ms())
        return true;
      auto evt = getEvent();
      if (evt || inactivityCheckInputs()) {
        if (evt) killEvents(evt);
        return true;
      }
#if defined(V12_NATIVE_UI)
      if (splashScreen) static_cast<PowerSurface*>(splashScreen)->animateStartup();
#endif
      return false;
    });

    // Reset timer so special/global functions set to !1x don't get triggered
    START_SILENCE_PERIOD();
  }

  cancelSplash();
}

static Window* shutdownWindow = nullptr;
#if !defined(V12_NATIVE_UI)
static LAYOUT_VAL_SCALED_ODD(SHUTDOWN_CIRCLE_RADIUS, 75)
static LAYOUT_VAL_SCALED_EVEN(SHUTDOWN_ICON_SIZE, 90)
static LAYOUT_VAL_SCALED_EVEN(SHUTDOWN_ICON_SIZE_INNER, 62)

static lv_obj_t* shutdownAnim[4] = {nullptr};
static BitmapBuffer* shutdownSplashImg = nullptr;

lv_obj_t* createArc(lv_obj_t* parent, uint16_t pw, uint16_t ph, 
                    uint16_t rotation, uint16_t size, uint16_t startAngle, uint16_t endAngle,
                    uint16_t thickness, LcdColorIndex color)
{
  lv_obj_t* arc = lv_arc_create(parent);
  lv_arc_set_rotation(arc, rotation);
  lv_arc_set_bg_angles(arc, 0, 360);
  lv_arc_set_range(arc, 0, 360);
  lv_arc_set_angles(arc, startAngle, endAngle);
  lv_arc_set_start_angle(arc, 0);
  lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(arc, (pw - size) / 2, (ph - size) / 2);
  lv_obj_set_size(arc, size, size);
  lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_arc_width(arc, thickness, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, thickness, LV_PART_INDICATOR);
  etx_arc_color(arc, color, LV_PART_INDICATOR);

  return arc;
}

lv_obj_t* shutdownArc(uint16_t rotation)
{
  return createArc(shutdownWindow->getLvObj(), LCD_W, LCD_H, rotation + 10, SHUTDOWN_CIRCLE_RADIUS * 2, 20, 70, PAD_LARGE * 2, COLOR_THEME_PRIMARY2_INDEX);
}

void shutdownIcon()
{
  // Center circle
  lv_obj_t* icn = lv_obj_create(shutdownWindow->getLvObj());
  lv_obj_set_size(icn, SHUTDOWN_ICON_SIZE, SHUTDOWN_ICON_SIZE);
  lv_obj_set_pos(icn, (LCD_W - SHUTDOWN_ICON_SIZE) / 2, (LCD_H - SHUTDOWN_ICON_SIZE) / 2);
  etx_obj_add_style(icn, styles->circle, LV_PART_MAIN);
  etx_solid_bg(icn, COLOR_THEME_PRIMARY2_INDEX);

  // Center arc
  createArc(icn, SHUTDOWN_ICON_SIZE, SHUTDOWN_ICON_SIZE, 300, SHUTDOWN_ICON_SIZE_INNER, 0, 300, PAD_LARGE, COLOR_THEME_PRIMARY1_INDEX);

  // Vertical line
  icn = lv_obj_create(icn);
  lv_obj_set_size(icn, PAD_LARGE, SHUTDOWN_ICON_SIZE / 2 - PAD_LARGE);
  lv_obj_set_pos(icn, (SHUTDOWN_ICON_SIZE - PAD_LARGE) / 2, PAD_LARGE);
  etx_obj_add_style(icn, styles->rounded, LV_PART_MAIN);
  etx_solid_bg(icn, COLOR_THEME_PRIMARY1_INDEX);
}
#endif

void drawSleepBitmap()
{
  cancelShutdownAnimation();

#if defined(V12_NATIVE_UI)
  auto* page = new PowerSurface(PowerSurface::Mode::Shutdown, nullptr, SHUTDOWN_SPLASH_FILE);
  page->update(1, 1, nullptr);
  shutdownWindow = page;
  shutdownWindow->onClosing([] { shutdownWindow = nullptr; });
#else
  shutdownWindow = new Window(MainWindow::instance(), {0, 0, LCD_W, LCD_H});
  shutdownWindow->setWindowFlag(OPAQUE);
  etx_solid_bg(shutdownWindow->getLvObj(), COLOR_THEME_PRIMARY1_INDEX);

  shutdownIcon();
#endif

  // Force screen refresh
  lv_refr_now(nullptr);
}

void cancelShutdownAnimation()
{
  if (shutdownWindow)
    shutdownWindow->closeWindow();
}

void drawShutdownAnimation(uint32_t duration, uint32_t totalDuration,
                           const char* message)
{
  if (totalDuration == 0) return;

#if defined(V12_NATIVE_UI)
  if (!shutdownWindow) {
    shutdownWindow = new PowerSurface(PowerSurface::Mode::Shutdown, message, SHUTDOWN_SPLASH_FILE);
    shutdownWindow->onClosing([] { shutdownWindow = nullptr; });
  }
  static_cast<PowerSurface*>(shutdownWindow)->update(duration, totalDuration, message);
#else
  if (shutdownWindow == nullptr) {
    shutdownWindow =
        new Window(MainWindow::instance(), {0, 0, LCD_W, LCD_H});
    shutdownWindow->setWindowFlag(OPAQUE);
    etx_solid_bg(shutdownWindow->getLvObj(), COLOR_THEME_PRIMARY1_INDEX);

    if (sdMounted() && !shutdownSplashImg)
      shutdownSplashImg = BitmapBuffer::loadBitmap(
          BITMAPS_PATH "/" SHUTDOWN_SPLASH_FILE, BMP_RGB565);
    if (shutdownSplashImg)
      shutdownSplashImg->addCanvas(shutdownWindow);

    shutdownIcon();

    shutdownAnim[0] = shutdownArc(270);
    shutdownAnim[1] = shutdownArc(0);
    shutdownAnim[2] = shutdownArc(90);
    shutdownAnim[3] = shutdownArc(180);

    shutdownWindow->onClosing([=]() {
      // Detach before the parent deletes the canvas
      if (shutdownSplashImg) shutdownSplashImg->removeCanvas();
      shutdownWindow = nullptr;
      for (int i = 0; i < 4; i += 1) shutdownAnim[i] = nullptr;
    });
  }

  int quarter = 4 - (duration * 5) / totalDuration;
  if (quarter < 0) quarter = 0;
  for (int i = 3; i >= quarter; i -= 1)
    lv_obj_add_flag(shutdownAnim[i], LV_OBJ_FLAG_HIDDEN);
#endif

  MainWindow::instance()->run();
}

Window* drawFatalErrorScreen(const char* message)
{
#if defined(V12_NATIVE_UI)
  return new PowerSurface(PowerSurface::Mode::Error, message);
#else
  auto w = new Window(MainWindow::instance(), {0, 0, LCD_W, LCD_H});
  w->setWindowFlag(OPAQUE);
  etx_solid_bg(w->getLvObj(), COLOR_BLACK_INDEX);

  new StaticText(w, rect_t{0, LCD_H / 2 - EdgeTxStyles::STD_FONT_HEIGHT, LCD_W, EdgeTxStyles::STD_FONT_HEIGHT * 2},
                 message, COLOR_WHITE_INDEX, FONT(XL) | CENTERED);

  return w;
#endif
}

void runFatalErrorScreen(const char* message)
{
  drawFatalErrorScreen(message);

  MainWindow::instance()->blockUntilClose(true, []() {
    return false;
  }, true);
}

/* Modified by the V12 Fusion project for release r73 (2026-12-21). */
