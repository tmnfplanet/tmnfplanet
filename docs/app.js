// TMNFPlanet GitHub Pages site logic + client-side custom ZIP bundle builder

const state = {
  manifest: null,
  config: { githubRepo: "", releaseTag: "latest" },
  activeCategory: "All",
  searchQuery: "",
  selectedIds: new Set()
};

function formatBytes(bytes) {
  if (!Number.isFinite(bytes) || bytes <= 0) return "";
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function detectGithubRepo(configRepo) {
  if (configRepo && configRepo.includes("/")) {
    return configRepo.trim();
  }
  const host = window.location.hostname;
  if (host.endsWith(".github.io")) {
    const owner = host.slice(0, -".github.io".length);
    const parts = window.location.pathname.split("/").filter(Boolean);
    const repo = parts.length > 0 && !parts[0].endsWith(".html") ? parts[0] : `${owner}.github.io`;
    return `${owner}/${repo}`;
  }
  return "";
}

function setHref(id, url) {
  const el = document.getElementById(id);
  if (el && url) el.href = url;
}

async function resolveGithubLinks(version) {
  const repo = detectGithubRepo(state.config.githubRepo);
  if (!repo) {
    const note = document.getElementById("releaseStatusNote");
    if (note) {
      note.textContent = "Preview mode: GitHub Release download links activate automatically once published to GitHub Pages.";
    }
    return;
  }

  const repoUrl = `https://github.com/${repo}`;
  const releasesUrl = `${repoUrl}/releases`;
  const latestUrl = `${repoUrl}/releases/latest`;
  const fullFallback = `${repoUrl}/releases/latest/download/TMNFPlanet-Full-v${version}.zip`;
  const coreFallback = `${repoUrl}/releases/latest/download/TMNFPlanet-Core-v${version}.zip`;

  setHref("navGithubLink", repoUrl);
  setHref("footerGithubLink", repoUrl);
  setHref("footerReleasesLink", releasesUrl);
  setHref("releasesLinkBtn", releasesUrl);
  setHref("submitPluginBtn", `${repoUrl}/issues/new?template=submit-plugin.yml`);
  setHref("requestPluginBtn", `${repoUrl}/issues/new?template=request-plugin.yml`);
  setHref("pluginGuideBtn", `${repoUrl}/blob/main/CONTRIBUTING.md`);
  setHref("downloadFullBtn", fullFallback);
  setHref("cardFullDownload", fullFallback);
  setHref("cardCoreDownload", coreFallback);

  // Query GitHub Releases API to get exact latest asset URLs and sizes
  try {
    const res = await fetch(`https://api.github.com/repos/${repo}/releases/latest`, {
      headers: { Accept: "application/vnd.github+json" }
    });
    if (!res.ok) {
      setHref("downloadFullBtn", latestUrl);
      setHref("cardFullDownload", latestUrl);
      setHref("cardCoreDownload", latestUrl);
      return;
    }
    const rel = await res.json();
    const assets = Array.isArray(rel.assets) ? rel.assets : [];
    const fullAsset = assets.find((a) => /TMNFPlanet-Full.*\.zip$/i.test(a.name));
    const coreAsset = assets.find((a) => /TMNFPlanet-Core.*\.zip$/i.test(a.name));

    if (rel.tag_name) {
      const vTag = document.getElementById("versionTag");
      if (vTag) vTag.textContent = rel.tag_name;
    }
    if (fullAsset) {
      setHref("downloadFullBtn", fullAsset.browser_download_url);
      setHref("cardFullDownload", fullAsset.browser_download_url);
      const btn = document.getElementById("cardFullDownload");
      if (btn) btn.textContent = `Download Full Bundle (${formatBytes(fullAsset.size)})`;
    }
    if (coreAsset) {
      setHref("cardCoreDownload", coreAsset.browser_download_url);
      const btn = document.getElementById("cardCoreDownload");
      if (btn) btn.textContent = `Download Core (${formatBytes(coreAsset.size)})`;
    }
  } catch {
    // Keep fallback direct release URLs
  }
}

function categoryClass(cat) {
  return String(cat || "utilities").toLowerCase().replace(/[^a-z0-9]+/g, "-");
}

function createPluginCard(plugin, { selectable }) {
  const card = document.createElement("article");
  card.className = "plugin-card";
  if (selectable && state.selectedIds.has(plugin.id)) {
    card.classList.add("selected");
  }

  const head = document.createElement("div");
  head.className = "plugin-head";

  if (selectable) {
    const label = document.createElement("label");
    label.className = "plugin-select-label";

    const cb = document.createElement("input");
    cb.type = "checkbox";
    cb.checked = state.selectedIds.has(plugin.id);
    cb.setAttribute("aria-label", `Select ${plugin.name}`);
    cb.addEventListener("change", () => {
      if (cb.checked) state.selectedIds.add(plugin.id);
      else state.selectedIds.delete(plugin.id);
      card.classList.toggle("selected", cb.checked);
      updateSelectionBar();
    });

    const titleWrap = document.createElement("div");
    const h3 = document.createElement("h3");
    h3.className = "plugin-title";
    h3.textContent = plugin.name;

    const meta = document.createElement("div");
    meta.className = "plugin-meta";
    meta.textContent = `v${plugin.version} by ${plugin.author}`;

    titleWrap.append(h3, meta);
    label.append(cb, titleWrap);
    head.append(label);
  } else {
    const titleWrap = document.createElement("div");
    const h3 = document.createElement("h3");
    h3.className = "plugin-title";
    h3.textContent = plugin.name;

    const meta = document.createElement("div");
    meta.className = "plugin-meta";
    meta.textContent = `v${plugin.version}`;

    titleWrap.append(h3, meta);
    head.append(titleWrap);
  }

  const badgeGroup = document.createElement("div");
  badgeGroup.className = "badge-group";

  const badge = document.createElement("span");
  badge.className = `badge ${categoryClass(plugin.category)}`;
  badge.textContent = plugin.category;
  badgeGroup.append(badge);

  if (plugin.official === false) {
    const commBadge = document.createElement("span");
    commBadge.className = "badge community";
    commBadge.textContent = "Community";
    badgeGroup.append(commBadge);
  }

  head.append(badgeGroup);

  const desc = document.createElement("p");
  desc.className = "plugin-desc";
  desc.textContent = plugin.description;

  const footer = document.createElement("div");
  footer.className = "plugin-footer";

  const sizeEl = document.createElement("span");
  sizeEl.className = "plugin-size";
  sizeEl.textContent = formatBytes(plugin.zipBytes);

  const dl = document.createElement("a");
  dl.className = "btn btn-secondary btn-sm";
  dl.href = plugin.zipUrl;
  dl.download = `${plugin.id}.zip`;
  dl.textContent = "Download .zip";

  footer.append(sizeEl, dl);
  card.append(head, desc, footer);
  return card;
}

function getFilteredPlugins() {
  if (!state.manifest) return [];
  const q = state.searchQuery.trim().toLowerCase();
  return state.manifest.plugins.filter((p) => {
    if (state.activeCategory !== "All" && p.category !== state.activeCategory) {
      return false;
    }
    if (!q) return true;
    const hay = `${p.name} ${p.id} ${p.category} ${p.description}`.toLowerCase();
    return hay.includes(q);
  });
}

function renderPluginsPage() {
  const grid = document.getElementById("pluginsGrid");
  if (!grid || !state.manifest) return;

  const filtered = getFilteredPlugins();
  grid.replaceChildren();

  if (filtered.length === 0) {
    const empty = document.createElement("div");
    empty.className = "empty-state";
    empty.style.gridColumn = "1 / -1";
    empty.textContent = "No plugins match your search. Try a different keyword or category.";
    grid.append(empty);
  } else {
    for (const plugin of filtered) {
      grid.append(createPluginCard(plugin, { selectable: true }));
    }
  }
  updateSelectionBar();
}

function updateSelectionBar() {
  const status = document.getElementById("selectionStatus");
  const clearBtn = document.getElementById("clearSelectionBtn");
  const dlBtn = document.getElementById("downloadSelectedBtn");
  if (!status || !clearBtn || !dlBtn) return;

  const count = state.selectedIds.size;
  if (count === 0) {
    status.textContent = "Select plugins to create a custom bundle, or download all plugins at once.";
    clearBtn.disabled = true;
    dlBtn.disabled = true;
    dlBtn.textContent = "Download Selected (.zip)";
  } else {
    status.textContent = `${count} plugin${count === 1 ? "" : "s"} selected for your custom bundle.`;
    clearBtn.disabled = false;
    dlBtn.disabled = false;
    dlBtn.textContent = `Download Selected (${count})`;
  }
}

function renderCategories() {
  const wrap = document.getElementById("categoryFilters");
  if (!wrap || !state.manifest) return;

  const counts = new Map();
  for (const p of state.manifest.plugins) {
    counts.set(p.category, (counts.get(p.category) || 0) + 1);
  }
  const categories = ["All", ...Array.from(counts.keys()).sort()];
  wrap.replaceChildren();

  for (const cat of categories) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "pill";
    const total = cat === "All" ? state.manifest.plugins.length : counts.get(cat);
    btn.textContent = `${cat} (${total})`;
    btn.setAttribute("aria-pressed", String(state.activeCategory === cat));
    btn.addEventListener("click", () => {
      state.activeCategory = cat;
      renderCategories();
      renderPluginsPage();
    });
    wrap.append(btn);
  }
}

function renderFeaturedHome() {
  const grid = document.getElementById("featuredPluginsGrid");
  if (!grid || !state.manifest) return;

  const preferredOrder = [
    "Dashboard",
    "UltimateMedalsExtended",
    "Leaderboard",
    "GhostsPlusPlus",
    "ManiaExchange",
    "SpeedSplits"
  ];
  const byId = new Map(state.manifest.plugins.map((p) => [p.id, p]));
  const featured = preferredOrder.map((id) => byId.get(id)).filter(Boolean);

  grid.replaceChildren();
  for (const plugin of featured) {
    grid.append(createPluginCard(plugin, { selectable: false }));
  }

  const metaEl = document.getElementById("fullBundleMeta");
  if (metaEl) {
    metaEl.textContent = `dinput8.dll + all ${state.manifest.plugins.length} public plugins + TMX Replay Bridge`;
  }
}

// ---------------------------------------------------------------------------
// Minimal zero-dependency ZIP (STORE method) builder for custom plugin packs
// ---------------------------------------------------------------------------
const crcTable = (() => {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) {
      c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
    }
    table[i] = c >>> 0;
  }
  return table;
})();

function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) {
    c = crcTable[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  }
  return (c ^ 0xffffffff) >>> 0;
}

function buildStoreZip(entries) {
  const encoder = new TextEncoder();
  const localParts = [];
  const centralParts = [];
  let offset = 0;

  for (const entry of entries) {
    const nameBytes = encoder.encode(entry.path);
    const data = entry.data;
    const crc = crc32(data);

    const localHeader = new ArrayBuffer(30 + nameBytes.length);
    const lv = new DataView(localHeader);
    lv.setUint32(0, 0x04034b50, true);
    lv.setUint16(4, 20, true);
    lv.setUint16(6, 0x0800, true); // UTF-8
    lv.setUint16(8, 0, true);      // STORE
    lv.setUint16(10, 0, true);
    lv.setUint16(12, 0, true);
    lv.setUint32(14, crc, true);
    lv.setUint32(18, data.length, true);
    lv.setUint32(22, data.length, true);
    lv.setUint16(26, nameBytes.length, true);
    lv.setUint16(28, 0, true);
    new Uint8Array(localHeader, 30).set(nameBytes);

    localParts.push(new Uint8Array(localHeader), data);

    const centralHeader = new ArrayBuffer(46 + nameBytes.length);
    const cv = new DataView(centralHeader);
    cv.setUint32(0, 0x02014b50, true);
    cv.setUint16(4, 20, true);
    cv.setUint16(6, 20, true);
    cv.setUint16(8, 0x0800, true);
    cv.setUint16(10, 0, true);
    cv.setUint16(12, 0, true);
    cv.setUint16(14, 0, true);
    cv.setUint32(16, crc, true);
    cv.setUint32(20, data.length, true);
    cv.setUint32(24, data.length, true);
    cv.setUint16(28, nameBytes.length, true);
    cv.setUint16(30, 0, true);
    cv.setUint16(32, 0, true);
    cv.setUint16(34, 0, true);
    cv.setUint16(36, 0, true);
    cv.setUint32(38, 0, true);
    cv.setUint32(42, offset, true);
    new Uint8Array(centralHeader, 46).set(nameBytes);

    centralParts.push(new Uint8Array(centralHeader));
    offset += 30 + nameBytes.length + data.length;
  }

  let centralSize = 0;
  for (const part of centralParts) centralSize += part.length;

  const eocd = new ArrayBuffer(22);
  const ev = new DataView(eocd);
  ev.setUint32(0, 0x06054b50, true);
  ev.setUint16(4, 0, true);
  ev.setUint16(6, 0, true);
  ev.setUint16(8, entries.length, true);
  ev.setUint16(10, entries.length, true);
  ev.setUint32(12, centralSize, true);
  ev.setUint32(16, offset, true);
  ev.setUint16(20, 0, true);

  return new Blob([...localParts, ...centralParts, new Uint8Array(eocd)], {
    type: "application/zip"
  });
}

async function downloadSelectedBundle() {
  if (!state.manifest || state.selectedIds.size === 0) return;

  const dlBtn = document.getElementById("downloadSelectedBtn");
  const status = document.getElementById("selectionStatus");
  const origLabel = dlBtn.textContent;
  dlBtn.disabled = true;
  dlBtn.textContent = "Building .zip...";

  try {
    const selectedPlugins = state.manifest.plugins.filter((p) => state.selectedIds.has(p.id));
    const entries = [];

    for (const plugin of selectedPlugins) {
      for (const relPath of plugin.files) {
        const res = await fetch(`downloads/raw/${plugin.id}/${relPath}`);
        if (!res.ok) throw new Error(`Failed to fetch ${plugin.id}/${relPath}`);
        const buf = new Uint8Array(await res.arrayBuffer());
        entries.push({
          path: `TMNFPlanet/Plugins/${plugin.id}/${relPath}`,
          data: buf
        });
      }
    }

    const zipBlob = buildStoreZip(entries);
    const url = URL.createObjectURL(zipBlob);
    const a = document.createElement("a");
    a.href = url;
    a.download = "TMNFPlanet-Selected-Plugins.zip";
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 4000);

    if (status) {
      status.textContent = `Downloaded custom pack with ${selectedPlugins.length} plugin${selectedPlugins.length === 1 ? "" : "s"}. Extract into your TMNF game folder.`;
    }
  } catch (err) {
    if (status) {
      status.textContent = `Could not build bundle: ${err.message}. Try downloading individual plugin zips instead.`;
    }
  } finally {
    dlBtn.disabled = state.selectedIds.size === 0;
    dlBtn.textContent = origLabel;
  }
}

async function init() {
  try {
    const cfgRes = await fetch("site-config.json");
    if (cfgRes.ok) {
      state.config = await cfgRes.json();
    }
  } catch {
    // Use defaults
  }

  try {
    const res = await fetch("downloads/plugins.json");
    if (!res.ok) throw new Error("Failed to load plugin catalog");
    state.manifest = await res.json();
  } catch (err) {
    const grid = document.getElementById("pluginsGrid") || document.getElementById("featuredPluginsGrid");
    if (grid) {
      grid.innerHTML = `<div class="empty-state" style="grid-column:1/-1">Could not load plugins catalog (${err.message}).</div>`;
    }
    return;
  }

  const vTag = document.getElementById("versionTag");
  if (vTag && state.manifest.version) {
    vTag.textContent = `v${state.manifest.version}`;
  }

  const countBadge = document.getElementById("pluginCountBadge");
  if (countBadge) {
    countBadge.textContent = `${state.manifest.plugins.length} Public Plugins Available`;
  }

  const allBtn = document.getElementById("downloadAllPluginsBtn");
  if (allBtn && state.manifest.allPluginsBytes) {
    allBtn.textContent = `Download All (${formatBytes(state.manifest.allPluginsBytes)})`;
  }

  renderFeaturedHome();
  renderCategories();
  renderPluginsPage();

  const searchInput = document.getElementById("pluginSearch");
  if (searchInput) {
    searchInput.addEventListener("input", (e) => {
      state.searchQuery = e.target.value;
      renderPluginsPage();
    });
  }

  const selectAllBtn = document.getElementById("selectAllBtn");
  if (selectAllBtn) {
    selectAllBtn.addEventListener("click", () => {
      for (const p of getFilteredPlugins()) {
        state.selectedIds.add(p.id);
      }
      renderPluginsPage();
    });
  }

  const clearBtn = document.getElementById("clearSelectionBtn");
  if (clearBtn) {
    clearBtn.addEventListener("click", () => {
      state.selectedIds.clear();
      renderPluginsPage();
    });
  }

  const dlSelectedBtn = document.getElementById("downloadSelectedBtn");
  if (dlSelectedBtn) {
    dlSelectedBtn.addEventListener("click", downloadSelectedBundle);
  }

  await resolveGithubLinks(state.manifest.version || "0.1.0");
}

init();
