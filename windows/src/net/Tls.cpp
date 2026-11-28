#include "Tls.h"

#include <ncrypt.h>
#include <wincrypt.h>

#include <algorithm>

#include "../core/App.h"

namespace cx {

// ---------------------------------------------------------------- plain connection

int Conn::Recv(char* buf, int cap) {
  int n = recv(s_, buf, cap, 0);
  if (n > 0) App::I().bytesIn += n;
  return n > 0 ? n : (n == 0 ? 0 : -1);
}

bool Conn::RawSend(const char* data, size_t len) {
  while (len) {
    int n = send(s_, data, (int)std::min<size_t>(len, 1 << 20), 0);
    if (n <= 0) return false;
    data += n;
    len -= n;
  }
  return true;
}

bool Conn::Send(const char* data, size_t len) {
  if (!RawSend(data, len)) return false;
  App::I().bytesOut += len;
  return true;
}

// ---------------------------------------------------------------- credentials

bool TlsCredentials::Init(const wchar_t* keyName, std::string& error) {
  NCRYPT_PROV_HANDLE prov = 0;
  NCRYPT_KEY_HANDLE key = 0;
  if (NCryptOpenStorageProvider(&prov, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS ||
      NCryptOpenKey(prov, &key, keyName, 0, 0) != ERROR_SUCCESS) {
    if (prov) NCryptFreeObject(prov);
    error = "Device key not found";
    return false;
  }

  BYTE nameBuf[256];
  DWORD nameLen = sizeof nameBuf;
  CertStrToNameW(X509_ASN_ENCODING, L"CN=CloudAx Device, O=Axaption", CERT_X500_NAME_STR, nullptr, nameBuf, &nameLen, nullptr);
  CERT_NAME_BLOB subject{nameLen, nameBuf};

  CRYPT_KEY_PROV_INFO kpi{};
  kpi.pwszContainerName = const_cast<LPWSTR>(keyName);
  kpi.pwszProvName = const_cast<LPWSTR>(MS_KEY_STORAGE_PROVIDER);

  CRYPT_ALGORITHM_IDENTIFIER alg{};
  alg.pszObjId = const_cast<LPSTR>(szOID_ECDSA_SHA256);

  SYSTEMTIME start, end;
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  ULARGE_INTEGER u{ft.dwLowDateTime, ft.dwHighDateTime};
  u.QuadPart -= 24ULL * 3600 * 10000000ULL;  // valid from yesterday (clock skew)
  ft = {u.LowPart, u.HighPart};
  FileTimeToSystemTime(&ft, &start);
  end = start;
  end.wYear += 20;

  cert_ = CertCreateSelfSignCertificate(key, &subject, 0, &kpi, &alg, &start, &end, nullptr);
  NCryptFreeObject(key);
  NCryptFreeObject(prov);
  if (!cert_) {
    error = "Could not create TLS certificate (error " + std::to_string(GetLastError()) + ")";
    return false;
  }

  SCH_CREDENTIALS sc{};
  sc.dwVersion = SCH_CREDENTIALS_VERSION;
  sc.cCreds = 1;
  sc.paCred = &cert_;
  sc.dwFlags = SCH_USE_STRONG_CRYPTO;
  TLS_PARAMETERS tp{};
  tp.grbitDisabledProtocols = (DWORD)~SP_PROT_TLS1_2_SERVER;  // TLS 1.2 only
  sc.cTlsParameters = 1;
  sc.pTlsParameters = &tp;
  TimeStamp expiry;
  SECURITY_STATUS st = AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W), SECPKG_CRED_INBOUND, nullptr, &sc,
                                                 nullptr, nullptr, &cred_, &expiry);
  if (st != SEC_E_OK) {
    char b[64];
    snprintf(b, sizeof b, "TLS setup failed (0x%08lx)", (unsigned long)st);
    error = b;
    return false;
  }
  ok_ = true;
  return true;
}

TlsCredentials::~TlsCredentials() {
  if (ok_) FreeCredentialsHandle(&cred_);
  if (cert_) CertFreeCertificateContext(cert_);
}

// ---------------------------------------------------------------- TLS connection

TlsConn::~TlsConn() {
  if (hasCtx_) DeleteSecurityContext(&ctx_);
}

bool TlsConn::Handshake() {
  std::string in;
  char tmp[16384];
  bool needRead = true;
  for (int rounds = 0; rounds < 64; ++rounds) {
    if (needRead) {
      int n = recv(s_, tmp, sizeof tmp, 0);
      if (n <= 0) return false;
      in.append(tmp, n);
    }
    SecBuffer inb[2] = {{(ULONG)in.size(), SECBUFFER_TOKEN, in.data()}, {0, SECBUFFER_EMPTY, nullptr}};
    SecBufferDesc inDesc{SECBUFFER_VERSION, 2, inb};
    SecBuffer outb[1] = {{0, SECBUFFER_TOKEN, nullptr}};
    SecBufferDesc outDesc{SECBUFFER_VERSION, 1, outb};
    ULONG attrs = 0;
    SECURITY_STATUS st = AcceptSecurityContext(
        cred_, hasCtx_ ? &ctx_ : nullptr, &inDesc,
        ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT | ASC_REQ_CONFIDENTIALITY | ASC_REQ_STREAM | ASC_REQ_ALLOCATE_MEMORY |
            ASC_REQ_EXTENDED_ERROR,
        0, &ctx_, &outDesc, &attrs, nullptr);
    if (st == SEC_E_INCOMPLETE_MESSAGE) {
      needRead = true;
      continue;
    }
    hasCtx_ = true;
    if (outb[0].cbBuffer && outb[0].pvBuffer) {
      bool sent = RawSend((const char*)outb[0].pvBuffer, outb[0].cbBuffer);
      FreeContextBuffer(outb[0].pvBuffer);
      if (!sent) return false;
    }
    if (st != SEC_E_OK && st != SEC_I_CONTINUE_NEEDED) return false;

    if (inb[1].BufferType == SECBUFFER_EXTRA && inb[1].cbBuffer) {
      in.erase(0, in.size() - inb[1].cbBuffer);
      needRead = false;
    } else {
      in.clear();
      needRead = true;
    }
    if (st == SEC_E_OK) {
      enc_ = in;  // application data that arrived with the last handshake message
      return QueryContextAttributesW(&ctx_, SECPKG_ATTR_STREAM_SIZES, &sizes_) == SEC_E_OK;
    }
  }
  return false;
}

int TlsConn::Recv(char* buf, int cap) {
  char tmp[16384];
  while (plain_.empty()) {
    if (!enc_.empty()) {
      SecBuffer b[4] = {{(ULONG)enc_.size(), SECBUFFER_DATA, enc_.data()},
                        {0, SECBUFFER_EMPTY, nullptr},
                        {0, SECBUFFER_EMPTY, nullptr},
                        {0, SECBUFFER_EMPTY, nullptr}};
      SecBufferDesc d{SECBUFFER_VERSION, 4, b};
      SECURITY_STATUS st = DecryptMessage(&ctx_, &d, 0, nullptr);
      if (st == SEC_E_OK) {
        std::string extra;
        for (auto& x : b) {
          if (x.BufferType == SECBUFFER_DATA) plain_.append((const char*)x.pvBuffer, x.cbBuffer);
          else if (x.BufferType == SECBUFFER_EXTRA) extra.assign((const char*)x.pvBuffer, x.cbBuffer);
        }
        enc_ = std::move(extra);
        continue;
      }
      if (st == SEC_I_CONTEXT_EXPIRED) return 0;  // peer sent close_notify
      if (st != SEC_E_INCOMPLETE_MESSAGE) return -1;
    }
    int n = recv(s_, tmp, sizeof tmp, 0);
    if (n <= 0) return n == 0 ? 0 : -1;
    enc_.append(tmp, n);
  }
  int n = (int)std::min<size_t>(cap, plain_.size());
  memcpy(buf, plain_.data(), n);
  plain_.erase(0, n);
  App::I().bytesIn += n;
  return n;
}

bool TlsConn::Send(const char* data, size_t len) {
  std::string msg;
  while (len) {
    size_t chunk = std::min<size_t>(len, sizes_.cbMaximumMessage);
    msg.resize(sizes_.cbHeader + chunk + sizes_.cbTrailer);
    memcpy(msg.data() + sizes_.cbHeader, data, chunk);
    SecBuffer b[4] = {{sizes_.cbHeader, SECBUFFER_STREAM_HEADER, msg.data()},
                      {(ULONG)chunk, SECBUFFER_DATA, msg.data() + sizes_.cbHeader},
                      {sizes_.cbTrailer, SECBUFFER_STREAM_TRAILER, msg.data() + sizes_.cbHeader + chunk},
                      {0, SECBUFFER_EMPTY, nullptr}};
    SecBufferDesc d{SECBUFFER_VERSION, 4, b};
    if (EncryptMessage(&ctx_, 0, &d, 0) != SEC_E_OK) return false;
    if (!RawSend(msg.data(), b[0].cbBuffer + b[1].cbBuffer + b[2].cbBuffer)) return false;
    App::I().bytesOut += chunk;
    data += chunk;
    len -= chunk;
  }
  return true;
}

}  // namespace cx
