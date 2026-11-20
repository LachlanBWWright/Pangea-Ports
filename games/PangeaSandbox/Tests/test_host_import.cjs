const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

function host() {
  const elements = new Map(), listeners = new Map(), files = new Map(), directories = new Set();
  const element = () => ({ dataset: {}, options: [], textContent: "", querySelectorAll: () => [],
    replaceChildren() {}, setAttribute() {}, append() {}, focus() {} });
  const document = { documentElement: { classList: { add() {} } },
    querySelector(selector) { if (!elements.has(selector)) elements.set(selector, element()); return elements.get(selector); },
    getElementById(id) { return this.querySelector("#" + id); }, addEventListener() {},
    querySelectorAll: () => [], createElement: element };
  const window = { parent: { postMessage() {} }, addEventListener(name, callback) { listeners.set(name, callback); } };
  const context = vm.createContext({ document, window, location: { search: "", origin: "https://engine.test" },
    navigator: {}, URLSearchParams, Uint8Array, setInterval() {}, requestAnimationFrame() {} });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "../packaging/host.js"), "utf8"), context);
  let root = "", loads = 0, failWrite = false, failLoad = false;
  context.Module.engineReady = true;
  context.Module.FS = {
    mkdirTree(folder) { const parts = folder.split("/"); for (let i = 2; i <= parts.length; i++) directories.add(parts.slice(0, i).join("/")); },
    writeFile(name, bytes) { if (failWrite && name.endsWith("main.lua")) throw Error("disk full"); files.set(name, bytes); },
    unlink(name) { files.delete(name); },
    rmdir(name) {
      if ([...files.keys(), ...directories].some((entry) => entry.startsWith(name + "/"))) throw Error("not empty");
      directories.delete(name);
    },
  };
  context.Module.ccall = (name, _result, _types, values) => {
    if (name === "PangeaSandbox_OpenPackage") { loads++; if (failLoad) return 1; root = values[0].replace(/\/package.json$/, ""); return 0; }
    if (name === "PangeaSandbox_GetSession") return JSON.stringify({ root });
    if (name === "PangeaSandbox_GetState") return JSON.stringify({ chunks: 0, triangles: 0, meshes: 0, resources: 0, density: 1 });
    if (name === "PangeaSandbox_GetUI") return JSON.stringify({ version: 1, widgets: [], generation: 0, revision: 0 });
    return "";
  };
  return { context, files, directories, document, window, listeners, loads: () => loads,
    failWrite: () => { failWrite = true; }, failLoad: () => { failLoad = true; } };
}
const file = (name) => ({ path: name, bytes: new Uint8Array([1]) });

test("reject duplicate, traversal and file/folder conflicts before writing", () => {
  for (const names of [["package.json", "package.json"], ["package.json", "../escape"], ["package.json", "a", "a/main.lua"]]) {
    const runtime = host();
    assert.equal(runtime.context.openPackage(names.map(file)), false);
    assert.equal(runtime.loads(), 0);
    assert.equal(runtime.files.size, 0);
    assert.notEqual(runtime.document.querySelector("#status").textContent, "");
  }
});
test("failed staging cleans nested directories and retains active package", () => {
  const runtime = host();
  assert.equal(runtime.context.openPackage([file("package.json")]), true);
  const previous = [...runtime.files.keys()];
  runtime.failWrite();
  assert.equal(runtime.context.openPackage([file("package.json"), file("deep/scripts/main.lua")]), false);
  assert.deepEqual([...runtime.files.keys()], previous);
  assert.equal([...runtime.directories].some((name) => name.includes("import-2")), false);
});
test("validation failure keeps previous package files while successful replacement frees them", () => {
  const runtime = host();
  runtime.context.openPackage([file("package.json"), file("old.lua")]);
  runtime.context.openPackage([file("package.json"), file("new.lua")]);
  assert.equal([...runtime.files.keys()].some((name) => name.endsWith("old.lua")), false);
  const previous = [...runtime.files.keys()];
  runtime.failLoad();
  assert.equal(runtime.context.openPackage([file("package.json"), file("rejected.lua")]), false);
  assert.deepEqual([...runtime.files.keys()], previous);
});
test("oversized folder is rejected before reading its files", async () => {
  const runtime = host(); let reads = 0;
  await runtime.document.querySelector("#package").onchange({ target: { files: [{ size: 129 * 1024 * 1024, arrayBuffer() { reads++; } }] } });
  assert.equal(reads, 0);
});
test("a newer editor package supersedes a pending folder read", async () => {
  const runtime = host(); let resolve;
  const pending = new Promise((done) => { resolve = done; });
  const read = runtime.document.querySelector("#package").onchange({ target: { files: [{ size: 1, webkitRelativePath: "older/package.json", arrayBuffer: () => pending }] } });
  await runtime.listeners.get("message")({ source: runtime.window.parent, origin: "https://engine.test", data: { version: 1, type: "pangea.loadPackage", files: [file("package.json"), file("new.lua")] } });
  resolve(new ArrayBuffer(1)); await read;
  assert.equal(runtime.loads(), 1);
  assert.equal([...runtime.files.keys()].some((name) => name.endsWith("new.lua")), true);
});
