/**
 * Web client device identity.
 *
 * Each browser gets its own keypair generated with WebCrypto. The private key
 * is created NON-extractable and kept in IndexedDB, so page scripts can use it
 * to sign challenges but can never read or export it. The server only ever
 * sees the public key; the fingerprint is SHA-256(SPKI public key).
 */

export interface WebIdentity {
  algorithm: "Ed25519" | "ECDSA-P256";
  fingerprint: string;
  publicKeySpki: string; // base64
  createdAt: number;
}

interface StoredIdentity extends WebIdentity {
  privateKey: CryptoKey;
}

const DB = "cloudax-identity";
const STORE = "keys";
const KEY = "web-device";

function openDb(): Promise<IDBDatabase> {
  return new Promise((resolve, reject) => {
    const req = indexedDB.open(DB, 1);
    req.onupgradeneeded = () => req.result.createObjectStore(STORE);
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
}

async function idb<T>(mode: IDBTransactionMode, fn: (s: IDBObjectStore) => IDBRequest): Promise<T> {
  const db = await openDb();
  return new Promise<T>((resolve, reject) => {
    const tx = db.transaction(STORE, mode);
    const req = fn(tx.objectStore(STORE));
    req.onsuccess = () => resolve(req.result as T);
    req.onerror = () => reject(req.error);
  }).finally(() => db.close());
}

function b64(buf: ArrayBuffer): string {
  return btoa(String.fromCharCode(...new Uint8Array(buf)));
}

export async function fingerprintOf(spki: ArrayBuffer): Promise<string> {
  const h = new Uint8Array(await crypto.subtle.digest("SHA-256", spki));
  const hex = Array.from(h.slice(0, 16), (b) => b.toString(16).padStart(2, "0").toUpperCase()).join("");
  return hex.match(/.{4}/g)!.join("-");
}

async function generate(): Promise<StoredIdentity> {
  let pair: CryptoKeyPair;
  let algorithm: WebIdentity["algorithm"] = "Ed25519";
  try {
    pair = (await crypto.subtle.generateKey({ name: "Ed25519" }, false, ["sign", "verify"])) as CryptoKeyPair;
  } catch {
    algorithm = "ECDSA-P256";
    pair = await crypto.subtle.generateKey({ name: "ECDSA", namedCurve: "P-256" }, false, ["sign", "verify"]);
  }
  const spki = await crypto.subtle.exportKey("spki", pair.publicKey);
  return {
    algorithm,
    fingerprint: await fingerprintOf(spki),
    publicKeySpki: b64(spki),
    createdAt: Date.now(),
    privateKey: pair.privateKey,
  };
}

let cached: Promise<StoredIdentity> | null = null;

function load(): Promise<StoredIdentity> {
  if (!cached) {
    cached = (async () => {
      const existing = await idb<StoredIdentity | undefined>("readonly", (s) => s.get(KEY));
      if (existing) return existing;
      const fresh = await generate();
      await idb("readwrite", (s) => s.put(fresh, KEY));
      return fresh;
    })();
    cached.catch(() => (cached = null));
  }
  return cached;
}

export async function getWebIdentity(): Promise<WebIdentity> {
  const { privateKey: _omit, ...pub } = await load();
  return pub;
}

/** Sign a server-issued challenge (used for login and pairing proofs). */
export async function signChallenge(challenge: Uint8Array): Promise<string> {
  const id = await load();
  const algo = id.algorithm === "Ed25519" ? { name: "Ed25519" } : { name: "ECDSA", hash: "SHA-256" };
  const sig = await crypto.subtle.sign(algo, id.privateKey, challenge as BufferSource);
  return b64(sig);
}

/** Throw away this browser's identity. Paired devices will no longer trust it. */
export async function resetWebIdentity(): Promise<void> {
  cached = null;
  await idb("readwrite", (s) => s.delete(KEY));
}

export async function sha256Hex(blob: Blob): Promise<string> {
  const h = new Uint8Array(await crypto.subtle.digest("SHA-256", await blob.arrayBuffer()));
  return Array.from(h, (b) => b.toString(16).padStart(2, "0")).join("");
}
