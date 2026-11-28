"use client";

import { useEffect } from "react";
import { useStore } from "@/lib/store";

export function ThemeSync() {
  const theme = useStore((s) => s.theme);
  const ready = useStore((s) => s.ready);
  useEffect(() => {
    if (!ready) return;
    const mq = matchMedia("(prefers-color-scheme: light)");
    const apply = () => {
      document.documentElement.dataset.theme = theme === "system" ? (mq.matches ? "light" : "dark") : theme;
    };
    apply();
    mq.addEventListener("change", apply);
    return () => mq.removeEventListener("change", apply);
  }, [theme, ready]);
  return null;
}
