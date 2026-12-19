// src/SettingsIO.cpp
#include "SettingsIO.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {
    int ClampPreset(int v) {
        return (v >= 0 && v <= 6) ? v : static_cast<int>(GraphicsPreset::High);
    }
    int ClampShadowRes(int v) {
        if (v == 1024 || v == 2048 || v == 4096) return v;
        return 2048;
    }
}

namespace SettingsIO {

std::string DefaultPath() {
#ifdef _WIN32
    const char* appData = std::getenv("APPDATA");
    if (appData && *appData) {
        return (fs::path(appData) / "Remy3D" / "graphics_settings.cfg").string();
    }
#else
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return (fs::path(home) / ".config" / "remy3d" / "graphics_settings.cfg").string();
    }
#endif
    return "graphics_settings.cfg";
}

bool Save(const Settings& s, const UiPrefsSave* ui, const std::string& path) {
    std::error_code ec;
    fs::path target(path);
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
    }

    fs::path tmp = target;
    tmp += ".tmp";

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;

        out << "version=1\n";
        out << "preset=" << static_cast<int>(s.preset) << "\n";
        out << "render_scale=" << s.renderScale << "\n";
        out << "render_distance=" << s.renderDistance << "\n";
        out << "shadow_resolution=" << s.shadowResolution << "\n";
        out << "enable_bloom=" << (s.enableBloom ? 1 : 0) << "\n";
        out << "enable_vsync=" << (s.enableVSync ? 1 : 0) << "\n";
        out << "fog_density=" << s.fogDensity << "\n";
        out << "fps_limit=" << s.fpsLimit << "\n";

        if (ui) {
            out << "ui_accent=" << ui->accentIndex << "\n";
            out << "ui_auto_scale=" << (ui->useAutoScale ? 1 : 0) << "\n";
            out << "ui_scale=" << ui->userUiScale << "\n";
            out << "ui_compact_hud=" << (ui->compactHud ? 1 : 0) << "\n";
            out << "ui_fps_graph=" << (ui->showFpsGraph ? 1 : 0) << "\n";
            out << "ui_key_hints=" << (ui->showKeyHints ? 1 : 0) << "\n";
            out << "ui_reduced_motion=" << (ui->reducedMotion ? 1 : 0) << "\n";
        }
        out.flush();
        if (!out.good()) return false;
    }

    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(target, ec);
        ec.clear();
        fs::rename(tmp, target, ec);
        if (ec) {
            fs::remove(tmp, ec);
            return false;
        }
    }
    return true;
}

bool Load(Settings& s, UiPrefsSave* ui, const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;

    int presetVal = static_cast<int>(s.preset);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        if (key == "preset")                 presetVal = std::atoi(val.c_str());
        else if (key == "render_scale")      s.renderScale = static_cast<float>(std::atof(val.c_str()));
        else if (key == "render_distance")   s.renderDistance = static_cast<float>(std::atof(val.c_str()));
        else if (key == "shadow_resolution") s.shadowResolution = std::atoi(val.c_str());
        else if (key == "enable_bloom")      s.enableBloom = (std::atoi(val.c_str()) != 0);
        else if (key == "enable_vsync")      s.enableVSync = (std::atoi(val.c_str()) != 0);
        else if (key == "fog_density")       s.fogDensity = static_cast<float>(std::atof(val.c_str()));
        else if (key == "fps_limit")         s.fpsLimit = std::atoi(val.c_str());
        else if (ui && key == "ui_accent")         ui->accentIndex = std::atoi(val.c_str());
        else if (ui && key == "ui_auto_scale")     ui->useAutoScale = (std::atoi(val.c_str()) != 0);
        else if (ui && key == "ui_scale")          ui->userUiScale = static_cast<float>(std::atof(val.c_str()));
        else if (ui && key == "ui_compact_hud")    ui->compactHud = (std::atoi(val.c_str()) != 0);
        else if (ui && key == "ui_fps_graph")      ui->showFpsGraph = (std::atoi(val.c_str()) != 0);
        else if (ui && key == "ui_key_hints")      ui->showKeyHints = (std::atoi(val.c_str()) != 0);
        else if (ui && key == "ui_reduced_motion") ui->reducedMotion = (std::atoi(val.c_str()) != 0);
    }

    s.preset = static_cast<GraphicsPreset>(ClampPreset(presetVal));
    s.renderScale = std::isfinite(s.renderScale) ? std::clamp(s.renderScale, 0.50f, 2.00f) : 1.0f;
    s.renderDistance = std::isfinite(s.renderDistance) ? std::clamp(s.renderDistance, 100.0f, 2000.0f) : 500.0f;
    s.shadowResolution = ClampShadowRes(s.shadowResolution);
    s.fogDensity = std::isfinite(s.fogDensity) ? std::clamp(s.fogDensity, 0.0f, 0.03f) : 0.005f;
    s.fpsLimit = std::clamp(s.fpsLimit, 0, 240);

    if (ui) {
        ui->accentIndex = std::clamp(ui->accentIndex, 0, 3);
        ui->userUiScale = std::isfinite(ui->userUiScale) ? std::clamp(ui->userUiScale, 0.78f, 1.32f) : 1.0f;
    }
    return true;
}

} // namespace SettingsIO   