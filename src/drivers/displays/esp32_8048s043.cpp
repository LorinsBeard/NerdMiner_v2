#include "displayDriver.h"

#ifdef ESP32_8048S043

#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <SPI.h>
#include <Arduino_GFX_Library.h>
#include <lvgl.h>
#include <TAMC_GT911.h>

#include "monitor.h"
#include "drivers/storage/storage.h"
#include "wManager.h"
#include "ui.h"

// Specify pin for backlight
#define GFX_BL 2
#define GFX_DEFAULT_BRIGHTNESS 70

// TODO: find what this define is for
#define SCR 40

// Touchscreen relative defines
#define TOUCH_GT911_SCL 20
#define TOUCH_GT911_SDA 19
#define TOUCH_GT911_INT -1
#define TOUCH_GT911_RST 38
#define TOUCH_GT911_ROTATION ROTATION_NORMAL
#define TOUCH_MAP_X1 480
#define TOUCH_MAP_X2 0
#define TOUCH_MAP_Y1 272
#define TOUCH_MAP_Y2 0
//#define TOUCH_SWAP_XY

typedef struct {
    int x;
    int y;
} touch_point_t;

// Create an instance of the prepared class.
//LGFX tft;
/* Change to your screen resolution */
static const uint32_t screenWidth = 800;
static const uint32_t screenHeight = 480;
static lv_disp_draw_buf_t draw_buf;
static lv_disp_drv_t disp_drv;
// TODO: maybe it would be better to allocate buffers with heap_caps_malloc
static lv_color_t disp_draw_buf[screenWidth * SCR];
static lv_color_t disp_draw_buf2[screenWidth * SCR];

Arduino_ESP32RGBPanel *rgbpanel = new Arduino_ESP32RGBPanel(
    40 /* DE */, 41 /* VSYNC */, 39 /* HSYNC */, 42 /* PCLK */,
    45 /* R0 */, 48 /* R1 */, 47 /* R2 */, 21 /* R3 */, 14 /* R4 */,
    5 /* G0 */, 6 /* G1 */, 7 /* G2 */, 15 /* G3 */, 16 /* G4 */, 4 /* G5 */,
    8 /* B0 */, 3 /* B1 */, 46 /* B2 */, 9 /* B3 */, 1 /* B4 */,
    0 /* hsync_polarity */, 8 /* hsync_front_porch */, 4 /* hsync_pulse_width */, 8 /* hsync_back_porch */,
    0 /* vsync_polarity */, 8 /* vsync_front_porch */, 4 /* vsync_pulse_width */, 8 /* vsync_back_porch */,
    1 /* pclk_active_neg */, 14000000 /* prefer_speed */);

Arduino_RGB_Display *gfx = new Arduino_RGB_Display(
    screenWidth /* width */, screenHeight /* height */, rgbpanel, 0 /* rotation */, true /* auto_flush */);


// Touch specific variables
static touch_point_t last_point = (touch_point_t){0};
static uint32_t touch_disp_width = 0;
static uint32_t touch_disp_height = 0;
// TODO: Why we init with 480x272 resolution?
TAMC_GT911 ts = TAMC_GT911(TOUCH_GT911_SDA, TOUCH_GT911_SCL, TOUCH_GT911_INT, TOUCH_GT911_RST, max(TOUCH_MAP_X1, TOUCH_MAP_X2), max(TOUCH_MAP_Y1, TOUCH_MAP_Y2));

extern monitor_data mMonitor;
extern TSettings Settings;

// Touch functions prototypes
void touch_init(uint32_t displ_width, uint32_t displ_height);
bool touch_has_signal(void);
bool touch_touched(void);
touch_point_t touch_get_point(void);
bool touch_released(void);

/* Display flushing */
void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p)
{
  uint32_t w = lv_area_get_width(area);
  uint32_t h = lv_area_get_height(area);

#if (LV_COLOR_16_SWAP != 0)
  gfx->draw16bitBeRGBBitmap(area->x1, area->y1, (uint16_t *) color_p, w, h);
#else
  gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *) color_p, w, h);
#endif

  lv_disp_flush_ready(disp); /* tell lvgl that flushing is done */
}

/* Touchpad callback function for LVGL */
void lv_touch_read_cb(lv_indev_drv_t *indev_driver, lv_indev_data_t *data)
{
    if (touch_has_signal())
    {
        if (touch_touched())
        {
            data->state = LV_INDEV_STATE_PRESSED;

            /*Set the coordinates*/
            touch_point_t point = touch_get_point();
            data->point.x = point.x;
            data->point.y = point.y;
        }
        else if (touch_released())
        {
            data->state = LV_INDEV_STATE_RELEASED;
        }
    }
    else
    {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

void onBrightnessChange(lv_event_t *e)
{
  lv_obj_t *slider = lv_event_get_target(e);
  int brightness = (int)lv_slider_get_value(slider);
  // TODO: Test maximum brightness from slider
  analogWrite(GFX_BL, brightness);
}

void esp32_8048s043_Display_Init(void)
{
  Serial.println("Initializing ST7762 display");
  gfx->begin();
  gfx->fillScreen(RGB565_BLACK);
  // Set default brightness
  analogWrite(GFX_BL, GFX_DEFAULT_BRIGHTNESS);
  touch_init(gfx->width(), gfx->height());

  lv_init();

  Serial.print("Width: ");
  Serial.print(screenWidth);
  Serial.print("\tHeight: ");
  Serial.println(screenHeight);

  if (!disp_draw_buf)
  {
    Serial.println("LVGL disp_draw_buf allocate failed!");
  }
  else
  {
    Serial.print("Display buffer size: ");
    lv_disp_draw_buf_init(&draw_buf, disp_draw_buf, disp_draw_buf2, screenWidth * SCR);
    /* Initialize the display */
    lv_disp_drv_init(&disp_drv);
    /* Change the following line to your display resolution */
    disp_drv.hor_res = screenWidth;
    disp_drv.ver_res = screenHeight;
    disp_drv.flush_cb = my_disp_flush;
    disp_drv.draw_buf = &draw_buf;
    lv_disp_drv_register(&disp_drv);
    /* Initialize the input device driver */
    static lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = lv_touch_read_cb;
    lv_indev_drv_register(&indev_drv);

    ui_init();
    lv_timer_handler();
  }  
}

void esp32_8048s043_AlternateScreenState(void)
{
}

void esp32_8048s043_AlternateRotation(void)
{
}

static unsigned long ulTime = millis() - 100000;

void esp32_8048s043_NoScreen(unsigned long mElapsed)
{
  mining_data data = getMiningData(mElapsed);

  // Print hashrate to serial
  Serial.printf(">>> Completed %s share(s), %s Khashes, avg. hashrate %s KH/s\n",
                data.completedShares.c_str(), data.totalKHashes.c_str(), data.currentHashRate.c_str());

  lv_label_set_text(ui_lblhashrate, data.currentHashRate.c_str());
  lv_bar_set_value(ui_barhashrate, data.currentHashRate.toInt(), LV_ANIM_ON);
  lv_label_set_text(ui_lblvalid, data.valids.c_str());
  lv_label_set_text(ui_lbltemplates, data.templates.c_str());
  lv_label_set_text(ui_lbltotalhashrate, data.totalKHashes.c_str());
  lv_label_set_text(ui_lblbestdiff, data.bestDiff.c_str());
  lv_label_set_text(ui_lblshares32, data.completedShares.c_str());
  lv_label_set_text(ui_lblclock, data.timeMining.c_str());
  lv_label_set_text(ui_lbltemperature, data.temp.c_str());

  lv_label_set_text(ui_lblclock2, data.currentTime.c_str());

  lv_label_set_text(ui_lblIp, WiFi.localIP().toString().c_str());
  lv_label_set_text(ui_lblAddress, String(Settings.BtcWallet).c_str());

  if(millis() - ulTime > 1000 * 60) {
    ulTime = millis();
  
    coin_data cdata = getCoinData(mElapsed);

    lv_label_set_text(ui_lblPrice, cdata.btcPrice.c_str());
    lv_label_set_text(ui_lblGlobalHashrate, cdata.globalHashRate.c_str());
    lv_label_set_text(ui_lblDifficulty, cdata.netwrokDifficulty.c_str());
    lv_bar_set_value(ui_barhalving, cdata.progressPercent, LV_ANIM_ON);
    lv_label_set_text(ui_lblHeight2, cdata.blockHeight.c_str());

    pool_data pdata = getPoolData();

    lv_label_set_text(ui_lblWorkers, String(pdata.workersCount).c_str());
    lv_label_set_text(ui_lblMaxDifficulty, pdata.bestDifficulty.c_str());
    lv_label_set_text(ui_lblTotHashrate, pdata.workersHash.c_str());
  }
}

void esp32_8048s043_LoadingScreen(void)
{
  Serial.println("Initializing...");
  Serial.print("Firmware Version: ");
  Serial.println(AUTO_VERSION);
  lv_label_set_text(ui_lblssid, "HanSoloAP");
  lv_label_set_text(ui_lblpassword, "MineYourCoins");
  lv_label_set_text(ui_lblversion, AUTO_VERSION);
  lv_label_set_text(ui_lblversion2, AUTO_VERSION);

  lv_label_set_text(ui_lblPool, (String(Settings.PoolAddress)+":"+String(Settings.PoolPort)).c_str());

  _ui_screen_change(&ui_HomeScreen, LV_SCR_LOAD_ANIM_FADE_ON, 2000, 0, &ui_HomeScreen_screen_init);
}

void esp32_8048s043_SetupScreen(void)
{
  Serial.println("Setup...");
}

void esp32_8048s043_DoLedStuff(unsigned long frame)
{
  // we will use led function to update lvgl
  lv_timer_handler();
}

void esp32_8048s043_AnimateCurrentScreen(unsigned long frame)
{
}

CyclicScreenFunction esp32_8048s043_CyclicScreens[] = {esp32_8048s043_NoScreen};

DisplayDriver esp32_8048s043DisplayDriver = {
    esp32_8048s043_Display_Init,
    esp32_8048s043_AlternateScreenState,
    esp32_8048s043_AlternateRotation,
    esp32_8048s043_LoadingScreen,
    esp32_8048s043_SetupScreen,
    esp32_8048s043_CyclicScreens,
    esp32_8048s043_AnimateCurrentScreen,
    esp32_8048s043_DoLedStuff,
    SCREENS_ARRAY_SIZE(esp32_8048s043_CyclicScreens),
    0,
    0,
    0,
};


// LVGL Events
void reset_configuration_event(lv_event_t * e){
  reset_configuration();
}

// ------------ Touch functions ----------------------------

void touch_init(uint32_t displ_width, uint32_t displ_height)
{
    if (displ_width == 0 || displ_height == 0) {
        touch_disp_width = TOUCH_MAP_X1;
        touch_disp_height = TOUCH_MAP_Y1;
    } else {
        touch_disp_width = displ_width;
        touch_disp_height = displ_height;
    }

    Wire.begin(TOUCH_GT911_SDA, TOUCH_GT911_SCL);
    ts.begin();
    ts.setRotation(TOUCH_GT911_ROTATION);
}

bool touch_has_signal()
{
  return true;
}

bool touch_touched()
{
  ts.read();
  if (ts.isTouched)
  {
#if defined(TOUCH_SWAP_XY)
    last_point.x = map(ts.points[0].y, TOUCH_MAP_X1, TOUCH_MAP_X2, 0, touch_disp_width - 1);
    last_point.y = map(ts.points[0].x, TOUCH_MAP_Y1, TOUCH_MAP_Y2, 0, touch_disp_height - 1);
#else
    last_point.x = map(ts.points[0].x, TOUCH_MAP_X1, TOUCH_MAP_X2, 0, touch_disp_width - 1);
    last_point.y = map(ts.points[0].y, TOUCH_MAP_Y1, TOUCH_MAP_Y2, 0, touch_disp_height - 1);
#endif
    return true;
  }
  else
  {
    return false;
  }
}

touch_point_t touch_get_point(void)
{
    return last_point;
}

bool touch_released()
{
  return true;
}

#endif