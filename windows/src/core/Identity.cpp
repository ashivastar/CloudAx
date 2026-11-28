#include "Platform.h"
#include "Identity.h"
#include "Util.h"

#include <ncrypt.h>

namespace cx {

static const wchar_t* kKeyName = L"CloudAx-Device-Identity-v1";

const wchar_t* Identity::KeyName() { return kKeyName; }

bool Identity::Load(std::string& error) {
  NCRYPT_PROV_HANDLE prov = 0;
  NCRYPT_KEY_HANDLE key = 0;
  SECURITY_STATUS st = NCryptOpenStorageProvider(&prov, MS_KEY_STORAGE_PROVIDER, 0);
  if (st != ERROR_SUCCESS) {
    error = "Cannot open Windows key storage";
    return false;
  }
  st = NCryptOpenKey(prov, &key, kKeyName, 0, 0);
  if (st == NTE_BAD_KEYSET) {
    st = NCryptCreatePersistedKey(prov, &key, BCRYPT_ECDSA_P256_ALGORITHM, kKeyName, 0, 0);
    if (st == ERROR_SUCCESS) {
      DWORD policy = 0;  // private key not exportable
      NCryptSetProperty(key, NCRYPT_EXPORT_POLICY_PROPERTY, (PBYTE)&policy, sizeof policy, NCRYPT_PERSIST_FLAG);
      st = NCryptFinalizeKey(key, 0);
    }
  }
  if (st != ERROR_SUCCESS) {
    if (key) NCryptFreeObject(key);
    NCryptFreeObject(prov);
    error = "Cannot create device key";
    return false;
  }

  DWORD len = 0;
  NCryptExportKey(key, 0, BCRYPT_ECCPUBLIC_BLOB, nullptr, nullptr, 0, &len, 0);
  std::string blob(len, '\0');
  st = NCryptExportKey(key, 0, BCRYPT_ECCPUBLIC_BLOB, nullptr, (PBYTE)blob.data(), len, &len, 0);
  NCryptFreeObject(key);
  NCryptFreeObject(prov);
  if (st != ERROR_SUCCESS || len < sizeof(BCRYPT_ECCKEY_BLOB) + 64) {
    error = "Cannot read device public key";
    return false;
  }

  // BCRYPT_ECCKEY_BLOB header, then X (32 bytes), then Y (32 bytes) -> DER SubjectPublicKeyInfo.
  static const unsigned char prefix[] = {0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
                                         0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00, 0x04};
  std::string spki((const char*)prefix, sizeof prefix);
  spki.append(blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), 64);
  spkiB64_ = Base64(spki);

  std::string hex = HexEncode(Sha256(spki).substr(0, 16), true);
  fingerprint_.clear();
  for (size_t i = 0; i < hex.size(); i += 4) {
    if (i) fingerprint_ += '-';
    fingerprint_ += hex.substr(i, 4);
  }
  deviceId_ = "dev-" + ToLower(hex.substr(0, 16));
  return true;
}

}  // namespace cx
