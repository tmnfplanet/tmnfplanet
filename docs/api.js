// TMNFPlanet interactive Docs & API Reference viewer

const state = {
  api: null,
  repo: "tmnfplanet/tmnfplanet",
  activeNamespace: "All",
  searchQuery: ""
};

function detectGithubRepo(configRepo) {
  if (configRepo && configRepo.includes("/")) return configRepo.trim();
  const host = window.location.hostname;
  if (host.endsWith(".github.io")) {
    const owner = host.slice(0, -".github.io".length);
    const parts = window.location.pathname.split("/").filter(Boolean);
    const repo = parts.length > 0 && !parts[0].endsWith(".html") ? parts[0] : `${owner}.github.io`;
    return `${owner}/${repo}`;
  }
  return "tmnfplanet/tmnfplanet";
}

function renderCallbacksAndTypes() {
  const cbList = document.getElementById("callbacksList");
  if (cbList && state.api.callbacks) {
    cbList.replaceChildren();
    for (const cb of state.api.callbacks) {
      const row = document.createElement("div");
      row.className = "api-mini-item";

      const code = document.createElement("code");
      code.textContent = cb.signature;

      const desc = document.createElement("span");
      desc.className = "api-mini-desc";
      desc.textContent = cb.doc;

      row.append(code, desc);
      cbList.append(row);
    }
  }

  const typesList = document.getElementById("typesList");
  if (typesList && state.api.types) {
    typesList.replaceChildren();
    for (const t of state.api.types) {
      const row = document.createElement("div");
      row.className = "api-mini-item";

      const title = document.createElement("code");
      title.textContent = `${t.name} { ${t.properties.join("; ")}; }`;

      const details = document.createElement("span");
      details.className = "api-mini-desc";
      const parts = [];
      if (t.constructors.length) parts.push(`Constructors: ${t.constructors.join(", ")}`);
      if (t.methods.length) parts.push(`Methods: ${t.methods.join(", ")}`);
      details.textContent = parts.join(" | ");

      row.append(title, details);
      typesList.append(row);
    }
  }
}

function renderNamespaceFilters() {
  const wrap = document.getElementById("namespaceFilters");
  if (!wrap || !state.api) return;
  wrap.replaceChildren();

  const totalFuncs = state.api.namespaces.reduce((acc, ns) => acc + ns.functions.length, 0);
  const items = [{ name: "All", count: totalFuncs }].concat(
    state.api.namespaces.map((ns) => ({ name: ns.name, count: ns.functions.length }))
  );

  for (const item of items) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "pill";
    btn.textContent = `${item.name} (${item.count})`;
    btn.setAttribute("aria-pressed", String(state.activeNamespace === item.name));
    btn.addEventListener("click", () => {
      state.activeNamespace = item.name;
      renderNamespaceFilters();
      renderApiList();
    });
    wrap.append(btn);
  }
}

function qualifiedCall(nsName, fn) {
  const prefix = nsName === "Global" ? "" : `${nsName}::`;
  return fn.signature.replace(fn.name, `${prefix}${fn.name}`);
}

function renderApiList() {
  const container = document.getElementById("apiReferenceList");
  const countEl = document.getElementById("apiResultCount");
  if (!container || !state.api) return;

  const q = state.searchQuery.trim().toLowerCase();
  container.replaceChildren();

  let matchedFuncs = 0;
  let matchedNamespaces = 0;

  for (const ns of state.api.namespaces) {
    if (state.activeNamespace !== "All" && ns.name !== state.activeNamespace) {
      continue;
    }

    const filtered = ns.functions.filter((fn) => {
      if (!q) return true;
      const hay = `${ns.name} ${ns.name}::${fn.name} ${fn.signature} ${fn.section || ""}`.toLowerCase();
      return hay.includes(q);
    });

    if (filtered.length === 0) continue;
    matchedNamespaces++;
    matchedFuncs += filtered.length;

    const section = document.createElement("section");
    section.className = "api-ns-section";

    const header = document.createElement("div");
    header.className = "api-ns-header";

    const h3 = document.createElement("h3");
    h3.textContent = ns.name === "Global" ? "Global Functions" : `namespace ${ns.name}`;

    const badge = document.createElement("span");
    badge.className = "badge";
    badge.textContent = `${filtered.length} ${filtered.length === 1 ? "symbol" : "symbols"}`;

    header.append(h3, badge);
    section.append(header);

    if (ns.description) {
      const desc = document.createElement("p");
      desc.className = "api-ns-desc";
      desc.textContent = ns.description;
      section.append(desc);
    }

    const list = document.createElement("div");
    list.className = "api-fn-list";

    for (const fn of filtered) {
      const row = document.createElement("div");
      row.className = "api-fn-row";

      const left = document.createElement("div");
      left.className = "api-fn-main";

      const sigCode = document.createElement("code");
      sigCode.className = "api-sig";
      sigCode.textContent = qualifiedCall(ns.name, fn);
      left.append(sigCode);

      if (fn.section) {
        const meta = document.createElement("div");
        meta.className = "api-fn-meta";
        meta.textContent = fn.section;
        left.append(meta);
      }

      const actions = document.createElement("div");
      actions.className = "api-fn-actions";

      const srcLink = document.createElement("a");
      srcLink.className = "api-src-link";
      srcLink.href = `https://github.com/${state.repo}/blob/main/src/scripting/${fn.sourceFile}#L${fn.line}`;
      srcLink.target = "_blank";
      srcLink.rel = "noopener";
      srcLink.textContent = `${fn.sourceFile}:${fn.line}`;

      const copyBtn = document.createElement("button");
      copyBtn.type = "button";
      copyBtn.className = "btn btn-ghost btn-sm";
      copyBtn.textContent = "Copy";
      copyBtn.addEventListener("click", async () => {
        try {
          await navigator.clipboard.writeText(qualifiedCall(ns.name, fn));
          copyBtn.textContent = "Copied";
          setTimeout(() => { copyBtn.textContent = "Copy"; }, 1200);
        } catch {
          copyBtn.textContent = "Failed";
          setTimeout(() => { copyBtn.textContent = "Copy"; }, 1200);
        }
      });

      actions.append(srcLink, copyBtn);
      row.append(left, actions);
      list.append(row);
    }

    section.append(list);
    container.append(section);
  }

  if (matchedFuncs === 0) {
    const empty = document.createElement("div");
    empty.className = "empty-state";
    empty.textContent = "No API symbols match your search. Try another function name or namespace.";
    container.append(empty);
  }

  if (countEl) {
    countEl.textContent = `Showing ${matchedFuncs} symbol${matchedFuncs === 1 ? "" : "s"} across ${matchedNamespaces} namespace${matchedNamespaces === 1 ? "" : "s"}.`;
  }
}

async function init() {
  try {
    const cfgRes = await fetch("site-config.json");
    if (cfgRes.ok) {
      const cfg = await cfgRes.json();
      state.repo = detectGithubRepo(cfg.githubRepo);
    }
  } catch {
    state.repo = detectGithubRepo("");
  }

  const repoUrl = `https://github.com/${state.repo}`;
  const navGh = document.getElementById("navGithubLink");
  const footGh = document.getElementById("footerGithubLink");
  const subBtn = document.getElementById("submitPluginBtn");
  if (navGh) navGh.href = repoUrl;
  if (footGh) footGh.href = repoUrl;
  if (subBtn) subBtn.href = `${repoUrl}/issues/new?template=submit-plugin.yml`;

  try {
    const res = await fetch("downloads/api.json");
    if (!res.ok) throw new Error("Failed to load api.json");
    state.api = await res.json();
  } catch (err) {
    const list = document.getElementById("apiReferenceList");
    if (list) {
      list.innerHTML = `<div class="empty-state">Could not load API reference (${err.message}).</div>`;
    }
    return;
  }

  const vTag = document.getElementById("versionTag");
  if (vTag && state.api.version) vTag.textContent = `v${state.api.version}`;

  const totalFuncs = state.api.namespaces.reduce((acc, ns) => acc + ns.functions.length, 0);
  const statsBadge = document.getElementById("apiStatsBadge");
  if (statsBadge) {
    statsBadge.textContent = `${state.api.namespaces.length} Namespaces | ${totalFuncs} Registered Functions`;
  }

  renderCallbacksAndTypes();
  renderNamespaceFilters();
  renderApiList();

  const searchInput = document.getElementById("apiSearch");
  if (searchInput) {
    searchInput.addEventListener("input", (e) => {
      state.searchQuery = e.target.value;
      renderApiList();
    });
  }
}

init();
