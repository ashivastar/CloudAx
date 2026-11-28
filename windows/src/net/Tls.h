#pragma once
#include "../core/Platform.h"

#define SECURITY_WIN32
#define SCHANNEL_USE_BLACKLISTS  // enables SCH_CREDENTIALS / TLS_PARAMETERS
#include <subauth.h>
#include <schannel.h>
#include <security.h>

#include <cstdint>
#include <string>

namespace cx {

/** A byte stream over an accepted socket: plain TCP (loopback) or TLS (LAN). */
class Conn {
 public:
  explicit Conn(SOCKET s) : s_(s) {}
  virtual ~Conn() = default;
  /** >0 bytes read, 0 = closed, -1 = error/timeout. */
  virtual int Recv(char* buf, int cap);
  virtual bool Send(const char* data, size_t len);
  virtual bool secure() const { return false; }
  SOCKET socket() const { return s_; }

 protected:
  bool RawSend(const char* data, size_t len);
  SOCKET s_;
};

/**
 * Server-side TLS credentials. The certificate is self-signed with this
 * device's identity key (CNG, non-exportable), so the certificate's public
 * key fingerprint IS the device fingerprint shown in the app. Paired apps pin
 * that fingerprint instead of trusting a certificate authority.
 */
class TlsCredentials {
 public:
  bool Init(const wchar_t* keyName, std::string& error);
  ~TlsCredentials();
  CredHandle* handle() { return ok_ ? &cred_ : nullptr; }

 private:
  CredHandle cred_{};
  PCCERT_CONTEXT cert_ = nullptr;
  bool ok_ = false;
};

/** TLS 1.2 connection using Windows Schannel: server side (LAN listener) or client side (to a paired phone). */
class TlsConn : public Conn {
 public:
  TlsConn(SOCKET s, CredHandle* cred) : Conn(s), cred_(cred) {}
  ~TlsConn() override;
  bool Handshake();  // server side
  /**
   * Client side. After the handshake the peer's certificate key is checked
   * against `pin` (CloudAx fingerprint) BEFORE any application data is sent.
   * If pin is empty, any key is accepted; `seen` receives the key either way.
   */
  bool HandshakeClient(const std::wstring& host, const std::string& pin, std::string& seen, std::string& error);
  int Recv(char* buf, int cap) override;
  bool Send(const char* data, size_t len) override;
  bool secure() const override { return true; }

 private:
  CredHandle* cred_;
  CtxtHandle ctx_{};
  bool hasCtx_ = false;
  SecPkgContext_StreamSizes sizes_{};
  std::string enc_;    // received, not yet decrypted
  std::string plain_;  // decrypted, not yet consumed
};

}  // namespace cx
