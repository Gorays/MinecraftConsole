#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace newauth {

struct ECKeyPair {
    int               bitSize;
    std::vector<uint8_t> privateBlob;
    std::vector<uint8_t> publicBlob;
    std::vector<uint8_t> x;
    std::vector<uint8_t> y;
    std::vector<uint8_t> publicKeyDER;
};

ECKeyPair GenerateP256KeyPair();
ECKeyPair GenerateP384KeyPair();

std::vector<uint8_t> SignSHA256P256(const ECKeyPair& kp,
                                     const uint8_t*   data,
                                     size_t           len);

std::string Base64Encode(const uint8_t* data, size_t len);
std::string Base64Encode(const std::vector<uint8_t>& data);

std::string Base64UrlEncode(const uint8_t* data, size_t len);
std::string Base64UrlEncode(const std::vector<uint8_t>& data);

std::string BuildProofKeyJson(const ECKeyPair& p256);

std::string BuildXblSignatureHeader(const ECKeyPair&   p256,
                                     const std::string& method,
                                     const std::string& urlPath,
                                     const std::string& body,
                                     const std::string& authHdr = "");

std::string GenerateUUID();

std::vector<uint8_t> Base64Decode(const std::string& b64);
std::string Base64DecodeStr(const std::string& b64);

std::vector<uint8_t> ComputeMD5(const void* data, size_t len);

std::vector<uint8_t> BuildSubjectPublicKeyInfoDER(
    int bitSize,
    const std::vector<uint8_t>& x,
    const std::vector<uint8_t>& y);

}
