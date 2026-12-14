import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// In development the HMI talks to a crewd on this machine (the pipeline or a
// target): MIDAIR_CREWD=host:port, default localhost:8080.
const crewd = process.env.MIDAIR_CREWD ?? "localhost:8080";

export default defineConfig({
  plugins: [react()],
  build: { outDir: "dist", assetsDir: "assets", sourcemap: false, chunkSizeWarningLimit: 600 },
  server: {
    proxy: {
      "/ws": { target: `ws://${crewd}`, ws: true },
      "/api": `http://${crewd}`,
      "/events": `http://${crewd}`,
      "/evidence": `http://${crewd}`,
    },
  },
});
