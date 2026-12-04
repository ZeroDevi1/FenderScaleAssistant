#include "somf/diagnostics.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sstream>

namespace somf {

namespace {

constexpr wchar_t kLogFileName[] = L"StudioOneModFramework.log";
constexpr wchar_t kHealthReportFileName[] = L"StudioOneModFramework.health.json";
constexpr wchar_t kDisableLogMarkerName[] = L"disable_log";
constexpr wchar_t kSettingsNoLogMarkerName[] = L"StudioOneModFramework.nolog";
constexpr wchar_t kLegacyNoLogMarkerName[] = L"FenderScaleAssistant.nolog";

std::atomic<bool> g_loggingEnabled{true};
std::wstring g_logFilePath;
std::wstring g_healthReportPath;
std::mutex g_logMutex;
std::mutex g_healthMutex;
std::vector<ModHealthRecord> g_healthRecords;

bool FileExists(const std::wstring& path) noexcept {
    if (path.empty()) {
        return false;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool CheckEnvLogOverride(const wchar_t* envName, bool& outEnabled) noexcept {
    wchar_t envBuf[16] = {};
    const DWORD len = GetEnvironmentVariableW(envName, envBuf, static_cast<DWORD>(std::size(envBuf)));
    if (len == 0 || len >= std::size(envBuf)) {
        return false;
    }
    if (_wcsicmp(envBuf, L"1") == 0 || _wcsicmp(envBuf, L"true") == 0 || _wcsicmp(envBuf, L"on") == 0) {
        outEnabled = true;
        return true;
    }
    if (_wcsicmp(envBuf, L"0") == 0 || _wcsicmp(envBuf, L"false") == 0 || _wcsicmp(envBuf, L"off") == 0) {
        outEnabled = false;
        return true;
    }
    return false;
}

bool DetectLoggingEnabled(const std::wstring& extDir, const std::wstring& settingsDir) noexcept {
    bool overrideVal = true;
    if (CheckEnvLogOverride(L"SOMF_ENABLE_LOG", overrideVal)) {
        return overrideVal;
    }
    if (CheckEnvLogOverride(L"FSA_ENABLE_LOG", overrideVal)) {
        return overrideVal;
    }
    if (!extDir.empty() && FileExists(extDir + L"\\" + kDisableLogMarkerName)) {
        return false;
    }
    if (!settingsDir.empty() &&
        (FileExists(settingsDir + L"\\" + kSettingsNoLogMarkerName) ||
         FileExists(settingsDir + L"\\" + kLegacyNoLogMarkerName))) {
        return false;
    }
    return true;
}

std::string EscapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) >= 0x20) {
                    out += c;
                }
                break;
        }
    }
    return out;
}

} // namespace

void Diagnostics::Initialize(const std::wstring& extensionDir, const std::wstring& settingsDir) {
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        g_logFilePath = settingsDir.empty() ? std::wstring() : (settingsDir + L"\\" + kLogFileName);
        g_healthReportPath = settingsDir.empty() ? std::wstring() : (settingsDir + L"\\" + kHealthReportFileName);
    }
    {
        std::lock_guard<std::mutex> lock(g_healthMutex);
        g_healthRecords.clear();
    }
    g_loggingEnabled.store(DetectLoggingEnabled(extensionDir, settingsDir), std::memory_order_release);
}

void Diagnostics::Shutdown() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_loggingEnabled.store(false, std::memory_order_release);
}

bool Diagnostics::IsFileLoggingEnabled() noexcept {
    return g_loggingEnabled.load(std::memory_order_acquire);
}

void Diagnostics::Log(const char* message) {
    if (!message || !g_loggingEnabled.load(std::memory_order_acquire)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFilePath.empty()) {
        return;
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char prefix[64] = {};
    snprintf(prefix, sizeof(prefix), "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [SOMF] ",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    std::ofstream out(g_logFilePath, std::ios::binary | std::ios::app);
    if (out) {
        out << prefix << message << "\r\n";
    }
}

void Diagnostics::LogFormat(const char* fmt, ...) {
    if (!fmt || !g_loggingEnabled.load(std::memory_order_acquire)) {
        return;
    }
    char buffer[1024] = {};
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    Log(buffer);
}

void Diagnostics::ReportModHealth(const ModHealthRecord& record) {
    std::lock_guard<std::mutex> lock(g_healthMutex);
    for (auto& existing : g_healthRecords) {
        if (existing.modId == record.modId) {
            existing = record;
            return;
        }
    }
    g_healthRecords.push_back(record);
}

std::vector<ModHealthRecord> Diagnostics::SnapshotHealth() {
    std::lock_guard<std::mutex> lock(g_healthMutex);
    return g_healthRecords;
}

void Diagnostics::WriteHealthReportFile() {
    if (!g_loggingEnabled.load(std::memory_order_acquire)) {
        return;
    }
    std::wstring path;
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        path = g_healthReportPath;
    }
    if (path.empty()) {
        return;
    }
    const auto records = SnapshotHealth();
    std::ostringstream oss;
    oss << "{\n  \"framework\": \"StudioOneModFramework\",\n  \"mods\": [\n";
    for (size_t i = 0; i < records.size(); ++i) {
        const auto& r = records[i];
        oss << "    {\n"
            << "      \"id\": \"" << EscapeJson(r.modId) << "\",\n"
            << "      \"name\": \"" << EscapeJson(r.displayName) << "\",\n"
            << "      \"status\": \"" << StatusToString(r.status) << "\",\n"
            << "      \"installedHooks\": " << r.installedHooks << ",\n"
            << "      \"abiChecksPassed\": " << r.abiChecksPassed << ",\n"
            << "      \"abiChecksTotal\": " << r.abiChecksTotal << ",\n"
            << "      \"detail\": \"" << EscapeJson(r.detail) << "\"\n"
            << "    }" << (i + 1 < records.size() ? "," : "") << "\n";
    }
    oss << "  ]\n}\n";

    std::lock_guard<std::mutex> lock(g_logMutex);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (out) {
        const std::string text = oss.str();
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    }
}

const char* Diagnostics::StatusToString(ModHealthStatus status) noexcept {
    switch (status) {
        case ModHealthStatus::Registered: return "registered";
        case ModHealthStatus::Active: return "active";
        case ModHealthStatus::Degraded: return "degraded";
        case ModHealthStatus::Skipped: return "skipped";
        case ModHealthStatus::Disabled: return "disabled";
        case ModHealthStatus::Failed: return "failed";
        default: return "unknown";
    }
}

} // namespace somf
