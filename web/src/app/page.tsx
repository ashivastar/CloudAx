"use client";

import { useEffect } from "react";
import { useRouter } from "next/navigation";
import { useStore } from "@/lib/store";

export default function Home() {
  const router = useRouter();
  const ready = useStore((s) => s.ready);
  const session = useStore((s) => s.session);
  useEffect(() => {
    if (ready) router.replace(session ? "/dashboard" : "/login");
  }, [ready, session, router]);
  return <div className="loader">Loading CloudAx…</div>;
}
