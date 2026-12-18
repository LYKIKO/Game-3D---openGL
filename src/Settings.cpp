// src/Settings.cpp
#include "Settings.h"
#include <glad/glad.h>
#include <fstream>
#include <iostream>
#include <algorithm>

void Settings::ApplyPreset(GraphicsPreset p) {
    preset = p;
    switch (p) {
        case GraphicsPreset::Low:
            shadowResolution = 1024; msaaSamples = 0; enableBloom = false; enableSSAO = false; renderScale = 0.67f; break;
        case GraphicsPreset::Medium:
            shadowResolution = 2048; msaaSamples = 2; enableBloom = true;  enableSSAO = false; renderScale = 0.75f; break;
        case GraphicsPreset::High:
            shadowResolution = 2048; msaaSamples = 4; enableBloom = true;  enableSSAO = true;  renderScale = 1.0f;  break;
        case GraphicsPreset::Ultra:
            shadowResolution = 4096; msaaSamples = 4; enableBloom = true;  enableSSAO = true;  renderScale = 1.0f;  break;
        case GraphicsPreset::Cinematic:
            shadowResolution = 4096; msaaSamples = 8; enableBloom = true;  enableSSAO = true;  renderScale = 1.25f; break;
        case GraphicsPreset::Auto:
            AutoDetectGPU(); break;
        case GraphicsPreset::Custom:
            break;
    }
}

void Settings::AutoDetectGPU() {
#ifdef HAS_NVIDIA_DLSS
    dlssAvailable = true;
#else
    dlssAvailable = false;
#endif
    const char* rendererStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    std::string gpu = rendererStr ? rendererStr : "";
    std::cout << "[GPU] Detected: " << gpu << "\n";

    if (gpu.find("RTX") != std::string::npos || gpu.find("RX 7") != std::string::npos || gpu.find("RX 8") != std::string::npos) {
        ApplyPreset(GraphicsPreset::Ultra);
    } else if (gpu.find("GTX") != std::string::npos || gpu.find("RX 6") != std::string::npos) {
        ApplyPreset(GraphicsPreset::High);
    } else {
        ApplyPreset(GraphicsPreset::Medium);
    }
    preset = GraphicsPreset::Auto;
}

void Settings::Load(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) return;
    std::string key;
    while (in >> key) {
        if (key == "width") in >> displayWidth;
        else if (key == "height") in >> displayHeight;
        else if (key == "renderScale") in >> renderScale;
        else if (key == "shadowRes") in >> shadowResolution;
        else if (key == "vsync") in >> enableVSync;
        else if (key == "fpsLimit") in >> fpsLimit;
        else if (key == "fogDensity") in >> fogDensity;
    }
}

void Settings::Save(const std::string& path) const {
    std::ofstream out(path);
    if (!out.is_open()) return;
    out << "width " << displayWidth << "\n";
    out << "height " << displayHeight << "\n";
    out << "renderScale " << renderScale << "\n";
    out << "shadowRes " << shadowResolution << "\n";
    out << "vsync " << enableVSync << "\n";
    out << "fpsLimit " << fpsLimit << "\n";
    out << "fogDensity " << fogDensity << "\n";
}