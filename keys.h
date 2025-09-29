#ifndef KEYS_H
#define KEYS_H

// Demo-only placeholders. Replace with real production keys/fingerprints.

// Public key used to verify OTA signatures (PEM). For demo this is a placeholder.
static const char OTA_PUBLIC_KEY_PEM[] = R"PEM(
-----BEGIN PUBLIC KEY-----
MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEq+0Oqg9C1i2iQf2YcT3dGm0C2Qqv
5c1Q7U2kq7R2+1Gm0g6W6+3wQF8mYF9o2q4WmWg1b7LzqfWwJm2lqfQ6Rw==
-----END PUBLIC KEY-----
)PEM";

// SHA-256 fingerprint of the HTTPS server certificate (colon-separated hex).
// Example/demo value only; replace with your real server fingerprint.
static const char OTA_SERVER_FINGERPRINT_SHA256[] = "AA:BB:CC:DD:EE:FF:11:22:33:44:55:66:77:88:99:00:AA:BB:CC:DD:EE:FF:11:22:33:44:55:66:77:88:99:00";

#endif // KEYS_H
