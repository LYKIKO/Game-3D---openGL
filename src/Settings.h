// src/Settings.h
#pragma once
#include <string>

enum class GraphicsPreset { Low, Medium, High, Ultra, Cinematic, Custom, Auto };
enum class DisplayMode { Windowed, BorderlessFullscreen, ExclusiveFullscreen };
enum class UpscalerType { None_Native, SpatialSharpen_FSR1, NVIDIA_DLSS, NVIDIA_DLAA };

struct Settings {
    GraphicsPreset preset = GraphicsPreset::Auto;
    DisplayMode displayMode = DisplayMode::Windowed;

    int displayWidth = 1920;
    int displayHeight = 1080;
    float renderScale = 1.0f; // 0.5, 0.67, 0.75, 1.0, 1.25, 1.5, 2.0

    int shadowResolution = 2048;
    int msaaSamples = 4;
    float renderDistance = 500.0f; // Camera far-plane draw distance (100m - 2000m)
    float fogDensity = 0.008f;
    bool enableBloom = true;
    bool enableSSAO = true;
    bool enableVSync = true;
    int fpsLimit = 0; // 0 = unlimited

    UpscalerType upscaler = UpscalerType::None_Native;
    bool dlssAvailable = false;

    void ApplyPreset(GraphicsPreset p);
    void AutoDetectGPU();
    void Load(const std::string& path);
    void Save(const std::string& path) const;
};