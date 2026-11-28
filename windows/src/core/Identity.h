#pragma once
#include <string>

namespace cx {

/**
 * This device's long-term identity: an ECDSA P-256 key pair created in the
 * Windows key storage provider (CNG). The private key is non-exportable and
 * never leaves Windows' key store. Fingerprint = SHA-256(SPKI public key),
 * same format as the web client: first 16 bytes, hex, groups of 4.
 */
class Identity {
 public:
  bool Load(std::string& error);
  /** Name of the persisted CNG key (also used for the TLS certificate). */
  static const wchar_t* KeyName();
  const std::string& fingerprint() const { return fingerprint_; }
  const std::string& deviceId() const { return deviceId_; }
  const std::string& publicKeySpkiB64() const { return spkiB64_; }

 private:
  std::string fingerprint_, deviceId_, spkiB64_;
};

}  // namespace cx
