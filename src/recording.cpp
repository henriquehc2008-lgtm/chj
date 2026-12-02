#include "recording.h"
#include <LittleFS.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr const char *PATH_LAST_REC = "/rec_last.bin";
constexpr const char *PATH_TMP_REC  = "/rec_tmp.bin";

// Espaço mínimo exigido para gravar um novo arquivo temporário com segurança
constexpr size_t MIN_FREE_FLASH_BYTES =
    sizeof(RecordingFileHeader) + (RECORDING_MAX_SAMPLES * sizeof(SensorSample)) + 8192;

StorageInfo g_storage;

// Buffer estático em RAM para os 20 segundos de aquisição a 10 Hz (~11,2 KB)
SensorSample g_ramSamples[RECORDING_MAX_SAMPLES];

RecordingState g_state = RecordingState::IDLE;
size_t g_ramCount = 0;
size_t g_flushedCount = 0;
uint32_t g_startMs = 0;
uint32_t g_nextSampleMs = 0;
uint32_t g_lastFlushMs = 0;
uint32_t g_activeRecordingId = 0;
uint32_t g_nextRecordingId = 1;
char g_lastError[96] = {0};

fs::File g_activeFile;

void setErrorMsg(const char *msg) {
    if (msg == nullptr) {
        g_lastError[0] = '\0';
        return;
    }
    snprintf(g_lastError, sizeof(g_lastError), "%s", msg);
}

uint32_t computeHeaderCrc(const RecordingFileHeader &hdr) {
    return Recording::crc32Compute(
        reinterpret_cast<const uint8_t *>(&hdr),
        offsetof(RecordingFileHeader, headerCrc32)
    );
}

void updateFlashUsage() {
    if (!g_storage.mounted) {
        g_storage.totalBytes = 0;
        g_storage.usedBytes  = 0;
        g_storage.freeBytes  = 0;
        return;
    }
    g_storage.totalBytes = LittleFS.totalBytes();
    g_storage.usedBytes  = LittleFS.usedBytes();
    g_storage.freeBytes  = (g_storage.totalBytes > g_storage.usedBytes)
                               ? (g_storage.totalBytes - g_storage.usedBytes)
                               : 0;
}

bool flushPendingSamplesToFlash() {
    if (!g_activeFile) {
        return false;
    }
    if (g_flushedCount >= g_ramCount) {
        return true;
    }

    const size_t pendingCount = g_ramCount - g_flushedCount;
    const size_t bytesToWrite = pendingCount * sizeof(SensorSample);
    const uint8_t *src = reinterpret_cast<const uint8_t *>(&g_ramSamples[g_flushedCount]);

    const size_t written = g_activeFile.write(src, bytesToWrite);
    g_activeFile.flush();

    if (written != bytesToWrite) {
        return false;
    }

    g_flushedCount = g_ramCount;
    return true;
}

void abortActiveRecording(const char *reason) {
    if (g_activeFile) {
        g_activeFile.close();
    }
    if (g_storage.mounted && LittleFS.exists(PATH_TMP_REC)) {
        LittleFS.remove(PATH_TMP_REC);
    }
    g_state = RecordingState::ERROR;
    setErrorMsg(reason);
    Serial.printf("[REC] Erro na gravacao: %s\n", g_lastError);
    Recording::refreshStorageInfo();
}

void finalizeRecording(uint32_t nowMs) {
    g_state = RecordingState::FINALIZING;

    if (g_ramCount == 0) {
        abortActiveRecording("Nenhuma amostra registrada.");
        return;
    }

    // 1. Grava amostras restantes da RAM para a Flash
    if (!flushPendingSamplesToFlash()) {
        abortActiveRecording("Falha ao gravar bloco final na Flash.");
        return;
    }

    g_activeFile.close();

    // 2. Calcula CRC32 sobre todas as amostras armazenadas em RAM e confere leitura da Flash
    const size_t payloadBytes = g_ramCount * sizeof(SensorSample);
    const uint32_t ramCrc = Recording::crc32Compute(
        reinterpret_cast<const uint8_t *>(g_ramSamples),
        payloadBytes
    );

    // 3. Atualiza cabeçalho em PATH_TMP_REC marcando conclusão e CRC32
    fs::File hdrFile = LittleFS.open(PATH_TMP_REC, "r+");
    if (!hdrFile) {
        abortActiveRecording("Falha ao reabrir arquivo para fechar cabecalho.");
        return;
    }

    RecordingFileHeader hdr = {};
    hdr.magic        = RECORDING_FILE_MAGIC;
    hdr.version      = RECORDING_FILE_VERSION;
    hdr.flags        = RECORDING_HEADER_FLAG_DONE;
    hdr.recordingId  = g_activeRecordingId;
    hdr.sampleRateHz = RECORDING_SAMPLE_RATE_HZ;
    hdr.sampleCount  = static_cast<uint32_t>(g_ramCount);
    hdr.durationMs   = (g_ramCount > 1)
                           ? g_ramSamples[g_ramCount - 1].timestamp_ms
                           : (nowMs - g_startMs);
    hdr.payloadCrc32 = ramCrc;
    hdr.headerCrc32  = computeHeaderCrc(hdr);

    if (!hdrFile.seek(0) ||
        hdrFile.write(reinterpret_cast<const uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
        hdrFile.close();
        abortActiveRecording("Falha ao atualizar cabecalho na Flash.");
        return;
    }
    hdrFile.flush();
    hdrFile.close();

    // 4. Valida integridade completa relendo o arquivo da Flash antes de aprovar
    RecordingFileHeader verifiedHdr = {};
    if (!Recording::verifyFileIntegrity(PATH_TMP_REC, verifiedHdr) ||
        verifiedHdr.payloadCrc32 != ramCrc ||
        verifiedHdr.sampleCount != g_ramCount) {
        abortActiveRecording("Falha na validacao CRC32 apos escrita na Flash.");
        return;
    }

    // 5. Substitui atomicamente a última gravação válida somente após validação
    if (LittleFS.exists(PATH_LAST_REC)) {
        if (!LittleFS.remove(PATH_LAST_REC)) {
            abortActiveRecording("Falha ao remover gravacao anterior.");
            return;
        }
    }

    if (!LittleFS.rename(PATH_TMP_REC, PATH_LAST_REC)) {
        abortActiveRecording("Falha ao finalizar arquivo na Flash.");
        return;
    }

    if (!Recording::refreshStorageInfo() || !g_storage.hasValidRecording) {
        abortActiveRecording("Falha ao revalidar arquivo final na Flash.");
        return;
    }

    g_nextRecordingId = g_storage.lastHeader.recordingId + 1;
    g_state = RecordingState::COMPLETED;
    setErrorMsg("");

    Serial.printf("[REC] Concluida com sucesso: id=%lu, amostras=%lu, duracao=%lu ms, CRC32=0x%08lX\n",
                  static_cast<unsigned long>(g_storage.lastHeader.recordingId),
                  static_cast<unsigned long>(g_storage.lastHeader.sampleCount),
                  static_cast<unsigned long>(g_storage.lastHeader.durationMs),
                  static_cast<unsigned long>(g_storage.lastHeader.payloadCrc32));
}

} // namespace

namespace Recording {

uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            if (crc & 1U) {
                crc = (crc >> 1) ^ 0xEDB88320UL;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}

uint32_t crc32Compute(const uint8_t *data, size_t len) {
    return crc32Update(0UL, data, len);
}

bool verifyFileIntegrity(const char *path, RecordingFileHeader &outHeader) {
    memset(&outHeader, 0, sizeof(outHeader));
    if (!g_storage.mounted || !LittleFS.exists(path)) {
        return false;
    }

    fs::File file = LittleFS.open(path, FILE_READ);
    if (!file) {
        return false;
    }

    const size_t fileSize = file.size();
    if (fileSize < sizeof(RecordingFileHeader)) {
        file.close();
        return false;
    }

    if (file.read(reinterpret_cast<uint8_t *>(&outHeader), sizeof(outHeader)) != sizeof(outHeader)) {
        file.close();
        return false;
    }

    if (outHeader.magic != RECORDING_FILE_MAGIC ||
        outHeader.version != RECORDING_FILE_VERSION ||
        (outHeader.flags & RECORDING_HEADER_FLAG_DONE) == 0 ||
        outHeader.headerCrc32 != computeHeaderCrc(outHeader)) {
        file.close();
        return false;
    }

    if (outHeader.sampleCount == 0 || outHeader.sampleCount > RECORDING_MAX_SAMPLES) {
        file.close();
        return false;
    }

    const size_t expectedSize =
        sizeof(RecordingFileHeader) + static_cast<size_t>(outHeader.sampleCount) * sizeof(SensorSample);
    if (fileSize != expectedSize) {
        file.close();
        return false;
    }

    uint8_t buf[256];
    uint32_t runningCrc = 0UL;
    size_t remaining = expectedSize - sizeof(RecordingFileHeader);

    while (remaining > 0) {
        const size_t chunk = (remaining > sizeof(buf)) ? sizeof(buf) : remaining;
        const size_t got = file.read(buf, chunk);
        if (got != chunk) {
            file.close();
            return false;
        }
        runningCrc = crc32Update(runningCrc, buf, got);
        remaining -= got;
    }

    file.close();
    return runningCrc == outHeader.payloadCrc32;
}

bool refreshStorageInfo() {
    g_storage.hasValidRecording = false;
    g_storage.corruptedDetected = false;
    memset(&g_storage.lastHeader, 0, sizeof(g_storage.lastHeader));

    if (!g_storage.mounted) {
        updateFlashUsage();
        return false;
    }

    // Não manipula PATH_TMP_REC se uma gravação estiver ativa neste momento
    if (g_state != RecordingState::RECORDING &&
        g_state != RecordingState::FINALIZING &&
        LittleFS.exists(PATH_TMP_REC)) {
        RecordingFileHeader tmpHdr = {};
        if (verifyFileIntegrity(PATH_TMP_REC, tmpHdr)) {
            if (LittleFS.exists(PATH_LAST_REC)) {
                LittleFS.remove(PATH_LAST_REC);
            }
            if (LittleFS.rename(PATH_TMP_REC, PATH_LAST_REC)) {
                Serial.println(F("[LittleFS] Gravacao pendente promovida com sucesso."));
            }
        } else {
            fs::File tmpFile = LittleFS.open(PATH_TMP_REC, FILE_READ);
            g_storage.incompleteBytes = tmpFile ? tmpFile.size() : 0;
            if (tmpFile) {
                tmpFile.close();
            }
            g_storage.incompleteDetected = true;
            Serial.printf("[LittleFS] AVISO: Arquivo incompleto detectado (%u bytes) e descartado.\n",
                          static_cast<unsigned>(g_storage.incompleteBytes));
            LittleFS.remove(PATH_TMP_REC);
        }
    }

    if (LittleFS.exists(PATH_LAST_REC)) {
        if (verifyFileIntegrity(PATH_LAST_REC, g_storage.lastHeader)) {
            g_storage.hasValidRecording = true;
            if (g_storage.lastHeader.recordingId >= g_nextRecordingId) {
                g_nextRecordingId = g_storage.lastHeader.recordingId + 1;
            }
        } else {
            g_storage.corruptedDetected = true;
            Serial.println(F("[LittleFS] ERRO: Ultima gravacao falhou na verificacao CRC32!"));
        }
    }

    updateFlashUsage();
    return true;
}

bool beginStorage() {
    g_storage = StorageInfo{};
    g_state = RecordingState::IDLE;
    setErrorMsg("");

    if (!LittleFS.begin(true)) {
        Serial.println(F("[LittleFS] Falha ao montar sistema de arquivos!"));
        setErrorMsg("Falha ao montar LittleFS.");
        return false;
    }

    g_storage.mounted = true;
    refreshStorageInfo();

    Serial.printf("[LittleFS] Montado: total=%u B, usado=%u B, livre=%u B (minimo=%u B)\n",
                  static_cast<unsigned>(g_storage.totalBytes),
                  static_cast<unsigned>(g_storage.usedBytes),
                  static_cast<unsigned>(g_storage.freeBytes),
                  static_cast<unsigned>(MIN_FREE_FLASH_BYTES));

    if (g_storage.hasValidRecording) {
        Serial.printf("[LittleFS] Gravacao valida encontrada: id=%lu, amostras=%lu, duracao=%lu ms, CRC32=0x%08lX\n",
                      static_cast<unsigned long>(g_storage.lastHeader.recordingId),
                      static_cast<unsigned long>(g_storage.lastHeader.sampleCount),
                      static_cast<unsigned long>(g_storage.lastHeader.durationMs),
                      static_cast<unsigned long>(g_storage.lastHeader.payloadCrc32));
    } else {
        Serial.println(F("[LittleFS] Nenhuma gravacao valida salva ainda."));
    }

    return true;
}

const StorageInfo &getStorageInfo() {
    return g_storage;
}

bool start(uint32_t nowMs) {
    if (g_state == RecordingState::RECORDING || g_state == RecordingState::FINALIZING) {
        setErrorMsg("Ja existe uma gravacao em andamento.");
        return false;
    }

    if (!g_storage.mounted) {
        setErrorMsg("LittleFS nao inicializado.");
        return false;
    }

    updateFlashUsage();
    if (g_storage.freeBytes < MIN_FREE_FLASH_BYTES) {
        setErrorMsg("Espaco insuficiente na memoria Flash.");
        g_state = RecordingState::ERROR;
        return false;
    }

    if (LittleFS.exists(PATH_TMP_REC)) {
        LittleFS.remove(PATH_TMP_REC);
    }

    g_activeFile = LittleFS.open(PATH_TMP_REC, FILE_WRITE);
    if (!g_activeFile) {
        setErrorMsg("Nao foi possivel criar arquivo na Flash.");
        g_state = RecordingState::ERROR;
        return false;
    }

    g_activeRecordingId = g_nextRecordingId;

    RecordingFileHeader initHdr = {};
    initHdr.magic        = RECORDING_FILE_MAGIC;
    initHdr.version      = RECORDING_FILE_VERSION;
    initHdr.flags        = 0; // Marcado como incompleto até a validação final
    initHdr.recordingId  = g_activeRecordingId;
    initHdr.sampleRateHz = RECORDING_SAMPLE_RATE_HZ;
    initHdr.sampleCount  = 0;
    initHdr.durationMs   = 0;
    initHdr.payloadCrc32 = 0;
    initHdr.headerCrc32  = computeHeaderCrc(initHdr);

    if (g_activeFile.write(reinterpret_cast<const uint8_t *>(&initHdr), sizeof(initHdr)) != sizeof(initHdr)) {
        abortActiveRecording("Falha ao gravar cabecalho inicial.");
        return false;
    }
    g_activeFile.flush();

    g_ramCount     = 0;
    g_flushedCount = 0;
    g_startMs      = nowMs;
    g_nextSampleMs = nowMs;
    g_lastFlushMs  = nowMs;
    g_state        = RecordingState::RECORDING;
    g_storage.incompleteDetected = false;
    g_storage.incompleteBytes    = 0;
    setErrorMsg("");

    Serial.printf("[REC] Gravacao iniciada (id=%lu, 20s @ %lu Hz).\n",
                  static_cast<unsigned long>(g_activeRecordingId),
                  static_cast<unsigned long>(RECORDING_SAMPLE_RATE_HZ));
    return true;
}

void update(uint32_t nowMs,
            const Gy91ImuData &imuData,
            bool imuConnected,
            bool bmpReady,
            float bmpTempC,
            float bmpPressHpa,
            float bmpAltM) {
    if (g_state != RecordingState::RECORDING) {
        return;
    }

    const uint32_t elapsed = nowMs - g_startMs;

    // Captura amostras respeitando o período de 100 ms (10 Hz) sem bloqueio
    if (g_ramCount < RECORDING_MAX_SAMPLES &&
        static_cast<int32_t>(nowMs - g_nextSampleMs) >= 0) {
        SensorSample &s = g_ramSamples[g_ramCount];
        memset(&s, 0, sizeof(s));

        s.timestamp_ms = elapsed;
        if (imuConnected) {
            s.ax = imuData.ax_g;
            s.ay = imuData.ay_g;
            s.az = imuData.az_g;
            s.gx = imuData.gx_dps;
            s.gy = imuData.gy_dps;
            s.gz = imuData.gz_dps;
            if (imuData.mag_valid) {
                s.mx = imuData.mx_uT;
                s.my = imuData.my_uT;
                s.mz = imuData.mz_uT;
                s.flags |= SAMPLE_FLAG_MAG_VALID;
            } else {
                s.mx = NAN;
                s.my = NAN;
                s.mz = NAN;
            }
        } else {
            s.ax = s.ay = s.az = NAN;
            s.gx = s.gy = s.gz = NAN;
            s.mx = s.my = s.mz = NAN;
        }

        if (bmpReady) {
            s.temperature = bmpTempC;
            s.pressure    = bmpPressHpa;
            s.altitude    = bmpAltM;
            s.flags |= SAMPLE_FLAG_BMP_VALID;
        } else {
            s.temperature = imuConnected ? imuData.imu_temp_c : NAN;
            s.pressure    = NAN;
            s.altitude    = NAN;
        }

        ++g_ramCount;
        g_nextSampleMs += RECORDING_SAMPLE_PERIOD_MS;

        // Evita disparo em rajada caso ocorra atraso pontual no loop
        if (static_cast<int32_t>(nowMs - g_nextSampleMs) > static_cast<int32_t>(RECORDING_SAMPLE_PERIOD_MS * 2)) {
            g_nextSampleMs = nowMs + RECORDING_SAMPLE_PERIOD_MS;
        }
    }

    // Grava na Flash em blocos aproximados de 500 ms (nunca amostra a amostra)
    if ((nowMs - g_lastFlushMs >= RECORDING_FLUSH_PERIOD_MS) && (g_ramCount > g_flushedCount)) {
        g_lastFlushMs = nowMs;
        if (!flushPendingSamplesToFlash()) {
            abortActiveRecording("Erro ao gravar bloco periodico na Flash.");
            return;
        }
    }

    // Critério de término: 20 segundos decorridos ou buffer completo (200 amostras)
    if (g_ramCount >= RECORDING_MAX_SAMPLES ||
        (elapsed >= RECORDING_DURATION_MS && g_ramCount > 0)) {
        finalizeRecording(nowMs);
    }
}

bool isRecordingActive() {
    return g_state == RecordingState::RECORDING || g_state == RecordingState::FINALIZING;
}

bool recoverLastRecording() {
    if (isRecordingActive()) {
        return false;
    }
    refreshStorageInfo();
    return g_storage.hasValidRecording;
}

RecordingStatus getStatus() {
    RecordingStatus st;
    st.state            = g_state;
    st.targetDurationMs = RECORDING_DURATION_MS;
    st.maxSamples       = RECORDING_MAX_SAMPLES;
    st.flushedCount     = g_flushedCount;
    st.activeRecordingId = g_activeRecordingId;

    if (g_state == RecordingState::RECORDING) {
        const uint32_t elapsed = millis() - g_startMs;
        st.elapsedMs   = (elapsed > RECORDING_DURATION_MS) ? RECORDING_DURATION_MS : elapsed;
        st.sampleCount = g_ramCount;
    } else if (g_state == RecordingState::FINALIZING) {
        st.elapsedMs   = RECORDING_DURATION_MS;
        st.sampleCount = g_ramCount;
    } else if (g_state == RecordingState::COMPLETED) {
        st.elapsedMs   = g_storage.hasValidRecording ? g_storage.lastHeader.durationMs : RECORDING_DURATION_MS;
        st.sampleCount = g_storage.hasValidRecording ? g_storage.lastHeader.sampleCount : g_ramCount;
    } else {
        st.elapsedMs   = 0;
        st.sampleCount = g_storage.hasValidRecording ? g_storage.lastHeader.sampleCount : 0;
    }

    st.hasValidRecording  = g_storage.hasValidRecording;
    st.lastRecordingId    = g_storage.lastHeader.recordingId;
    st.lastSampleCount    = g_storage.lastHeader.sampleCount;
    st.lastDurationMs     = g_storage.lastHeader.durationMs;
    st.lastCrc32          = g_storage.lastHeader.payloadCrc32;
    st.incompleteDetected = g_storage.incompleteDetected;
    st.incompleteBytes    = g_storage.incompleteBytes;
    st.corruptedDetected  = g_storage.corruptedDetected;
    st.flashTotalBytes    = g_storage.totalBytes;
    st.flashUsedBytes     = g_storage.usedBytes;
    st.flashFreeBytes     = g_storage.freeBytes;
    snprintf(st.lastError, sizeof(st.lastError), "%s", g_lastError);
    return st;
}

const char *stateToString(RecordingState state) {
    switch (state) {
        case RecordingState::IDLE:       return "IDLE";
        case RecordingState::RECORDING:  return "RECORDING";
        case RecordingState::FINALIZING: return "FINALIZING";
        case RecordingState::COMPLETED:  return "COMPLETED";
        case RecordingState::ERROR:      return "ERROR";
        default:                         return "UNKNOWN";
    }
}

bool openLastRecordingForRead(fs::File &outFile, RecordingFileHeader &outHeader) {
    if (isRecordingActive()) {
        return false;
    }
    if (!verifyFileIntegrity(PATH_LAST_REC, outHeader)) {
        refreshStorageInfo();
        return false;
    }
    outFile = LittleFS.open(PATH_LAST_REC, FILE_READ);
    if (!outFile) {
        return false;
    }
    if (!outFile.seek(sizeof(RecordingFileHeader))) {
        outFile.close();
        return false;
    }
    return true;
}

const char *csvHeaderLine() {
    return "timestamp_ms,ax,ay,az,gx,gy,gz,mx,my,mz,temperature,pressure,altitude\r\n";
}

size_t formatSampleCsvRow(const SensorSample &s, char *buf, size_t bufSize) {
    if (buf == nullptr || bufSize == 0) {
        return 0;
    }

    auto fmtFloat = [](float val, const char *fmt, char *out, size_t outSize) {
        if (isnan(val) || isinf(val)) {
            out[0] = '\0';
        } else {
            snprintf(out, outSize, fmt, static_cast<double>(val));
        }
    };

    char ax[16], ay[16], az[16];
    char gx[16], gy[16], gz[16];
    char mx[16], my[16], mz[16];
    char temp[16], press[16], alt[16];

    fmtFloat(s.ax, "%.5f", ax, sizeof(ax));
    fmtFloat(s.ay, "%.5f", ay, sizeof(ay));
    fmtFloat(s.az, "%.5f", az, sizeof(az));
    fmtFloat(s.gx, "%.3f", gx, sizeof(gx));
    fmtFloat(s.gy, "%.3f", gy, sizeof(gy));
    fmtFloat(s.gz, "%.3f", gz, sizeof(gz));

    if (s.flags & SAMPLE_FLAG_MAG_VALID) {
        fmtFloat(s.mx, "%.2f", mx, sizeof(mx));
        fmtFloat(s.my, "%.2f", my, sizeof(my));
        fmtFloat(s.mz, "%.2f", mz, sizeof(mz));
    } else {
        mx[0] = my[0] = mz[0] = '\0';
    }

    fmtFloat(s.temperature, "%.2f", temp, sizeof(temp));

    if (s.flags & SAMPLE_FLAG_BMP_VALID) {
        fmtFloat(s.pressure, "%.3f", press, sizeof(press));
        fmtFloat(s.altitude, "%.2f", alt, sizeof(alt));
    } else {
        press[0] = alt[0] = '\0';
    }

    const int n = snprintf(
        buf, bufSize,
        "%lu,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\r\n",
        static_cast<unsigned long>(s.timestamp_ms),
        ax, ay, az,
        gx, gy, gz,
        mx, my, mz,
        temp, press, alt
    );

    if (n < 0) {
        buf[0] = '\0';
        return 0;
    }
    return (static_cast<size_t>(n) >= bufSize) ? (bufSize - 1) : static_cast<size_t>(n);
}

} // namespace Recording
