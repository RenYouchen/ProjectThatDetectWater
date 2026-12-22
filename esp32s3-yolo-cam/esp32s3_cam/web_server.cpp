#include "web_server.h"

#include <esp_http_server.h>

#include "capture.h"
#include "page.h"

namespace {

constexpr size_t kPageSize = 24;

esp_err_t sendJson(httpd_req_t* req, const char* status, const String& body) {
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, body.c_str(), body.length());
}

esp_err_t sendJpeg(httpd_req_t* req, const Bytes& jpeg, const char* cache) {
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Cache-Control", cache);
  return httpd_resp_send(req, reinterpret_cast<const char*>(jpeg.data.get()), jpeg.length);
}

esp_err_t handlePage(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, kPage, HTTPD_RESP_USE_STRLEN);
}

// 網頁連續讀取單張畫面當作預覽。用 MJPEG 串流的話會一直占住 HTTP 任務
esp_err_t handlePreview(httpd_req_t* req) {
  Bytes jpeg;
  if (!readPreview(jpeg)) return httpd_resp_send_500(req);
  return sendJpeg(req, jpeg, "no-store");
}

esp_err_t handleCapture(httpd_req_t* req) {
  String result;
  if (!captureAndSave(result)) {
    return sendJson(req, "500 Internal Server Error", "{\"error\":\"" + result + "\"}");
  }
  return sendJson(req, "201 Created", "{\"name\":\"" + result + "\"}");
}

esp_err_t handleList(httpd_req_t* req) {
  char query[32] = "";
  char value[12] = "0";
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
    httpd_query_key_value(query, "offset", value, sizeof(value));
  }
  std::vector<String> names;
  size_t total = 0;
  if (!listPhotos(strtoul(value, nullptr, 10), kPageSize, names, total)) {
    return sendJson(req, "500 Internal Server Error", "{\"error\":\"讀不到 microSD 卡\"}");
  }
  String body = "{\"total\":" + String((unsigned)total) + ",\"photos\":[";
  for (size_t i = 0; i < names.size(); i++) {
    if (i > 0) body += ',';
    body += "\"" + names[i] + "\"";
  }
  return sendJson(req, "200 OK", body + "]}");
}

esp_err_t handlePhoto(httpd_req_t* req) {
  Bytes jpeg;
  if (!readPhoto(req->uri + strlen("/photos/"), jpeg)) return httpd_resp_send_404(req);
  return sendJpeg(req, jpeg, "max-age=86400");
}

}  // namespace

bool startWebServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 8192;
  config.lru_purge_enable = true;
  config.uri_match_fn = httpd_uri_match_wildcard;

  httpd_handle_t server = nullptr;
  if (httpd_start(&server, &config) != ESP_OK) return false;

  const httpd_uri_t routes[] = {
      {"/", HTTP_GET, handlePage, nullptr},
      {"/preview.jpg", HTTP_GET, handlePreview, nullptr},
      {"/api/capture", HTTP_POST, handleCapture, nullptr},
      {"/api/photos", HTTP_GET, handleList, nullptr},
      {"/photos/*", HTTP_GET, handlePhoto, nullptr},
  };
  for (const httpd_uri_t& route : routes) {
    if (httpd_register_uri_handler(server, &route) != ESP_OK) return false;
  }
  return true;
}
