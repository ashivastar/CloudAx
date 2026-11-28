"use client";

import { getState } from "./store";

/**
 * Saves CloudAx.html: a small page to keep on the Chromebox (e.g. in My files). Opening it in Chrome
 * finds whichever paired device answers and opens CloudAx there — no address to type.
 */
export async function saveLauncher() {
  const devices: { url: string; name: string }[] = [];
  const { origin, protocol, port } = window.location;
  const s = getState();
  const here = s.links.find((l) => l.agentUrl === origin);
  if (protocol === "https:" && /^471\d\d$/.test(port)) devices.push({ url: origin, name: here?.lastDevice.name ?? "This device" });
  for (const l of s.links)
    if (l.agentUrl.startsWith("https://") && !devices.some((d) => d.url === l.agentUrl)) devices.push({ url: l.agentUrl, name: l.lastDevice.name });
  if (!devices.length) throw new Error("Pair this browser with your PC or phone first; the launcher opens CloudAx on them.");

  const res = await fetch("/launcher-template.html", { cache: "no-store" });
  if (!res.ok) throw new Error("This CloudAx device is too old to make a launcher.");
  const html = (await res.text()).replace("/*CLOUDAX_DEVICES*/[]", JSON.stringify(devices).replace(/</g, "\\u003c"));
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([html], { type: "text/html" }));
  a.download = "CloudAx.html";
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 5000);
  return devices.length;
}
