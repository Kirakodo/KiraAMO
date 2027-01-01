// Rundes ESP32-S3 Touch-AMOLED 1,75" (466x466): CO5300 (QSPI) + CST9217 (I2C) + AXP2101 (Akku), Anbindung an LVGL 9.
// Pins und Startbefehle wie im Beispielcode zum Waveshare ESP32-S3-Touch-AMOLED-1.75,
// Bild und Touch auf dem wottzentic-Display (Amazon B0HR99TYML) getestet.
// LovyanGFX wird nur zum Dekodieren von JPEG/PNG benutzt.
#include "kw.h"
#include <Wire.h>
#include <driver/spi_master.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

static const int GROESSE = 466;
static const int SPALTE0 = 6;  // erste sichtbare Spalte im Bildspeicher des CO5300
static const int LCD_D0 = 4, LCD_D1 = 5, LCD_D2 = 6, LCD_D3 = 7, LCD_CLK = 38, LCD_CS = 12, LCD_RST = 39;
static const int I2C_SDA = 15, I2C_SCL = 14, TP_INT = 11, TP_RST = 40;
static const uint8_t TOUCH_ADR = 0x5A, PMU_ADR = 0x34;
// Ein SPI-Transfer schafft höchstens 32 KB: 34 Zeilen x 466 x 2 = 31688 Bytes
static const int BUF_LINES = 34;

static spi_device_handle_t spi;
static lv_display_t *disp;
static lv_indev_t *indev;
static uint8_t *rotBuf = nullptr;
static uint32_t lastTouch = 0;
static bool blockUntilRelease = false;

// ---------------- Display CO5300 ----------------
static void lcdCmd(uint8_t cmd, std::initializer_list<uint8_t> daten = {}) {  // höchstens 4 Datenbytes
  spi_transaction_t t = {};
  t.cmd = 0x02;
  t.addr = (uint32_t)cmd << 8;
  t.length = daten.size() * 8;
  t.flags = SPI_TRANS_USE_TXDATA;
  int i = 0;
  for (uint8_t b : daten) t.tx_data[i++] = b;
  ESP_ERROR_CHECK_WITHOUT_ABORT(spi_device_polling_transmit(spi, &t));
}

static void lcdInit() {
  spi_bus_config_t bus = {};
  bus.data0_io_num = LCD_D0;
  bus.data1_io_num = LCD_D1;
  bus.data2_io_num = LCD_D2;
  bus.data3_io_num = LCD_D3;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.sclk_io_num = LCD_CLK;
  bus.max_transfer_sz = GROESSE * BUF_LINES * 2;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_GPIO_PINS;
  ESP_ERROR_CHECK_WITHOUT_ABORT(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
  spi_device_interface_config_t dev = {};
  dev.command_bits = 8;
  dev.address_bits = 24;
  dev.mode = 0;
  dev.clock_speed_hz = 40 * 1000 * 1000;
  dev.spics_io_num = LCD_CS;
  dev.flags = SPI_DEVICE_HALFDUPLEX;
  dev.queue_size = 1;
  ESP_ERROR_CHECK_WITHOUT_ABORT(spi_bus_add_device(SPI2_HOST, &dev, &spi));

  pinMode(LCD_RST, OUTPUT);
  digitalWrite(LCD_RST, HIGH);
  delay(10);
  digitalWrite(LCD_RST, LOW);
  delay(200);
  digitalWrite(LCD_RST, HIGH);
  delay(200);
  lcdCmd(0x11);  // aufwachen
  delay(120);
  lcdCmd(0xFE, {0x00});
  lcdCmd(0xC4, {0x80});  // QSPI
  lcdCmd(0x36, {0x00});  // RGB, nicht gedreht (Drehen macht LVGL)
  lcdCmd(0x3A, {0x55});  // 16 Bit je Pixel
  lcdCmd(0x53, {0x20});  // Helligkeit steuerbar
  lcdCmd(0x63, {0xFF});
  lcdCmd(0x51, {0x00});  // dunkel, bis das erste Bild fertig ist
  lcdCmd(0x58, {0x00});
  lcdCmd(0x20);          // nicht invertiert
}

static void lcdPixel(const lv_area_t &a, const uint8_t *px) {
  uint16_t x1 = a.x1 + SPALTE0, x2 = a.x2 + SPALTE0, y1 = a.y1, y2 = a.y2;
  lcdCmd(0x2A, {(uint8_t)(x1 >> 8), (uint8_t)x1, (uint8_t)(x2 >> 8), (uint8_t)x2});
  lcdCmd(0x2B, {(uint8_t)(y1 >> 8), (uint8_t)y1, (uint8_t)(y2 >> 8), (uint8_t)y2});
  spi_transaction_t t = {};
  t.cmd = 0x32;
  t.addr = 0x002C00;
  t.length = lv_area_get_size(&a) * 16;
  t.tx_buffer = px;
  t.flags = SPI_TRANS_MODE_QIO;
  ESP_ERROR_CHECK_WITHOUT_ABORT(spi_device_transmit(spi, &t));
}

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px) {
  lv_area_t a = *area;
  lv_display_rotation_t rot = lv_display_get_rotation(d);
  if (rot != LV_DISPLAY_ROTATION_0 && rotBuf) {
    int w = lv_area_get_width(area), h = lv_area_get_height(area);
    lv_display_rotate_area(d, &a);
    lv_draw_sw_rotate(px, rotBuf, w, h, w * 2, lv_area_get_width(&a) * 2, rot, LV_COLOR_FORMAT_RGB565);
    px = rotBuf;
  }
  lv_draw_sw_rgb565_swap(px, lv_area_get_size(&a));
  lcdPixel(a, px);
  lv_display_flush_ready(d);
}

// Der CO5300 nimmt nur Bereiche mit gerader Startspalte/-zeile und gerader Größe an
static void rounder_cb(lv_event_t *e) {
  lv_area_t *a = (lv_area_t *)lv_event_get_param(e);
  a->x1 &= ~1;
  a->y1 &= ~1;
  a->x2 |= 1;
  a->y2 |= 1;
}

// ---------------- Touch CST9217 ----------------
static volatile bool touchIrq = false;
static void IRAM_ATTR onTouch() { touchIrq = true; }

static void touchInit() {
  pinMode(TP_RST, OUTPUT);
  digitalWrite(TP_RST, LOW);
  delay(10);
  digitalWrite(TP_RST, HIGH);
  delay(50);
  pinMode(TP_INT, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(TP_INT), onTouch, FALLING);
  Wire.beginTransmission(TOUCH_ADR);
  if (Wire.endTransmission() != 0) Serial.println("Touch CST9217 antwortet nicht");
}

// Liest den ersten Finger; false = kein Finger
static bool touchLesen(int &x, int &y) {
  uint8_t b[15] = {0};
  Wire.beginTransmission(TOUCH_ADR);
  Wire.write(0xD0);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((int)TOUCH_ADR, (int)sizeof(b)) != sizeof(b)) return false;
  Wire.readBytes(b, sizeof(b));
  Wire.beginTransmission(TOUCH_ADR);  // gelesen bestätigen
  Wire.write(0xD0);
  Wire.write(0x00);
  Wire.write(0xAB);
  Wire.endTransmission();
  int n = b[5] & 0x7F;
  if (b[6] != 0xAB || n < 1 || n > 2 || (b[0] & 0x0F) != 0x06) return false;
  // Touch sitzt um 180° gedreht zum Bild
  x = constrain(GROESSE - 1 - ((b[1] << 4) | (b[3] >> 4)), 0, GROESSE - 1);
  y = constrain(GROESSE - 1 - ((b[2] << 4) | (b[3] & 0x0F)), 0, GROESSE - 1);
  return true;
}

static void touch_cb(lv_indev_t *, lv_indev_data_t *data) {
  static bool pressed = false;
  static int x = 0, y = 0;
  static uint32_t gelesen = 0;
  // Der Chip meldet sich per Interrupt; solange gedrückt ist, zur Sicherheit auch ohne nachfragen
  if (touchIrq || (pressed && millis() - gelesen > 80)) {
    touchIrq = false;
    gelesen = millis();
    pressed = touchLesen(x, y);
  }
  if (pressed) {
    lastTouch = millis();
    if (ui_saver_active()) {
      // Erste Berührung weckt nur auf, löst nichts aus
      ui_wake();
      blockUntilRelease = true;
    }
  }
  data->point.x = x;
  data->point.y = y;
  if (blockUntilRelease) {
    if (!pressed) blockUntilRelease = false;
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ---------------- Akku (AXP2101) ----------------
static int pmuReg(uint8_t reg) {
  Wire.beginTransmission(PMU_ADR);
  Wire.write(reg);
  if (Wire.endTransmission() != 0 || Wire.requestFrom((int)PMU_ADR, 1) != 1) return -1;
  return Wire.read();
}

int board_battery(bool *laedt) {
  int st = pmuReg(0x00), ch = pmuReg(0x01);
  if (laedt) *laedt = ch >= 0 && ((ch >> 5) & 3) == 1;
  if (st < 0 || !(st & 0x08)) return -1;  // kein Akku angeschlossen
  int p = pmuReg(0xA4);
  return p < 0 || p > 100 ? -1 : p;
}

// ---------------- Start ----------------
static uint32_t tick_cb() { return millis(); }

void board_init() {
  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  lcdInit();
  touchInit();

  lv_init();
  lv_tick_set_cb(tick_cb);
  disp = lv_display_create(GROESSE, GROESSE);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  size_t bufBytes = GROESSE * BUF_LINES * 2;
  void *b1 = heap_caps_malloc(bufBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  lv_display_set_buffers(disp, b1, nullptr, bufBytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flush_cb);
  lv_display_add_event_cb(disp, rounder_cb, LV_EVENT_INVALIDATE_AREA, nullptr);
  if (cfg.rotation & 3) {
    rotBuf = (uint8_t *)heap_caps_malloc(bufBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (rotBuf) lv_display_set_rotation(disp, (lv_display_rotation_t)(cfg.rotation & 3));
  }

  // Bildspeicher löschen, dann einschalten
  memset(b1, 0, bufBytes);
  for (int y = 0; y < GROESSE; y += BUF_LINES) {
    lv_area_t a = {0, y, GROESSE - 1, min(y + BUF_LINES, GROESSE) - 1};
    lcdPixel(a, (const uint8_t *)b1);
  }
  lcdCmd(0x29);

  indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touch_cb);
  lastTouch = millis();
}

void board_loop() { lv_timer_handler(); }

void board_set_brightness(uint8_t percent) {
  static int last = -1;
  int v = percent == 0 ? 0 : map(constrain(percent, 1, 100), 1, 100, 3, 255);
  if (v == last) return;
  if (v == 0) lcdCmd(0x28);  // 0 = Display ganz aus (schont das AMOLED)
  lcdCmd(0x51, {(uint8_t)v});
  if (last == 0) lcdCmd(0x29);
  last = v;
}

uint32_t board_idle_ms() { return millis() - lastTouch; }
void board_touch_block_until_release() { blockUntilRelease = true; }
int board_width() { return GROESSE; }
int board_height() { return GROESSE; }

// JPEG (z. B. Kamerabild) in RGB565-Puffer (natives Byte-Format für LVGL), eingepasst
bool board_jpg_to_rgb565(const uint8_t *jpg, size_t len, uint16_t *out, int w, int h) {
  static LGFX_Sprite *spr = nullptr;
  if (!spr) {
    spr = new LGFX_Sprite();
    spr->setPsram(true);
    spr->setColorDepth(16);
  }
  if (spr->width() != w || spr->height() != h) {
    spr->deleteSprite();
    if (!spr->createSprite(w, h)) return false;
  }
  spr->fillScreen(TFT_BLACK);
  // Bildgröße lesen und passend skalieren
  // JPEG oder PNG (an der Kennung erkannt); scale 0 = einpassen
  bool png = len > 8 && jpg[0] == 0x89 && jpg[1] == 'P' && jpg[2] == 'N' && jpg[3] == 'G';
  bool ok = png ? spr->drawPng(jpg, len, 0, 0, w, h, 0, 0, 0.0f, 0.0f, lgfx::datum_t::middle_center)
                : spr->drawJpg(jpg, len, 0, 0, w, h, 0, 0, 0.0f, 0.0f, lgfx::datum_t::middle_center);
  if (!ok) return false;
  const uint16_t *src = (const uint16_t *)spr->getBuffer();
  for (int i = 0; i < w * h; i++) {
    uint16_t v = src[i];
    out[i] = (v >> 8) | (v << 8);  // Sprite speichert byte-vertauscht
  }
  return true;
}
