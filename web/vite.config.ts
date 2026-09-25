import { writeFileSync } from "node:fs"
import path from "node:path"
import tailwindcss from "@tailwindcss/vite"
import react from "@vitejs/plugin-react"
import { defineConfig, type Plugin } from "vite"

const outDir = path.resolve(__dirname, "../server/internal/web/dist")

// The server embeds this directory with go:embed, which needs it to exist in
// a fresh clone. Keep the committed placeholder after emptyOutDir wipes it.
const keepPlaceholder: Plugin = {
  name: "keep-gitkeep",
  closeBundle() {
    writeFileSync(path.join(outDir, ".gitkeep"), "")
  },
}

// The console is embedded into the server binary: `npm run build` writes to
// server/internal/web/dist. During development `npm run dev` proxies the API
// to a server on :8080.
export default defineConfig({
  plugins: [react(), tailwindcss(), keepPlaceholder],
  resolve: { alias: { "@": path.resolve(__dirname, "./src") } },
  build: {
    outDir,
    emptyOutDir: true,
    chunkSizeWarningLimit: 800,
  },
  server: {
    port: 5173,
    proxy: { "/api": "http://localhost:8080" },
  },
})
