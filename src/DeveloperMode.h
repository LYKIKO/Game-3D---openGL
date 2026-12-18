#pragma once

#include "raylib.h"
#include "DevModelAssets.h"

#include <string>
#include <vector>

#ifndef REMY_ENGINE_WATER_DEFINED
#define REMY_ENGINE_WATER_DEFINED
struct EngineWater {
    Vector3 position = { 0.0f, 0.0f, 0.0f };
    Vector2 size = { 20.0f, 20.0f };
    float waveHeight = 0.25f;
    float waveSpeed = 1.2f;
    Color color = { 25, 118, 210, 180 };
};
#endif

struct DevLogEntry {
    std::string text;
    Color color = WHITE;
};

struct DevRealTelemetry {
    int fps = 0;
    float frameTimeMs = 0.0f;
    double processRamMB = 0.0;
    DevAssetStats assetStats = {};
};

class DeveloperMode {
public:
    bool enabled = false;
    DevModelAssetManager assets;
    std::vector<DevLogEntry> logs;
    std::string sceneFilePath = "dev_scene.cfg";

    void Init();
    void Shutdown();
    void Toggle();
    void Log(const std::string& msg, Color color = WHITE);

    bool IsMouseOverUI() const;
    bool IsDragging() const { return draggingObject_; }

    void Update(float dt, Camera3D& cam, std::vector<EngineWater>& waters);
    void Draw3D(const Camera3D& cam, std::vector<EngineWater>& waters);
    void DrawWorldOnly();
    void DrawUI(const Camera3D& cam, std::vector<EngineWater>& waters);

private:
    int activeTab_ = 0; // 0 = Assets, 1 = Explorer, 2 = Water, 3 = Debug
    float assetScroll_ = 0.0f;
    float explorerScroll_ = 0.0f;

    bool draggingObject_ = false;
    float dragPlaneY_ = 0.0f;
    Vector3 dragOffset_ = { 0.0f, 0.0f, 0.0f };

    DevRealTelemetry telemetry_ = {};
    float telemetryTimer_ = 0.0f;

    void SyncAssetLogs();
    void RefreshTelemetry();
    Vector3 ComputeSpawnPoint(const Camera3D& cam) const;
};