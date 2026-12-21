import { defineConfig } from "vitest/config";
import react from "@vitejs/plugin-react";
import { licenses } from "./licenses.ts";

const notices = licenses();

// served by the host from bin/web under https://x4kit.local/ (relative asset paths)
export default defineConfig({
  base: "./",
  plugins: [react(), notices.main()],
  worker: { plugins: () => [notices.worker()] },
  // Monaco's lazily loaded chunk is ~4 MB (local file, offline); the shell's own bundle stays small
  build: { chunkSizeWarningLimit: 4500 },
  test: { environment: "jsdom" },
});
