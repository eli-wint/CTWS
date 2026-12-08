#include "web_server.h"

#include <cstdio>
#include <cstring>

#include "driver/gpio.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "led_strip.h"

namespace {

constexpr gpio_num_t LED_GPIO = GPIO_NUM_48;
constexpr uint32_t LED_STRIP_RMT_RES_HZ = 10 * 1000 * 1000;
constexpr char TAG[] = "web_server";

httpd_handle_t s_server = nullptr;
led_strip_handle_t s_led_strip = nullptr;

esp_err_t root_handler(httpd_req_t *request)
{
    static constexpr char PAGE[] = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>ESP32 RGB LED</title>
  <style>
    body { font-family: sans-serif; margin: 3rem auto; max-width: 32rem; padding: 0 1rem; text-align: center; }
    button { border: 0; border-radius: .5rem; color: white; cursor: pointer; font-size: 1.1rem; margin: .4rem; padding: 1rem 1.5rem; }
    button:disabled { cursor: wait; opacity: .6; }
    #red { background: #d32f2f; } #green { background: #388e3c; } #blue { background: #1976d2; }
  </style>
</head>
<body>
  <h1>ESP32 RGB LED</h1>
  <button id="red" onclick="setColor('red')">Red</button>
  <button id="green" onclick="setColor('green')">Green</button>
  <button id="blue" onclick="setColor('blue')">Blue</button>
  <p id="status" role="status">Choose a color.</p>
  <script>
    async function setColor(color) {
      const status = document.getElementById('status');
      try {
        const response = await fetch('/color?color=' + color, { method: 'POST' });
        if (!response.ok) throw new Error(await response.text());
        status.textContent = await response.text();
      } catch (error) {
        status.textContent = 'Could not change the LED color.';
      }
    }
  </script>
</body>
</html>
)HTML";

    esp_err_t err = httpd_resp_set_type(request, "text/html; charset=utf-8");
    if (err != ESP_OK) {
        return err;
    }
    return httpd_resp_send(request, PAGE, HTTPD_RESP_USE_STRLEN);
}

esp_err_t color_handler(httpd_req_t *request)
{
    char query[32] = {};
    char color[8] = {};
    esp_err_t err =
        httpd_req_get_url_query_str(request, query, sizeof(query));
    if (err != ESP_OK ||
        httpd_query_key_value(query, "color", color, sizeof(color)) != ESP_OK) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Expected color=red, green, or blue");
    }

    uint32_t red = 0;
    uint32_t green = 0;
    uint32_t blue = 0;
    if (std::strcmp(color, "red") == 0) {
        red = 255;
    } else if (std::strcmp(color, "green") == 0) {
        green = 255;
    } else if (std::strcmp(color, "blue") == 0) {
        blue = 255;
    } else {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Unknown color");
    }

    err = led_strip_set_pixel(s_led_strip, 0, red, green, blue);
    if (err == ESP_OK) {
        err = led_strip_refresh(s_led_strip);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not set LED color: %s", esp_err_to_name(err));
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Could not set LED color");
    }

    char response[24];
    std::snprintf(response, sizeof(response), "LED set to %s.", color);
    return httpd_resp_sendstr(request, response);
}

esp_err_t register_uri(const char *uri, httpd_method_t method,
                       esp_err_t (*handler)(httpd_req_t *))
{
    httpd_uri_t route = {};
    route.uri = uri;
    route.method = method;
    route.handler = handler;
    return httpd_register_uri_handler(s_server, &route);
}

esp_err_t initialize_led()
{
    if (s_led_strip == nullptr) {
        led_strip_config_t strip_config = {};
        strip_config.strip_gpio_num = LED_GPIO;
        strip_config.max_leds = 1;
        strip_config.led_model = LED_MODEL_WS2812;
        strip_config.color_component_format.format.r_pos = 1;
        strip_config.color_component_format.format.g_pos = 0;
        strip_config.color_component_format.format.b_pos = 2;
        strip_config.color_component_format.format.w_pos = 3;
        strip_config.color_component_format.format.bytes_per_color = 1;
        strip_config.color_component_format.format.num_components = 3;
        strip_config.flags.invert_out = false;

        led_strip_rmt_config_t rmt_config = {};
        rmt_config.clk_src = RMT_CLK_SRC_DEFAULT;
        rmt_config.resolution_hz = LED_STRIP_RMT_RES_HZ;
        rmt_config.flags.with_dma = false;

        esp_err_t err =
            led_strip_new_rmt_device(&strip_config, &rmt_config, &s_led_strip);
        if (err != ESP_OK) {
            return err;
        }
    }
    return led_strip_clear(s_led_strip);
}

} // namespace

esp_err_t web_server_start(void)
{
    if (s_server != nullptr) {
        return ESP_OK;
    }

    esp_err_t err = initialize_led();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not initialize RGB LED: %s", esp_err_to_name(err));
        return err;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        s_server = nullptr;
        return err;
    }

    err = register_uri("/", HTTP_GET, root_handler);
    if (err == ESP_OK) {
        err = register_uri("/color", HTTP_POST, color_handler);
    }
    if (err != ESP_OK) {
        httpd_stop(s_server);
        s_server = nullptr;
    }
    return err;
}
