"use client";

import Link from "next/link";
import type { Device } from "@/lib/protocol";
import { ago, PLATFORM_LABEL } from "@/lib/format";
import { PathBadge, PlatformIcon, PresenceBadge, Quality } from "./ui";

export function DeviceCard({ device }: { device: Device }) {
  const d = device;
  return (
    <Link href={`/device?id=${encodeURIComponent(d.id)}`} className="card device-card">
      <div className="row">
        <PlatformIcon device={d} />
        <div className="grow">
          <div className="ellipsis" style={{ fontWeight: 650, fontSize: 15 }}>{d.name}</div>
          <div className="small faint ellipsis">{PLATFORM_LABEL[d.platform]} · {d.os}</div>
        </div>
        <Quality value={d.quality} presence={d.presence} />
      </div>
      <div className="row wrap">
        <PresenceBadge presence={d.presence} />
        {d.presence !== "offline" && <PathBadge path={d.path} />}
        {!d.authorized && <span className="badge bad">Access revoked</span>}
      </div>
      <dl className="kv" style={{ margin: 0 }}>
        <dt>Response time</dt>
        <dd>{d.presence === "offline" || d.latencyMs == null ? "—" : `${d.latencyMs} ms`}</dd>
        <dt>Last seen</dt>
        <dd>{d.presence === "offline" ? ago(d.lastSeen) : "now"}</dd>
      </dl>
    </Link>
  );
}
