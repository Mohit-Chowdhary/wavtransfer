import { resolve } from "node:path";
import { defineConfig } from "vite";

// Static multi-page site: index (links), send, receive. `base: "./"` so it works under any
// GitHub Pages sub-path.
export default defineConfig({
  base: "./",
  root: "pages",
  build: {
    target: "es2022",
    outDir: resolve(__dirname, "dist"),
    emptyOutDir: true,
    rollupOptions: {
      input: {
        index: resolve(__dirname, "pages/index.html"),
        send: resolve(__dirname, "pages/send.html"),
        receive: resolve(__dirname, "pages/receive.html"),
      },
    },
  },
});
