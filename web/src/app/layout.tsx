import type { Metadata, Viewport } from "next";
import "./globals.css";
import { ToastProvider } from "@/components/ui";
import { ThemeSync } from "@/components/ThemeSync";

export const metadata: Metadata = {
  title: { default: "CloudAx", template: "%s · CloudAx" },
  description: "CloudAx web control panel — manage your private device network by Axaption.",
  icons: { icon: "/icon.svg" },
};

export const viewport: Viewport = {
  themeColor: "#0b0f17",
  width: "device-width",
  initialScale: 1,
};

// Applies the saved theme before first paint so there's no light/dark flash.
const themeScript = `(function(){try{var t=localStorage.getItem("cloudax.theme")||"system";if(t==="system"){t=matchMedia("(prefers-color-scheme: light)").matches?"light":"dark"}document.documentElement.dataset.theme=t}catch(e){}})()`;

export default function RootLayout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="en" suppressHydrationWarning>
      <head>
        <script dangerouslySetInnerHTML={{ __html: themeScript }} />
      </head>
      <body>
        <ToastProvider>
          <ThemeSync />
          {children}
        </ToastProvider>
      </body>
    </html>
  );
}
