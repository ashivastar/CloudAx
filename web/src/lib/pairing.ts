"use client";

/**
 * The PC's pairing screen, seen from this browser (protocol 6.4).
 *
 * A browser can't accept connections itself, so on a Chromebox "receiving" a pairing request
 * means receiving it *through the PC*: the PC shows its IP address, Wi-Fi and code here, and
 * requests sent to the PC can be accepted or rejected here. This needs the "Manage pairing"
 * permission, which is granted on the PC (Connected apps) and is off by default.
 */

import { useEffect, useSyncExternalStore } from "react";
import { agent, type PairingInfo } from "./agent";
import { getState, type Link } from "./store";

interface PState {
  info: Record<string, PairingInfo>;
  error: Record<string, string>;
}

let st: PState = { info: {}, error: {} };
const subs = new Set<() => void>();
let timer: ReturnType<typeof setInterval> | null = null;
let users = 0;

function emit(next: PState) {
  st = next;
  subs.forEach((f) => f());
}

/** Links to PCs that let this browser manage pairing. */
export function pairingLinks(): Link[] {
  const s = getState();
  return s.links.filter((l) => {
    const d = s.devices.find((x) => x.id === l.deviceId);
    return d?.platform === "windows" && d.permissions.includes("pairing");
  });
}

export async function refreshPairing() {
  const links = pairingLinks();
  const info: Record<string, PairingInfo> = {};
  const error: Record<string, string> = {};
  await Promise.all(
    links.map(async (l) => {
      try {
        info[l.deviceId] = await agent.pairing(l.agentUrl, l.token);
      } catch (e) {
        error[l.deviceId] = (e as Error).message;
      }
    }),
  );
  emit({ info, error });
}

function start() {
  if (users++ === 0) {
    void refreshPairing();
    timer = setInterval(() => {
      if (!document.hidden) void refreshPairing();
    }, 3000);
  }
}

function stop() {
  if (--users === 0 && timer) {
    clearInterval(timer);
    timer = null;
  }
}

export function usePairingState(): PState {
  useEffect(() => {
    start();
    return stop;
  }, []);
  return useSyncExternalStore(
    (f) => {
      subs.add(f);
      return () => subs.delete(f);
    },
    () => st,
    () => st,
  );
}

export function usePendingRequests(): number {
  const s = usePairingState();
  const now = Date.now();
  return Object.values(s.info).reduce((n, i) => n + i.requests.filter((r) => r.expiresAt > now).length, 0);
}

export async function pairingAction(link: Link, what: "code" | "answer" | "scan" | "send", body: unknown) {
  const r = await agent.pairingPost(link.agentUrl, link.token, what, body);
  void refreshPairing();
  return r;
}
