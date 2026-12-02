#pragma once

#include <Arduino.h>
#include <FS.h>
#include <stddef.h>
#include <stdint.h>
#include "gy91_imu.h"

/**
 * Unidades das grandezas armazenadas em cada amostra (exportadas no CSV):
 * - timestamp_ms : tempo desde o início da gravação [ms]
 * - ax, ay, az   : aceleração linear [g] (1g ≈ 9.80665 m/s²)
 * - gx, gy, gz   : velocidade angular [°/s]
 * - mx, my, mz   : campo magnético [µT] (vazio no CSV se magnetômetro indisponível)
 * - temperature  : temperatura [°C] (BMP280 quando disponível; fallback temperatura do IMU)
 * - pressure     : pressão atmosférica [hPa] (vazio no CSV se BMP280 indisponível)
 * - altitude     : altitude estimada [m] (nível do mar = 1013.25 hPa; vazio se BMP280 indisponível)
 */
struct SensorSample {
    uint32_t timestamp_ms;
    float ax;
    float ay;
    float az;
    float gx;
    float gy;
    float gz;
    float mx;
    float my;
    float mz;
    float temperature;
    float pressure;
    float altitude;
    uint8_t flags;
    uint8_t reserved[3];
};

constexpr uint8_t SAMPLE_FLAG_MAG_VALID = 0x01;
constexpr uint8_t SAMPLE_FLAG_BMP_VALID = 0x02;

constexpr uint32_t RECORDING_SAMPLE_RATE_HZ   = 10;
constexpr uint32_t RECORDING_SAMPLE_PERIOD_MS = 100;
constexpr uint32_t RECORDING_DURATION_MS      = 20000;
constexpr uint32_t RECORDING_FLUSH_PERIOD_MS  = 500;
constexpr size_t   RECORDING_MAX_SAMPLES      = 200; // 20 s a 10 Hz

constexpr uint32_t RECORDING_FILE_MAGIC       = 0x47593931UL; // "GY91"
constexpr uint16_t RECORDING_FILE_VERSION     = 1;
constexpr uint16_t RECORDING_HEADER_FLAG_DONE = 0x0001;

struct RecordingFileHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t recordingId;
    uint32_t sampleRateHz;
    uint32_t sampleCount;
    uint32_t durationMs;
    uint32_t payloadCrc32;
    uint32_t headerCrc32;
};

enum class RecordingState : uint8_t {
    IDLE = 0,
    RECORDING,
    FINALIZING,
    COMPLETED,
    ERROR
};

struct StorageInfo {
    bool mounted = false;
    size_t totalBytes = 0;
    size_t usedBytes = 0;
    size_t freeBytes = 0;
    bool hasValidRecording = false;
    bool incompleteDetected = false;
    size_t incompleteBytes = 0;
    bool corruptedDetected = false;
    RecordingFileHeader lastHeader = {};
};

struct RecordingStatus {
    RecordingState state = RecordingState::IDLE;
    uint32_t elapsedMs = 0;
    uint32_t targetDurationMs = RECORDING_DURATION_MS;
    size_t sampleCount = 0;
    size_t maxSamples = RECORDING_MAX_SAMPLES;
    size_t flushedCount = 0;
    uint32_t activeRecordingId = 0;
    bool hasValidRecording = false;
    uint32_t lastRecordingId = 0;
    uint32_t lastSampleCount = 0;
    uint32_t lastDurationMs = 0;
    uint32_t lastCrc32 = 0;
    bool incompleteDetected = false;
    size_t incompleteBytes = 0;
    bool corruptedDetected = false;
    size_t flashTotalBytes = 0;
    size_t flashUsedBytes = 0;
    size_t flashFreeBytes = 0;
    char lastError[96] = {0};
};

namespace Recording {

// Inicializa LittleFS, verifica espaço livre e audita arquivos existentes/incompletos.
bool beginStorage();

// Revalida os arquivos da Flash e atualiza as informações de armazenamento.
bool refreshStorageInfo();

// Retorna informações atuais da Flash e da última gravação válida.
const StorageInfo &getStorageInfo();

// Inicia uma nova gravação de 20 segundos em RAM + Flash (não bloqueante).
// Retorna false se já houver gravação ativa, LittleFS não montado ou espaço insuficiente.
bool start(uint32_t nowMs);

// Deve ser chamado periodicamente no loop() com as leituras mais recentes dos sensores.
// Captura amostras a 10 Hz, descarrega blocos na Flash a cada ~500 ms e finaliza após 20 s.
void update(uint32_t nowMs,
            const Gy91ImuData &imuData,
            bool imuConnected,
            bool bmpReady,
            float bmpTempC,
            float bmpPressHpa,
            float bmpAltM);

// Retorna verdadeiro enquanto uma gravação ou finalização estiver em andamento.
bool isRecordingActive();

// Recupera/revalida a última gravação válida persistida na Flash.
bool recoverLastRecording();

// Retorna o estado completo da gravação e do armazenamento.
RecordingStatus getStatus();

// Retorna o nome textual do estado atual.
const char *stateToString(RecordingState state);

// Abre o arquivo validado da última gravação para leitura sequencial (para streaming CSV).
bool openLastRecordingForRead(fs::File &outFile, RecordingFileHeader &outHeader);

// Formata uma amostra em linha CSV compatível com Excel e Python (inclui \r\n).
size_t formatSampleCsvRow(const SensorSample &sample, char *buf, size_t bufSize);

// Retorna o cabeçalho CSV padrão.
const char *csvHeaderLine();

// Calcula CRC32 padrão IEEE 802.3.
uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t len);
uint32_t crc32Compute(const uint8_t *data, size_t len);

// Verifica integridade completa (cabeçalho, tamanho e CRC32) de um arquivo binário.
bool verifyFileIntegrity(const char *path, RecordingFileHeader &outHeader);

} // namespace Recording
