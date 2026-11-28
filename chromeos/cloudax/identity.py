"""This device's CloudAx identity: an EC P-256 key and a self-signed TLS certificate.

Crostini has no hardware key store, so the key lives in the user's data folder with
0600 permissions. The fingerprint (first 16 bytes of SHA-256 over the public key's
SubjectPublicKeyInfo, hex in groups of 4) matches the Windows and Android apps.
"""

import datetime
import hashlib
import os

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID


def data_dir() -> str:
    base = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    d = os.path.join(base, "cloudax")
    os.makedirs(d, mode=0o700, exist_ok=True)
    return d


def fingerprint_of_spki(der: bytes) -> str:
    h = hashlib.sha256(der).digest()[:16].hex().upper()
    return "-".join(h[i:i + 4] for i in range(0, len(h), 4))


def fingerprint_of_cert(der_cert: bytes) -> str:
    cert = x509.load_der_x509_certificate(der_cert)
    spki = cert.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
    return fingerprint_of_spki(spki)


def _write_private(path: str, data: bytes) -> None:
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(data)


class Identity:
    def __init__(self, directory: str | None = None):
        d = directory or data_dir()
        self.key_path = os.path.join(d, "identity-key.pem")
        self.cert_path = os.path.join(d, "identity-cert.pem")
        if os.path.exists(self.key_path):
            with open(self.key_path, "rb") as f:
                key = serialization.load_pem_private_key(f.read(), password=None)
        else:
            key = ec.generate_private_key(ec.SECP256R1())
            _write_private(self.key_path, key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                                            serialization.NoEncryption()))
        if not os.path.exists(self.cert_path):
            name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "CloudAx Device"),
                              x509.NameAttribute(NameOID.ORGANIZATION_NAME, "Axaption")])
            now = datetime.datetime.now(datetime.timezone.utc)
            cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key())
                    .serial_number(x509.random_serial_number())
                    .not_valid_before(now - datetime.timedelta(days=1))
                    .not_valid_after(now + datetime.timedelta(days=365 * 20))
                    .sign(key, hashes.SHA256()))
            _write_private(self.cert_path, cert.public_bytes(serialization.Encoding.PEM))
        spki = key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
        self.fingerprint = fingerprint_of_spki(spki)
        self.device_id = "dev-" + self.fingerprint.replace("-", "")[:16].lower()
