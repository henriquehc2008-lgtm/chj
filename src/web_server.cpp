#include "web_server.h"
#include "recording.h"
#include "web_page.h"
#include <LittleFS.h>
#include <WiFi.h>
#include <WebServer.h>
#include <math.h>
#include <stdio.h>

namespace {

const IPAddress AP_IP(192, 168, 4, 1);
const IPAddress AP_GATEWAY(192, 168, 4, 1);
const IPAddress AP_SUBNET(255, 255, 255, 0);

WebServer g_server(WEB_SERVER_PORT);
SensorSnapshot g_snapshot;
bool g_started = false;

void formatJsonFloat(float val, const char *fmt, char *out, size_t outSize) {
    if (isnan(val) || isinf(val)) {
        snprintf(out, outSize, "null");
    } else {
        snprintf(out, outSize, fmt, static_cast<double>(val));
    }
}

void sendJson(int code, const char *json) {
    g_server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
    g_server.send(code, "application/json; charset=utf-8", json);
}

void handleRoot() {
    g_server.sendHeader("Cache-Control", "no-store");
    g_server.send_P(200, "text/html; charset=utf-8", WEB_PAGE_HTML);
}

void handleStart() {
    if (Recording::isRecordingActive()) {
        sendJson(409, "{\"ok\":false,\"error\":\"Ja existe uma gravacao em andamento.\"}");
        return;
    }

    if (!Recording::start(millis())) {
        const RecordingStatus st = Recording::getStatus();
        char resp[192];
        snprintf(resp, sizeof(resp),
                 "{\"ok\":false,\"error\":\"%s\"}",
                 st.lastError[0] ? st.lastError : "Falha ao iniciar gravacao.");
        sendJson(500, resp);
        return;
    }

    const RecordingStatus st = Recording::getStatus();
    char resp[160];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"recordingId\":%lu,\"durationMs\":%lu,\"sampleRateHz\":%lu}",
             static_cast<unsigned long>(st.activeRecordingId),
             static_cast<unsigned long>(st.targetDurationMs),
             static_cast<unsigned long>(RECORDING_SAMPLE_RATE_HZ));
    sendJson(200, resp);
}

void handleStatus() {
    const RecordingStatus st = Recording::getStatus();
    const uint8_t clients = WiFi.softAPgetStationNum();

    char resp[768];
    snprintf(
        resp, sizeof(resp),
        "{\"state\":\"%s\","
        "\"recording\":%s,"
        "\"completed\":%s,"
        "\"elapsedMs\":%lu,"
        "\"targetDurationMs\":%lu,"
        "\"sampleCount\":%u,"
        "\"maxSamples\":%u,"
        "\"flushedCount\":%u,"
        "\"activeRecordingId\":%lu,"
        "\"hasValidRecording\":%s,"
        "\"lastRecordingId\":%lu,"
        "\"lastSampleCount\":%lu,"
        "\"lastDurationMs\":%lu,"
        "\"lastCrc32\":\"0x%08lX\","
        "\"incompleteDetected\":%s,"
        "\"incompleteBytes\":%u,"
        "\"corruptedDetected\":%s,"
        "\"flashTotalBytes\":%u,"
        "\"flashUsedBytes\":%u,"
        "\"flashFreeBytes\":%u,"
        "\"apClients\":%u,"
        "\"uptimeMs\":%lu,"
        "\"lastError\":\"%s\"}",
        Recording::stateToString(st.state),
        Recording::isRecordingActive() ? "true" : "false",
        (st.state == RecordingState::COMPLETED) ? "true" : "false",
        static_cast<unsigned long>(st.elapsedMs),
        static_cast<unsigned long>(st.targetDurationMs),
        static_cast<unsigned>(st.sampleCount),
        static_cast<unsigned>(st.maxSamples),
        static_cast<unsigned>(st.flushedCount),
        static_cast<unsigned long>(st.activeRecordingId),
        st.hasValidRecording ? "true" : "false",
        static_cast<unsigned long>(st.lastRecordingId),
        static_cast<unsigned long>(st.lastSampleCount),
        static_cast<unsigned long>(st.lastDurationMs),
        static_cast<unsigned long>(st.lastCrc32),
        st.incompleteDetected ? "true" : "false",
        static_cast<unsigned>(st.incompleteBytes),
        st.corruptedDetected ? "true" : "false",
        static_cast<unsigned>(st.flashTotalBytes),
        static_cast<unsigned>(st.flashUsedBytes),
        static_cast<unsigned>(st.flashFreeBytes),
        static_cast<unsigned>(clients),
        static_cast<unsigned long>(millis()),
        st.lastError
    );

    sendJson(200, resp);
}

void handleSensors() {
    char ax[16], ay[16], az[16];
    char gx[16], gy[16], gz[16];
    char mx[16], my[16], mz[16];
    char roll[16], pitch[16], temp[16], press[16], alt[16];

    if (g_snapshot.imuConnected) {
        formatJsonFloat(g_snapshot.imu.ax_g, "%.4f", ax, sizeof(ax));
        formatJsonFloat(g_snapshot.imu.ay_g, "%.4f", ay, sizeof(ay));
        formatJsonFloat(g_snapshot.imu.az_g, "%.4f", az, sizeof(az));
        formatJsonFloat(g_snapshot.imu.gx_dps, "%.2f", gx, sizeof(gx));
        formatJsonFloat(g_snapshot.imu.gy_dps, "%.2f", gy, sizeof(gy));
        formatJsonFloat(g_snapshot.imu.gz_dps, "%.2f", gz, sizeof(gz));
        formatJsonFloat(g_snapshot.imu.roll_deg, "%.1f", roll, sizeof(roll));
        formatJsonFloat(g_snapshot.imu.pitch_deg, "%.1f", pitch, sizeof(pitch));

        if (g_snapshot.imu.mag_valid) {
            formatJsonFloat(g_snapshot.imu.mx_uT, "%.2f", mx, sizeof(mx));
            formatJsonFloat(g_snapshot.imu.my_uT, "%.2f", my, sizeof(my));
            formatJsonFloat(g_snapshot.imu.mz_uT, "%.2f", mz, sizeof(mz));
        } else {
            snprintf(mx, sizeof(mx), "null");
            snprintf(my, sizeof(my), "null");
            snprintf(mz, sizeof(mz), "null");
        }
    } else {
        snprintf(ax, sizeof(ax), "null");
        snprintf(ay, sizeof(ay), "null");
        snprintf(az, sizeof(az), "null");
        snprintf(gx, sizeof(gx), "null");
        snprintf(gy, sizeof(gy), "null");
        snprintf(gz, sizeof(gz), "null");
        snprintf(mx, sizeof(mx), "null");
        snprintf(my, sizeof(my), "null");
        snprintf(mz, sizeof(mz), "null");
        snprintf(roll, sizeof(roll), "null");
        snprintf(pitch, sizeof(pitch), "null");
    }

    if (g_snapshot.bmpReady) {
        formatJsonFloat(g_snapshot.bmpTempC, "%.2f", temp, sizeof(temp));
        formatJsonFloat(g_snapshot.bmpPressHpa, "%.2f", press, sizeof(press));
        formatJsonFloat(g_snapshot.bmpAltM, "%.2f", alt, sizeof(alt));
    } else {
        if (g_snapshot.imuConnected) {
            formatJsonFloat(g_snapshot.imu.imu_temp_c, "%.2f", temp, sizeof(temp));
        } else {
            snprintf(temp, sizeof(temp), "null");
        }
        snprintf(press, sizeof(press), "null");
        snprintf(alt, sizeof(alt), "null");
    }

    char resp[640];
    snprintf(
        resp, sizeof(resp),
        "{\"imuConnected\":%s,"
        "\"chip\":\"%s\","
        "\"magValid\":%s,"
        "\"bmpReady\":%s,"
        "\"ax\":%s,\"ay\":%s,\"az\":%s,"
        "\"gx\":%s,\"gy\":%s,\"gz\":%s,"
        "\"mx\":%s,\"my\":%s,\"mz\":%s,"
        "\"roll\":%s,\"pitch\":%s,"
        "\"temperature\":%s,"
        "\"pressure\":%s,"
        "\"altitude\":%s,"
        "\"sampleMs\":%lu}",
        g_snapshot.imuConnected ? "true" : "false",
        g_snapshot.imuChipName ? g_snapshot.imuChipName : "UNKNOWN",
        (g_snapshot.imuConnected && g_snapshot.imu.mag_valid) ? "true" : "false",
        g_snapshot.bmpReady ? "true" : "false",
        ax, ay, az,
        gx, gy, gz,
        mx, my, mz,
        roll, pitch,
        temp, press, alt,
        static_cast<unsigned long>(g_snapshot.lastReadMs)
    );

    sendJson(200, resp);
}

void streamCsvDownload() {
    if (Recording::isRecordingActive()) {
        sendJson(409, "{\"ok\":false,\"error\":\"Aguarde a conclusao da gravacao atual.\"}");
        return;
    }

    fs::File file;
    RecordingFileHeader hdr = {};
    if (!Recording::openLastRecordingForRead(file, hdr)) {
        sendJson(404, "{\"ok\":false,\"error\":\"Nenhuma gravacao valida encontrada na Flash.\"}");
        return;
    }

    char disposition[64];
    snprintf(disposition, sizeof(disposition),
             "attachment; filename=\"gy91_rec_%lu.csv\"",
             static_cast<unsigned long>(hdr.recordingId));

    g_server.sendHeader("Content-Disposition", disposition);
    g_server.sendHeader("Cache-Control", "no-store");
    g_server.sendHeader("X-Units", "timestamp_ms=ms;accel=g;gyro=deg/s;mag=uT;temperature=C;pressure=hPa;altitude=m");
    g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    g_server.send(200, "text/csv; charset=utf-8", "");

    g_server.sendContent(Recording::csvHeaderLine());

    constexpr size_t BATCH_SAMPLES = 8;
    SensorSample batch[BATCH_SAMPLES];
    char chunkBuf[1280];

    uint32_t remaining = hdr.sampleCount;
    while (remaining > 0) {
        const size_t count = (remaining > BATCH_SAMPLES) ? BATCH_SAMPLES : static_cast<size_t>(remaining);
        const size_t bytesNeeded = count * sizeof(SensorSample);
        if (file.read(reinterpret_cast<uint8_t *>(batch), bytesNeeded) != bytesNeeded) {
            break;
        }

        size_t offset = 0;
        for (size_t i = 0; i < count; ++i) {
            offset += Recording::formatSampleCsvRow(batch[i], chunkBuf + offset, sizeof(chunkBuf) - offset);
            if (offset > sizeof(chunkBuf) - 180) {
                chunkBuf[offset] = '\0';
                g_server.sendContent(chunkBuf);
                offset = 0;
            }
        }
        if (offset > 0) {
            chunkBuf[offset] = '\0';
            g_server.sendContent(chunkBuf);
        }

        remaining -= static_cast<uint32_t>(count);
        yield();
    }

    file.close();
    g_server.sendContent("");
}

void handleDownload() {
    streamCsvDownload();
}

void handleRecover() {
    if (Recording::isRecordingActive()) {
        sendJson(409, "{\"ok\":false,\"error\":\"Gravacao em andamento. Aguarde concluir.\"}");
        return;
    }

    const bool found = Recording::recoverLastRecording();
    const RecordingStatus st = Recording::getStatus();

    if (g_server.hasArg("download") && g_server.arg("download") == "1") {
        streamCsvDownload();
        return;
    }

    char resp[384];
    snprintf(
        resp, sizeof(resp),
        "{\"ok\":%s,"
        "\"hasValidRecording\":%s,"
        "\"recordingId\":%lu,"
        "\"sampleCount\":%lu,"
        "\"durationMs\":%lu,"
        "\"crc32\":\"0x%08lX\","
        "\"incompleteDetected\":%s,"
        "\"incompleteBytes\":%u,"
        "\"corruptedDetected\":%s,"
        "\"downloadUrl\":\"/download\"}",
        found ? "true" : "false",
        st.hasValidRecording ? "true" : "false",
        static_cast<unsigned long>(st.lastRecordingId),
        static_cast<unsigned long>(st.lastSampleCount),
        static_cast<unsigned long>(st.lastDurationMs),
        static_cast<unsigned long>(st.lastCrc32),
        st.incompleteDetected ? "true" : "false",
        static_cast<unsigned>(st.incompleteBytes),
        st.corruptedDetected ? "true" : "false"
    );

    sendJson(found ? 200 : 404, resp);
}

void handleNotFound() {
    sendJson(404, "{\"ok\":false,\"error\":\"Rota nao encontrada.\"}");
}

} // namespace

namespace WebSrv {

bool begin() {
    WiFi.persistent(false);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_AP);
    delay(100);
    WiFi.setSleep(false);

    // Canal 1, rede visível (hidden=0), até 4 clientes simultâneos
    const bool apOk = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASS, 1, 0, 4);
    delay(150);

    if (!apOk) {
        Serial.println(F("[WiFi] Falha ao iniciar Access Point (WiFi.softAP)!"));
        g_started = false;
        return false;
    }

    if (WiFi.softAPIP() != AP_IP) {
        if (!WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET)) {
            Serial.println(F("[WiFi] Aviso: softAPConfig retornou false, mantendo IP atual."));
        }
        delay(50);
    }

    g_server.on("/", HTTP_GET, handleRoot);
    g_server.on("/start", HTTP_POST, handleStart);
    g_server.on("/status", HTTP_GET, handleStatus);
    g_server.on("/sensors", HTTP_GET, handleSensors);
    g_server.on("/download", HTTP_GET, handleDownload);
    g_server.on("/recover", HTTP_GET, handleRecover);
    g_server.onNotFound(handleNotFound);

    g_server.begin();
    g_started = true;

    Serial.printf("[WiFi] AP ativo: SSID='%s', IP=%s, Porta=%u\n",
                  WIFI_AP_SSID,
                  WiFi.softAPIP().toString().c_str(),
                  WEB_SERVER_PORT);
    return true;
}

void updateSensorSnapshot(const SensorSnapshot &snapshot) {
    g_snapshot = snapshot;
}

void handleClient() {
    if (g_started) {
        g_server.handleClient();
    }
}

bool isActive() {
    return g_started;
}

uint8_t connectedClients() {
    return WiFi.softAPgetStationNum();
}

String apIpString() {
    return WiFi.softAPIP().toString();
}

} // namespace WebSrv
