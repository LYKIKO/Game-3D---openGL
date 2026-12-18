// src/SettingsIO.h
#pragma once
#include <string>
#include "Settings.h"

struct UiPrefsSave {
    int   accentIndex   = 0;
    bool  useAutoScale  = true;
    float userUiScale   = 1.0f;
    bool  compactHud    = false;
    bool  showFpsGraph  = true;
    bool  showKeyHints  = true;
    bool  reducedMotion = false;
};

namespace SettingsIO {
    std::string DefaultPath();
    bool Save(const Settings& settings, const UiPrefsSave* uiPrefs = nullptr,
              const std::string& path = DefaultPath());
    bool Load(Settings& settings, UiPrefsSave* uiPrefs = nullptr,
              const std::string& path = DefaultPath());
}