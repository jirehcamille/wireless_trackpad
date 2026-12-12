/*******************************************************************************
-  MostlyBuilds - ESP32 SPI Capacitive Touchscreen Tutorial
-  Updated for 3.2" Full-Screen Display (320x480 & 240x320 options)
 *
-  LovyanGFX (LGFX) Configuration (Updated for Custom PCB Pinout)
 *******************************************************************************/

#pragma once
#include <LovyanGFX.hpp>

// I2C Touch Pins
static constexpr int TOUCH_INT  = 34;  // J1 Pin 13 - CTP_INT
static constexpr int I2C_SDA    = 32;  // J1 Pin 12 - CTP_SDA
static constexpr int TOUCH_RST  = 33;  // J1 Pin 11 - CTP_RST (was 13)
static constexpr int I2C_SCL    = 25;  // J1 Pin 10 - CTP_SCL (was 33)

// Screen SPI Pins
static constexpr int PIN_MISO   = 26;  // J1 Pin 9  - SDO(MISO) (was 19)
static constexpr int PIN_BL     = 27;  // J1 Pin 8  - LED (was 14)
static constexpr int PIN_SCLK   = 18;  // J1 Pin 7  - SCK
static constexpr int PIN_MOSI   = 19;  // J1 Pin 6  - SDI(MOSI) (was 23)
static constexpr int PIN_DC     = 21;  // J1 Pin 5  - LCD_RS
static constexpr int PIN_RST    = 22;  // J1 Pin 4  - LCD_RST (was 4)
static constexpr int PIN_LCD_CS = 23;  // J1 Pin 3  - LCD_CS (was 27)

// =========================================================================
// 1. SCREEN RESOLUTION (3.2" Full Screen)
// =========================================================================
// Use 320x480 for HVGA 3.2" screens (ST7796 / ILI9488)
static constexpr uint16_t SCREEN_WIDTH  = 320;
static constexpr uint16_t SCREEN_HEIGHT = 480;

// If your 3.2" screen is QVGA (ST7789 / ILI9341), swap to these instead:
// static constexpr uint16_t SCREEN_WIDTH  = 240;
// static constexpr uint16_t SCREEN_HEIGHT = 320;
// =========================================================================

// Capacitive Touch I2C Address (0x38 = FocalTech FT5x06 / FT6236 / FT6336)
static constexpr int TOUCH_I2C_ADDRESS = 0x38;

struct LGFX : public lgfx::LGFX_Device {

  // =========================================================================
  // 2. PANEL DRIVER (Uncomment the ONE that matches your 3.2" board)
  // =========================================================================
  lgfx::Panel_ST7796  _panel_instance;   // Default: 3.2" 320x480 (ST7796)
  // lgfx::Panel_ILI9488 _panel_instance; // Alternative: 3.2" 320x480 (ILI9488)
  // lgfx::Panel_ST7789  _panel_instance; // Alternative: 3.2" 240x320 (ST7789)
  // lgfx::Panel_ILI9341 _panel_instance; // Alternative: 3.2" 240x320 (ILI9341)
  // =========================================================================

  lgfx::Touch_FT5x06 _touch_instance;
  lgfx::Bus_SPI      _bus_instance;
  lgfx::Light_PWM    _light_instance;

  LGFX(void) {
    // Panel configuration
    {
      auto cfg = _panel_instance.config();

      cfg.pin_cs           = PIN_LCD_CS;
      cfg.pin_rst          = PIN_RST;
      cfg.pin_busy         = -1;
      cfg.memory_width     = SCREEN_WIDTH;
      cfg.memory_height    = SCREEN_HEIGHT;
      cfg.panel_width      = SCREEN_WIDTH;
      cfg.panel_height     = SCREEN_HEIGHT;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.offset_rotation  = 1;     // Use 1 for 320x480 screens; use 3 if using 240x320

      cfg.invert           = true;  // Fixes inverted colors (set false if colors look negative)
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits  = 1;
      cfg.readable         = true;
      cfg.rgb_order        = false;
      cfg.bus_shared       = true;
      cfg.dlen_16bit       = false;
      
      _panel_instance.config(cfg);
    }

    // SPI bus configuration
    {
      auto cfg = _bus_instance.config();
      cfg.pin_sclk    = PIN_SCLK;
      cfg.pin_mosi    = PIN_MOSI;
      cfg.pin_miso    = PIN_MISO;
      cfg.pin_dc      = PIN_DC;
      cfg.spi_host    = VSPI_HOST;
      cfg.freq_write  = 40000000;   // Lower to 27000000 if pixels glitch via GPIO matrix
      cfg.freq_read   = 10000000;
      cfg.dma_channel = 1;

      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }

    // Backlight configuration
    {
      auto cfg = _light_instance.config();
    
      cfg.pin_bl      = PIN_BL;     // LED backlight pin
      cfg.invert      = false;
      cfg.freq        = 1000;       // PWM frequency (1kHz)
      cfg.pwm_channel = 0;
    
      _light_instance.config(cfg);
      _panel_instance.setLight(&_light_instance);
    }

    // Touch configuration
    {
      auto cfg = _touch_instance.config();

      cfg.x_min           = 0;
      cfg.x_max           = SCREEN_WIDTH - 1;
      cfg.y_min           = 0;
      cfg.y_max           = SCREEN_HEIGHT - 1;
      cfg.offset_rotation = 0;      // Use 0 for 320x480 screens; use 2 if using 240x320
      cfg.pin_int         = TOUCH_INT;
      cfg.pin_rst         = TOUCH_RST;
      cfg.pin_sda         = I2C_SDA;
      cfg.pin_scl         = I2C_SCL;
      cfg.i2c_port        = 0;
      cfg.i2c_addr        = TOUCH_I2C_ADDRESS;
      cfg.freq            = 400000;

      _touch_instance.config(cfg);
      _panel_instance.setTouch(&_touch_instance);
    }
    
    setPanel(&_panel_instance);
  }
};
