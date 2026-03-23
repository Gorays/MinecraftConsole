#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace MCAuth {

// Raw ECDSA key pair stored as BCrypt key blobs.
struct ECKeyPair {
    int               bitSize;        // 256 or 384
    std::vector<uint8_t> privateBlob; // BCRYPT_ECCPRIVATE_BLOB
    std::vector<uint8_t> publicBlob;  // BCRYPT_ECCPUBLIC_BLOB
    // Raw coordinates extracted from publicBlob (each cbKey bytes, big-endian)
    std::vector<uint8_t> x;
    std::vector<uint8_t> y;
    // SubjectPublicKeyInfo DER encoding of the public key (base64 for MC APIs)
    std::vector<uint8_t> publicKeyDER;
};

// Generate fresh key pairs
ECKeyPair GenerateP256KeyPair();
ECKeyPair GenerateP384KeyPair();

// ECDSA-SHA256 over `data`, returns 64-byte P1363 signature (r||s)
std::vector<uint8_t> SignSHA256P256(const ECKeyPair& kp,
                                     const uint8_t*   data,
                                     size_t           len);

// Base64 (standard alphabet, with padding)
std::string Base64Encode(const uint8_t* data, size_t len);
std::string Base64Encode(const std::vector<uint8_t>& data);

// Base64url (no padding, url-safe alphabet)
std::string Base64UrlEncode(const uint8_t* data, size_t len);
std::string Base64UrlEncode(const std::vector<uint8_t>& data);

// Build the JWK ProofKey JSON fragment for a P-256 key:
// {"kty":"EC","alg":"ES256","crv":"P-256","use":"sig","x":"...","y":"..."}
std::string BuildProofKeyJson(const ECKeyPair& p256);

// Build the XBL "Signature" header value.
// Constructs the signed payload, signs it with the P-256 device key,
// and returns the Base64-encoded header blob.
//   method   : "POST"
//   urlPath  : "/device/authenticate" (path + query if any)
//   body     : raw request body bytes
//   authHdr  : value of Authorization header (empty string if none)
std::string BuildXblSignatureHeader(const ECKeyPair&   p256,
                                     const std::string& method,
                                     const std::string& urlPath,
                                     const std::string& body,
                                     const std::string& authHdr = "");

// Random UUID v4 string (lowercase, dashed)
std::string GenerateUUID();

// Base64 decode (standard alphabet)
std::vector<uint8_t> Base64Decode(const std::string& b64);
std::string Base64DecodeStr(const std::string& b64);

// MD5 hash using Windows BCrypt
std::vector<uint8_t> ComputeMD5(const void* data, size_t len);

// Build SubjectPublicKeyInfo DER for an EC public key (P-256 or P-384)
std::vector<uint8_t> BuildSubjectPublicKeyInfoDER(
    int bitSize,
    const std::vector<uint8_t>& x,
    const std::vector<uint8_t>& y);

} // namespace MCAuth
