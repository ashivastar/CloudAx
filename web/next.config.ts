import type { NextConfig } from "next";

// Static export: `next build` writes plain files to out/, which the CloudAx Windows app serves
// (http://127.0.0.1:47100 and https://<pc-ip>:47102) and which can later be hosted on axaption.com.
// Security headers are added by whatever serves the files (the CloudAx agent does).
const nextConfig: NextConfig = {
  output: "export",
  trailingSlash: true,
  reactStrictMode: true,
  poweredByHeader: false,
};

export default nextConfig;
