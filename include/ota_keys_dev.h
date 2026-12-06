#ifndef TANKVIEW_OTA_KEYS_DEV_H
#define TANKVIEW_OTA_KEYS_DEV_H

// TankView 2.0 — Development/Staging ECDSA P-256 (secp256r1) Public Verification Key
// PUBLIC KEY ONLY — private signing key stays strictly outside source control (.keys/).
// Production builds (-DTANKVIEW_PROD_BUILD=1) NEVER trust this development key.
namespace tankview {
namespace ota {

constexpr const char* kDevOtaVerifyKeyId = "tv2-dev-ecdsa-p256-v1";
constexpr const char* kDevOtaVerifyKeyFp = "bcc0432c0789185e6af7eee3f43d73abe78599c85f55013dda8486aa829a1cb3";
constexpr const char kDevOtaVerifyPublicKeyPem[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEuBsn1EYZyZpRfpgU6/X9Od1CvQ70\n"
    "3rFqwatb5cMxBmqT6tT0QrxY97+wmCMJbV8XvWPK05X6zD8Ues4wV/F3yQ==\n"
    "-----END PUBLIC KEY-----\n";

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_OTA_KEYS_DEV_H
