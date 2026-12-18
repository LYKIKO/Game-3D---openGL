#include "SaveSystem.h"
#include "DeveloperMode.h"
#include "Character.h"
#include "Camera.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {
constexpr uint32_t kMagic   = 0x53415645; // 'SAVE'
constexpr uint32_t kVersion = 1;
}

void SaveSystem::EnsureDataDirectory() {
    std::error_code ec;
    if (!fs::exists(SAVE_DIR, ec)) {
        fs::create_directories(SAVE_DIR, ec);
    }
}

std::string SaveSystem::GetDeviceKey() {
    std::string raw = "RemyEngine-DeviceSalt-v1::";

#ifdef _WIN32
    char buf[256] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueA(HKEY_LOCAL_MACHINE,
                     "SOFTWARE\\Microsoft\\Cryptography",
                     "MachineGuid",
                     RRF_RT_REG_SZ,
                     nullptr,
                     buf,
                     &size) == ERROR_SUCCESS) {
        raw += buf;
    } else {
        char compName[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD compSize = sizeof(compName);
        if (GetComputerNameA(compName, &compSize)) {
            raw += compName;
        }
    }
#else
    std::ifstream mid("/etc/machine-id");
    if (mid.is_open()) {
        std::string id;
        std::getline(mid, id);
        raw += id;
    } else {
        raw += "POSIX-Fallback-Device";
    }
#endif

    // Derive a 32-byte key string from hash mixing
    uint32_t h1 = Fnv1aHash(reinterpret_cast<const uint8_t*>(raw.data()), raw.size());
    std::string reversed(raw.rbegin(), raw.rend());
    uint32_t h2 = Fnv1aHash(reinterpret_cast<const uint8_t*>(reversed.data()), reversed.size());

    std::ostringstream oss;
    oss << std::hex << h1 << h2 << raw;
    return oss.str();
}

uint32_t SaveSystem::Fnv1aHash(const uint8_t* data, size_t len) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < len; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

void SaveSystem::CryptBuffer(std::vector<uint8_t>& buf, const std::string& key) {
    if (key.empty() || buf.empty()) return;
    uint8_t prev = 0xA5;
    for (size_t i = 0; i < buf.size(); ++i) {
        uint8_t k = static_cast<uint8_t>(key[i % key.size()]);
        uint8_t r = static_cast<uint8_t>((i * 31u + 17u) & 0xFFu);
        uint8_t mask = static_cast<uint8_t>(k ^ r ^ prev);
        buf[i] ^= mask;
        prev = static_cast<uint8_t>((prev + k + 7u) & 0xFFu);
    }
}

bool SaveSystem::WriteEncryptedFile(const std::string& path, const std::string& plaintext) {
    EnsureDataDirectory();

    std::vector<uint8_t> payload(plaintext.begin(), plaintext.end());
    uint32_t checksum = Fnv1aHash(payload.data(), payload.size());

    std::string key = GetDeviceKey();
    CryptBuffer(payload, key);

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        std::cerr << "[SAVE] Failed to open file for writing: " << path << "\n";
        return false;
    }

    uint32_t payloadSize = static_cast<uint32_t>(payload.size());
    out.write(reinterpret_cast<const char*>(&kMagic), sizeof(kMagic));
    out.write(reinterpret_cast<const char*>(&kVersion), sizeof(kVersion));
    out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out.write(reinterpret_cast<const char*>(&payloadSize), sizeof(payloadSize));
    if (payloadSize > 0) {
        out.write(reinterpret_cast<const char*>(payload.data()), payloadSize);
    }
    return out.good();
}

bool SaveSystem::ReadEncryptedFile(const std::string& path, std::string& outPlaintext) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return false;
    }

    uint32_t magic = 0, version = 0, storedChecksum = 0, payloadSize = 0;
    in.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    in.read(reinterpret_cast<char*>(&version), sizeof(version));
    in.read(reinterpret_cast<char*>(&storedChecksum), sizeof(storedChecksum));
    in.read(reinterpret_cast<char*>(&payloadSize), sizeof(payloadSize));

    if (!in.good() || magic != kMagic || version != kVersion) {
        std::cerr << "[SAVE] Invalid or corrupted save header: " << path << "\n";
        return false;
    }

    std::vector<uint8_t> payload(payloadSize);
    if (payloadSize > 0) {
        in.read(reinterpret_cast<char*>(payload.data()), payloadSize);
        if (!in.good()) {
            std::cerr << "[SAVE] Truncated save payload: " << path << "\n";
            return false;
        }
    }

    std::string key = GetDeviceKey();
    CryptBuffer(payload, key);

    uint32_t calcChecksum = Fnv1aHash(payload.data(), payload.size());
    if (calcChecksum != storedChecksum) {
        std::cerr << "[SAVE] Decryption failed (wrong device or tampered file): " << path << "\n";
        return false;
    }

    outPlaintext.assign(payload.begin(), payload.end());
    return true;
}

bool SaveSystem::SaveWorld(const DeveloperMode& devMode, const std::string& path) {
    std::ostringstream out;
    out << "ENV "
        << devMode.env.sunDirection.x << " " << devMode.env.sunDirection.y << " " << devMode.env.sunDirection.z << " "
        << devMode.env.sunColor.x << " " << devMode.env.sunColor.y << " " << devMode.env.sunColor.z << " " << devMode.env.sunColor.w << " "
        << devMode.env.fogColorDens.x << " " << devMode.env.fogColorDens.y << " " << devMode.env.fogColorDens.z << " " << devMode.env.fogColorDens.w << "\n";
    out << "COUNT " << devMode.objects.size() << "\n";
    for (const auto& o : devMode.objects) {
        out << "OBJ\n";
        out << o.name << "\n";
        out << o.sourceFile << "\n";
        out << o.assetName << "\n";
        out << o.position.x << " " << o.position.y << " " << o.position.z << "\n";
        out << o.rotation.x << " " << o.rotation.y << " " << o.rotation.z << "\n";
        out << o.scale.x << " " << o.scale.y << " " << o.scale.z << "\n";
        out << o.colorTint.x << " " << o.colorTint.y << " " << o.colorTint.z << " " << o.colorTint.w << "\n";
        out << o.materialParams.x << " " << o.materialParams.y << " " << o.materialParams.z << " " << o.materialParams.w << "\n";
        out << o.customVec4.x << " " << o.customVec4.y << " " << o.customVec4.z << " " << o.customVec4.w << "\n";
        out << "COLLIDE " << (o.collisionEnabled ? 1 : 0) << "\n";
    }
    if (WriteEncryptedFile(path, out.str())) {
        std::cout << "[SAVE] Encrypted world saved (" << devMode.objects.size() << " objs) -> " << path << "\n";
        return true;
    }
    return false;
}

bool SaveSystem::LoadWorld(DeveloperMode& devMode, const std::string& path) {
    std::string plaintext;
    if (!ReadEncryptedFile(path, plaintext)) {
        return false;
    }

    std::istringstream in(plaintext);
    std::string tag;
    devMode.objects.clear();
    devMode.selectedIndex = -1;
    int nextId = 1;

    while (in >> tag) {
        if (tag == "ENV") {
            in >> devMode.env.sunDirection.x >> devMode.env.sunDirection.y >> devMode.env.sunDirection.z
               >> devMode.env.sunColor.x >> devMode.env.sunColor.y >> devMode.env.sunColor.z >> devMode.env.sunColor.w
               >> devMode.env.fogColorDens.x >> devMode.env.fogColorDens.y >> devMode.env.fogColorDens.z >> devMode.env.fogColorDens.w;
        } else if (tag == "COUNT") {
            size_t count = 0;
            in >> count;
        } else if (tag == "OBJ") {
            std::string dummy;
            std::getline(in, dummy);
            DevObject o;
            o.id = nextId++;
            std::getline(in, o.name);
            std::getline(in, o.sourceFile);
            std::getline(in, o.assetName);
            in >> o.position.x >> o.position.y >> o.position.z
               >> o.rotation.x >> o.rotation.y >> o.rotation.z
               >> o.scale.x >> o.scale.y >> o.scale.z
               >> o.colorTint.x >> o.colorTint.y >> o.colorTint.z >> o.colorTint.w
               >> o.materialParams.x >> o.materialParams.y >> o.materialParams.z >> o.materialParams.w
               >> o.customVec4.x >> o.customVec4.y >> o.customVec4.z >> o.customVec4.w;

            for (size_t i = 0; i < devMode.assets.size(); ++i) {
                if (devMode.assets[i].sourceFile == o.sourceFile &&
                    devMode.assets[i].name == o.assetName) {
                    o.assetIndex = static_cast<int>(i);
                    break;
                }
            }
            devMode.objects.push_back(std::move(o));
        } else if (tag == "COLLIDE") {
            int enabled = 1;
            in >> enabled;
            if (!devMode.objects.empty()) {
                devMode.objects.back().collisionEnabled = (enabled != 0);
            }
        }
    }

    devMode.RefreshColliders();
    std::cout << "[SAVE] Encrypted world loaded (" << devMode.objects.size() << " objs) <- " << path << "\n";
    return true;
}

bool SaveSystem::SaveCharacter(const Character& remy, const Camera& camera, const std::string& path) {
    std::ostringstream out;
    out << "POS " << remy.position.x << " " << remy.position.y << " " << remy.position.z << "\n";
    out << "YAW " << remy.yaw << "\n";
    out << "VEL " << remy.velocity.x << " " << remy.velocity.y << " " << remy.velocity.z << "\n";
    out << "CAM " << camera.yaw << " " << camera.pitch << " " << static_cast<int>(camera.GetMode()) << "\n";

    if (WriteEncryptedFile(path, out.str())) {
        std::cout << "[SAVE] Encrypted character saved -> " << path << "\n";
        return true;
    }
    return false;
}

bool SaveSystem::LoadCharacter(Character& remy, Camera& camera, const std::string& path) {
    std::string plaintext;
    if (!ReadEncryptedFile(path, plaintext)) {
        return false;
    }

    std::istringstream in(plaintext);
    std::string tag;
    while (in >> tag) {
        if (tag == "POS") {
            in >> remy.position.x >> remy.position.y >> remy.position.z;
        } else if (tag == "YAW") {
            in >> remy.yaw;
        } else if (tag == "VEL") {
            in >> remy.velocity.x >> remy.velocity.y >> remy.velocity.z;
        } else if (tag == "CAM") {
            int modeInt = 1;
            in >> camera.yaw >> camera.pitch >> modeInt;
            camera.SetMode(static_cast<CameraMode>(modeInt), true);
        }
    }

    camera.SnapTo(remy.position, remy.characterHeight);
    std::cout << "[SAVE] Encrypted character loaded <- " << path << "\n";
    return true;
}

bool SaveSystem::SaveAll(const DeveloperMode& devMode, const Character& remy, const Camera& camera) {
    bool okWorld = SaveWorld(devMode);
    bool okChar  = SaveCharacter(remy, camera);
    return okWorld && okChar;
}

bool SaveSystem::LoadAll(DeveloperMode& devMode, Character& remy, Camera& camera) {
    bool okWorld = LoadWorld(devMode);
    bool okChar  = LoadCharacter(remy, camera);
    return okWorld || okChar;
}

void SaveSystem::UpdateAutoSave(float dt, const DeveloperMode& devMode,
                                const Character& remy, const Camera& camera) {
    if (!autoSaveEnabled) return;
    m_AutoSaveTimer += dt;
    if (m_AutoSaveTimer >= autoSaveInterval) {
        m_AutoSaveTimer = 0.0f;
        SaveAll(devMode, remy, camera);
    }
}