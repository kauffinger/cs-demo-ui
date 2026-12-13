// Local browser checks only. Keep the report out of both src/pages and the deployed dist/.
import { defineConfig } from "astro/config";
import site from "./astro.config.mjs";

export default defineConfig({
  ...site,
  srcDir: "./src/preview",
  outDir: "../out/report-preview",
});
