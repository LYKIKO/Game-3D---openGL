#pragma once
#include <string>
#include <vector>
#include <cstdint>

class DeveloperMode;
class Character;
class Camera;

class SaveSystem {
public:
    static constexpr const char* SAVE_DIR        = "data";
    static constexpr const char* WORLD_FILE      = "data/world.enc";
    static constexpr const char* CHARACTER_FILE  = "data/character.enc";

    // Auto-save configuration
    bool autoSaveEnabled   = true;
    float autoSaveInterval = 60.0f; // 1 minute (60 seconds)

    void SetAutoSaveInterval(float seconds) {
        autoSaveInterval = seconds;
        m_AutoSaveTimer = 0.0f;
    }

    // Ensures data/ directory exists
    static void EnsureDataDirectory();

    // Save/Load all world objects & environment to data/world.enc
    static bool SaveWorld(const DeveloperMode& devMode, const std::string& path = WORLD_FILE);
    static bool LoadWorld(DeveloperMode& devMode, const std::string& path = WORLD_FILE);

    // Save/Load character position & camera state to data/character.enc
    static bool SaveCharacter(const Character& remy, const Camera& camera,
                              const std::string& path = CHARACTER_FILE);
    static bool LoadCharacter(Character& remy, Camera& camera,
                              const std::string& path = CHARACTER_FILE);

    // Save/Load everything at once
    static bool SaveAll(const DeveloperMode& devMode, const Character& remy, const Camera& camera);
    static bool LoadAll(DeveloperMode& devMode, Character& remy, Camera& camera);

    // Call every frame in Game::Run() when Playing
    void UpdateAutoSave(float dt, const DeveloperMode& devMode,
                        const Character& remy, const Camera& camera);

    // Encryption helpers (Device-bound key + rolling stream + checksum)
    static bool WriteEncryptedFile(const std::string& path, const std::string& plaintext);
    static bool ReadEncryptedFile(const std::string& path, std::string& outPlaintext);

private:
    float m_AutoSaveTimer = 0.0f;

    static std::string GetDeviceKey();
    static uint32_t Fnv1aHash(const uint8_t* data, size_t len);
    static void CryptBuffer(std::vector<uint8_t>& buf, const std::string& key);
};