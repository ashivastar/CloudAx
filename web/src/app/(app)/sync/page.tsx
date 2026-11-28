"use client";

import { Empty, PageHeader } from "@/components/ui";

export default function SyncPage() {
  return (
    <>
      <PageHeader title="Folder sync" sub="Keep folders identical across your devices." />
      <div className="card">
        <Empty icon="sync" title="Folder sync isn't available yet">
          <p style={{ maxWidth: 520, margin: "0 auto" }}>
            The sync engine (change detection, incremental transfer, conflict handling) runs inside the CloudAx native apps and
            arrives once the Android and ChromeOS apps exist. Until then, use Files to move data between this browser and your PC.
          </p>
        </Empty>
      </div>
    </>
  );
}
