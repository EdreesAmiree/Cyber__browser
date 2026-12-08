#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace aegis {

// Portable SHA-256 (FIPS 180-4). Used for download integrity hashes so the
// implementation is small, auditable, and has no crypto-library dependency.
class Sha256 {
public:
    Sha256();
    void update(const uint8_t* data, size_t len);
    void update(const std::string& s);
    std::array<uint8_t, 32> finish();

    static std::string hexDigest(const std::string& data);
    // Returns lowercase hex digest, or "" on I/O error.
    static std::string hexDigestFile(const std::string& path);

private:
    void transform(const uint8_t* block);
    uint32_t h_[8];
    uint64_t totalLen_ = 0;
    uint8_t buf_[64];
    size_t bufLen_ = 0;
};

} // namespace aegis
