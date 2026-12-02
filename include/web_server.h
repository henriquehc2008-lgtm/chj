#pragma once

#include <Arduino.h>
#include "gy91_imu.h"

constexpr const char *WIFI_AP_SSID     = "GY91-ESP32";
constexpr const char *WIFI_AP_PASS     = "GY91teste20";
constexpr uint16_t    WEB_SERVER_PORT  = 80;

struct SensorSnapshot {
    bool imuConnected = false;
    const char *imuChipName = "UNKNOWN";
    Gy91ImuData imu = {};
    bool bmpReady = false;
    float bmpTempC = 0.0f;
    float bmpPressHpa = 0.0f;
    float bmpAltM = 0.0f;
    uint32_t lastReadMs = 0;
};

namespace WebSrv {

// Inicia o Wi-Fi em modo Access Point (192.168.4.1) e registra todas as rotas HTTP.
bool begin();

// Atualiza o snapshot de sensores exibido pela rota GET /sensors (sem bloquear I2C).
void updateSensorSnapshot(const SensorSnapshot &snapshot);

// Processa requisições HTTP pendentes (chamar no loop()).
void handleClient();

// Retorna verdadeiro se o Access Point e servidor HTTP foram iniciados.
bool isActive();

// Retorna quantidade de dispositivos conectados ao Access Point.
uint8_t connectedClients();

// Retorna o endereço IP do Access Point em texto.
String apIpString();

} // namespace WebSrv
