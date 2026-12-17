// Builds the WASM core with the CMake `wasm` preset and copies it into src/wasm/.
import { execSync } from "node:child_process";
import { copyFileSync, mkdirSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, "../../..");
if (!process.env.EMSDK) {
  console.error("EMSDK is not set. Run emsdk_env first.");
  process.exit(1);
}
const run = (cmd) => execSync(cmd, { cwd: root, stdio: "inherit" });
run("cmake --preset wasm");
run("cmake --build --preset wasm --target wtcore_wasm");
const out = resolve(here, "../src/wasm");
mkdirSync(out, { recursive: true });
copyFileSync(resolve(root, "build/wasm/web/engine/wtcore.js"), resolve(out, "wtcore.js"));
console.log("copied wtcore.js -> src/wasm/");
