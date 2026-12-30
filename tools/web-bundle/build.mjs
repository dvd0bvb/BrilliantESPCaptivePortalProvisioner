import esbuild from "esbuild";
import path from "node:path";

const outFile = path.resolve(
  "../../web/provision.js"
);

await esbuild.build({
  entryPoints: ["entry.js"],
  bundle: true,
  minify: true,
  format: "iife",
  platform: "browser",
  target: ["es2022"],
  outfile: outFile,
  legalComments: "none",
});