const params = new URLSearchParams(location.search);
if (params.get("embedded") === "1") document.documentElement.classList.add("embedded");
const selectedPackage = params.get("package");
const selectedScript = params.get("script");
const example = selectedPackage === "foundation" ? "foundation" : selectedPackage === "workshop" ? "workshop" : selectedScript === "orbit.lua" ? "orbit.lua" : selectedScript === "ground.lua" ? "ground.lua" : "foundation";
document.querySelector("#example").value = example;
document.querySelector("#example").onchange = (event) => {
  const selection = event.target.value;
  location.search = new URLSearchParams(selection === "foundation" || selection === "workshop" ? { package: selection } : { script: selection });
};
var Module = {
  engineReady: false,
  canvas: document.querySelector("#canvas"),
  arguments: example === "foundation" ? ["--package", "Data/Packages/Foundation/package.json"] : example === "workshop" ? ["--package", "Data/Packages/Workshop/package.json"] : ["--script", "Data/Scripts/" + example],
  preRun: [function () {
    Module.FS.mkdirTree("/UserData");
    Module.FS.mount(Module.FS.filesystems.IDBFS, { autoPersist: true }, "/UserData");
    Module.addRunDependency("user-data");
    Module.FS.syncfs(true, (error) => { if (error) Module.printErr("Could not restore saved data: " + error); Module.removeRunDependency("user-data"); });
  }],
  onRuntimeInitialized() {
    Module.engineReady = true;
    for (const id of ["density", "asset", "package", "reload"]) document.getElementById(id).disabled = false;
    document.querySelector("#status").textContent = "Engine running";
    Module.canvas.focus();
    window.parent.postMessage({ type: "pangea.ready", version: 1 }, location.origin);
  },
  print(text) { document.querySelector("#log").textContent = (document.querySelector("#log").textContent + "\n" + text).slice(-8192); },
  printErr(text) { document.querySelector("#status").textContent = text; Module.print(text); },
};
const call = (name, result = "string", types = [], values = []) => Module.ccall("PangeaSandbox_" + name, result, types, values);
let snapshot, uiKey = "", imported = [], importIndex = 0, importRequest = 0;
const status = (text) => { document.querySelector("#status").textContent = text; };
function action(id) {
  if (!snapshot) return;
  if (call("UIAction", "number", ["string", "number", "number"], [id, snapshot.generation, snapshot.revision])) status("Menu changed; choose the action again.");
}
function refreshUI() {
  const next = JSON.parse(call("GetUI"));
  if (next.version !== 1 || !Array.isArray(next.widgets) || next.widgets.length > 64) return;
  const key = next.generation + ":" + next.revision;
  if (key === uiKey) return;
  uiKey = key; snapshot = next;
  const panel = document.querySelector("#game-ui"), previous = document.activeElement?.dataset?.action;
  const wasModal = panel.dataset.modal === "true";
  panel.replaceChildren(); panel.hidden = !next.widgets.length && !next.title;
  panel.dataset.modal = String(next.modal); panel.setAttribute("role", next.modal ? "dialog" : "region");
  panel.setAttribute("aria-label", next.title || "Game controls"); panel.setAttribute("aria-modal", String(next.modal));
  document.querySelector("#ui-shade").hidden = !next.modal;
  Module.canvas.inert = next.modal;
  if (next.title) { const title = document.createElement("h2"); title.textContent = next.title; panel.append(title); }
  for (const node of next.widgets) {
    if (!node || !["text", "button", "meter"].includes(node.type) || typeof node.text !== "string" || typeof node.id !== "string") continue;
    if (node.type === "button") {
      const button = document.createElement("button"); button.textContent = node.text; button.disabled = node.disabled;
      button.dataset.action = node.id; button.onclick = () => action(node.id); panel.append(button);
    } else if (node.type === "meter" && Number.isFinite(node.value) && Number.isFinite(node.max) && node.max > 0) {
      const label = document.createElement("label"), meter = document.createElement("progress");
      label.textContent = node.text; meter.max = node.max; meter.value = node.value; meter.setAttribute("aria-label", node.text); label.append(meter); panel.append(label);
    } else if (node.type === "text") { const text = document.createElement("p"); text.textContent = node.text; panel.append(text); }
  }
  const buttons = [...panel.querySelectorAll("button:not(:disabled)")];
  const focused = buttons.find((button) => button.dataset.action === previous);
  if (focused) focused.focus();
  else if (next.modal && !wasModal) buttons[0]?.focus();
  else if (!next.modal && wasModal) Module.canvas.focus();
}
document.addEventListener("keydown", (event) => {
  if (!snapshot) return;
  const key = event.code === "Enter" ? "Return" : event.code === "Space" ? "Space" : event.key;
  const shortcut = snapshot.widgets.find((node) => node.type === "button" && !node.disabled && node.shortcut?.toLowerCase() === key.toLowerCase());
  if (shortcut) { event.preventDefault(); event.stopImmediatePropagation(); if (!event.repeat) action(shortcut.id); return; }
  if (!snapshot.modal || event.key !== "Tab") return;
  const buttons = [...document.querySelectorAll("#game-ui button:not(:disabled)")];
  if (!buttons.length) { event.preventDefault(); return; }
  const index = buttons.indexOf(document.activeElement);
  buttons[(index + (event.shiftKey ? -1 : 1) + buttons.length) % buttons.length].focus(); event.preventDefault();
}, true);
let padPrevious = [];
function gamepad() {
  const pad = navigator.getGamepads?.()?.[0];
  if (pad && snapshot?.modal) {
    const buttons = [...document.querySelectorAll("#game-ui button:not(:disabled)")];
    const index = buttons.indexOf(document.activeElement);
    if (buttons.length && pad.buttons[12]?.pressed && !padPrevious[12]) buttons[(index - 1 + buttons.length) % buttons.length].focus();
    if (buttons.length && pad.buttons[13]?.pressed && !padPrevious[13]) buttons[(index + 1) % buttons.length].focus();
    if (pad.buttons[0]?.pressed && !padPrevious[0]) document.activeElement?.click?.();
  }
  padPrevious = pad ? pad.buttons.map((button) => button.pressed) : [];
  requestAnimationFrame(gamepad);
}
requestAnimationFrame(gamepad);
function refreshState() {
  const state = JSON.parse(call("GetState")), session = JSON.parse(call("GetSession"));
  if (![state.chunks, state.triangles, state.meshes, state.resources, state.density].every(Number.isInteger)) return;
  document.querySelector("#density").value = String(state.density);
  const summary = state.chunks + " chunks · " + state.triangles.toLocaleString() + " triangles · " + state.meshes + " model meshes · " + state.resources + " resources";
  if (document.querySelector("#stats").textContent !== summary) document.querySelector("#stats").textContent = summary;
  if (session.error) status(session.error);
  window.parent.postMessage({ type: "pangea.session", version: 1, session, state }, location.origin);
}
document.querySelector("#density").onchange = (event) => {
  if (!Module.engineReady) return;
  status(call("SetDensity", "number", ["number"], [Number(event.target.value)]) ? call("GetError") : "Render density updated; collision surface unchanged");
};
document.querySelector("#group").onchange = (event) => {
  status(call("SelectGroup", "number", ["number"], [Number(event.target.value)]) ? call("GetError") : "Model group " + event.target.value);
};
document.querySelector("#asset").onchange = async (event) => {
  const file = event.target.files[0]; if (!file || !Module.engineReady) return;
  if (file.size > 64 * 1024 * 1024) { status("Asset exceeds 64 MiB"); return; }
  const extension = file.name.split(".").pop().toLowerCase(), path = "/preview." + extension;
  try {
    Module.FS.writeFile(path, new Uint8Array(await file.arrayBuffer()));
    const result = call("Import", "number", ["string"], [path]); status(result ? call("GetError") : "Loaded " + file.name); refreshState();
    if (!result && extension !== "rsrc") {
      const groups = JSON.parse(call("GetGroups")), select = document.querySelector("#group"); select.replaceChildren();
      if (Array.isArray(groups)) for (const group of groups) {
        if (!Number.isInteger(group)) continue;
        const option = document.createElement("option"); option.value = String(group); option.textContent = "Group " + group; select.append(option);
      }
      select.disabled = !select.options.length;
    }
  } catch (error) { status(String(error)); }
};
function removeFiles(files) {
  for (const path of files) { try { Module.FS.unlink(path); } catch {} }
  const directories = new Set(files.flatMap((path) => { const parts = path.split("/"); return parts.slice(2).map((_, i) => parts.slice(0, i + 2).join("/")); }));
  for (const path of [...directories].sort((a, b) => b.length - a.length)) { try { Module.FS.rmdir(path); } catch {} }
}
function validatePackageFiles(files) {
  if (!Array.isArray(files) || !files.length || files.length > 512) return "Packages need 1 to 512 files.";
  const paths = new Set(); let bytes = 0;
  for (const file of files) {
    if (!file || typeof file.path !== "string" || file.path.length > 512 || file.path.includes("\\") || file.path.includes("\0") ||
        file.path.split("/").some((part) => !part || part === "." || part === "..") || !(file.bytes instanceof Uint8Array)) return "Package contains an invalid file path or contents.";
    if (paths.has(file.path)) return "Package contains duplicate file paths.";
    paths.add(file.path);
    bytes += file.bytes.length; if (bytes > 128 * 1024 * 1024) return "Package exceeds 128 MiB.";
  }
  for (const path of paths) {
    const parts = path.split("/");
    while (parts.length > 1) { parts.pop(); if (paths.has(parts.join("/"))) return "A package file conflicts with a folder path."; }
  }
  return paths.has("package.json") ? "" : "The folder needs package.json at its root.";
}
function openPackage(files) {
  if (!Module.engineReady) { status("The engine is still starting."); return false; }
  const error = validatePackageFiles(files);
  if (error) { status(error); return false; }
  const root = "/Packages/import-" + ++importIndex, staged = files.map((file) => root + "/" + file.path);
  try {
    for (const file of files) {
      const path = root + "/" + file.path; Module.FS.mkdirTree(path.slice(0, path.lastIndexOf("/"))); Module.FS.writeFile(path, file.bytes);
    }
    const result = call("OpenPackage", "number", ["string"], [root + "/package.json"]);
    const session = JSON.parse(call("GetSession"));
    if (result && session.root !== root) removeFiles(staged);
    else { removeFiles(imported); imported = staged; }
    status(result ? session.error || "Package failed validation" : "Package loaded"); refreshState(); refreshUI(); return !result;
  } catch (error) { removeFiles(staged); status(String(error)); return false; }
}
document.querySelector("#package").onchange = async (event) => {
  const request = ++importRequest, files = [...event.target.files];
  if (!files.length) return;
  if (files.length > 512 || files.reduce((sum, file) => sum + file.size, 0) > 128 * 1024 * 1024) { status("Package exceeds 512 files or 128 MiB."); return; }
  try {
    const contents = await Promise.all(files.map(async (file) => ({ path: file.webkitRelativePath.split("/").slice(1).join("/"), bytes: new Uint8Array(await file.arrayBuffer()) })));
    if (request === importRequest) openPackage(contents);
  } catch (error) { if (request === importRequest) status("Could not read package: " + String(error)); }
};
document.querySelector("#reload").onclick = () => {
  const failed = call("Reload", "number"); status(failed ? JSON.parse(call("GetSession")).error || "No package loaded" : "Scripts reloaded"); refreshUI();
};
window.addEventListener("message", async (event) => {
  if (event.source !== window.parent || event.origin !== location.origin || !event.data || event.data.version !== 1) return;
  if (event.data.type === "pangea.loadPackage") {
    ++importRequest;
    const ok = openPackage(event.data.files); window.parent.postMessage({ type: "pangea.loaded", version: 1, ok }, location.origin);
  }
  if (event.data.type === "pangea.reload") document.querySelector("#reload").click();
  if (event.data.type === "pangea.scene" && typeof event.data.id === "string" && Module.engineReady) {
    status(call("ChangeScene", "number", ["string"], [event.data.id]) ? "Scene transition rejected" : "Scene transition queued");
  }
});
setInterval(() => {
  if (!Module.engineReady) return;
  try { refreshState(); refreshUI(); } catch (error) { status(String(error)); }
}, 100);
