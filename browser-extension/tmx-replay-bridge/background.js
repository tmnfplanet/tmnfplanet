const BRIDGE_BASE = "http://127.0.0.1:27182";
const TMX_BASE = "https://tmnf.exchange";
const POLL_INTERVAL_MS = 2500;

let pollTimer = null;
let isProcessingJob = false;
let lastGameConnected = false;
let lastTmxCheckAt = 0;
let cachedTmxUser = "";
let cachedTmxLoggedIn = false;

function decodeHtmlEntities(str) {
  if (!str) return "";
  return str
    .replace(/&amp;/g, "&")
    .replace(/&lt;/g, "<")
    .replace(/&gt;/g, ">")
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'")
    .replace(/&#x27;/g, "'")
    .replace(/&nbsp;/g, " ");
}

function stripTags(html) {
  return decodeHtmlEntities(html.replace(/<[^>]*>/g, " ").replace(/\s+/g, " ").trim());
}

async function getConfig() {
  const data = await chrome.storage.local.get({
    enabled: true,
    token: "",
    lastStatus: "Idle. Enter pairing token from TMNFPlanet Leaderboard.",
    lastStatusOk: true,
    tmxLoggedIn: false,
    tmxUser: "",
    gameConnected: false
  });
  return data;
}

async function saveStatus(patch) {
  await chrome.storage.local.set(patch);
}

function isGenericTmxLabel(name) {
  const low = (name || "").trim().toLowerCase();
  return !low || low === "profile" || low === "my profile" || low === "account" ||
    low === "settings" || low === "sign in" || low === "login" || low === "frontpage";
}

async function fetchTmxUsernameById(uid) {
  try {
    const apiResp = await fetch(`${TMX_BASE}/api/users?id=${encodeURIComponent(uid)}&fields=UserId,Name`, {
      cache: "no-store"
    });
    if (apiResp.ok) {
      const data = await apiResp.json();
      const name = data && Array.isArray(data.Results) && data.Results[0] && data.Results[0].Name
        ? String(data.Results[0].Name).trim()
        : "";
      if (!isGenericTmxLabel(name)) {
        return name;
      }
    }
  } catch (_) {}
  return "";
}

async function checkTmxSession(force = false) {
  const now = Date.now();
  if (!force && now - lastTmxCheckAt < 30000 && cachedTmxUser && !isGenericTmxLabel(cachedTmxUser)) {
    return { loggedIn: cachedTmxLoggedIn, user: cachedTmxUser };
  }
  lastTmxCheckAt = now;
  try {
    const resp = await fetch(`${TMX_BASE}/`, { credentials: "include", cache: "no-store" });
    const html = await resp.text();
    const uidMatch = html.match(/data-userid="(\d+)"/i);
    if (uidMatch && uidMatch[1]) {
      const uid = uidMatch[1];
      cachedTmxLoggedIn = true;
      const resolved = await fetchTmxUsernameById(uid);
      cachedTmxUser = resolved || `TMX User #${uid}`;
    } else {
      cachedTmxLoggedIn = false;
      cachedTmxUser = "";
    }
  } catch (err) {
    // Keep prior cached session on transient network error
  }
  await saveStatus({ tmxLoggedIn: cachedTmxLoggedIn, tmxUser: cachedTmxUser });
  return { loggedIn: cachedTmxLoggedIn, user: cachedTmxUser };
}

async function postJobResult(jobId, token, payload) {
  try {
    await fetch(`${BRIDGE_BASE}/job/${jobId}/result`, {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        "X-Bridge-Token": token
      },
      body: JSON.stringify(payload)
    });
  } catch (_) {
    // Game may have closed
  }
}

function parseAttr(tag, attrName) {
  const re = new RegExp(`\\b${attrName}\\s*=\\s*(?:"([^"]*)"|'([^']*)'|([^\\s>]+))`, "i");
  const m = tag.match(re);
  if (!m) return "";
  return decodeHtmlEntities(m[1] ?? m[2] ?? m[3] ?? "");
}

function extractInlineUploadUrl(html, pageUrl) {
  const scriptRegex = /<script\b(?![^>]*\bsrc=)[^>]*>([\s\S]*?)<\/script>/gi;
  let sm;
  while ((sm = scriptRegex.exec(html)) !== null) {
    const body = sm[1] || "";
    const fetchMatch = body.match(/fetch\s*\(\s*["'`]([^"'`]+)["'`]/i);
    if (fetchMatch && fetchMatch[1] && /replay|upload/i.test(fetchMatch[1])) {
      try {
        return new URL(fetchMatch[1], pageUrl).toString();
      } catch (_) {}
    }
    const urlMatch = body.match(/["'`](\/(?:api\/)?[a-z0-9/_-]*(?:replay|upload)[a-z0-9/_-]*)["'`]/i);
    if (urlMatch && urlMatch[1]) {
      try {
        return new URL(urlMatch[1], pageUrl).toString();
      } catch (_) {}
    }
  }
  return pageUrl;
}

function parseUploadForm(html, pageUrl) {
  const bodyTokenMatch = html.match(/data-antiforgery="([^"]+)"/i);
  let bodyToken = bodyTokenMatch ? decodeHtmlEntities(bodyTokenMatch[1]) : "";

  const formRegex = /<form\b[^>]*>[\s\S]*?<\/form>/gi;
  let chosenForm = "";
  let match;
  while ((match = formRegex.exec(html)) !== null) {
    if (/type\s*=\s*["']?file["']?/i.test(match[0])) {
      chosenForm = match[0];
      break;
    }
  }

  if (chosenForm) {
    const openTagMatch = chosenForm.match(/<form\b[^>]*>/i);
    const rawAction = openTagMatch ? parseAttr(openTagMatch[0], "action") : "";
    const actionUrl = rawAction ? new URL(rawAction, pageUrl).toString() : pageUrl;

    const hiddenFields = [];
    let fileFieldName = "";

    const inputRegex = /<input\b[^>]*>/gi;
    let im;
    while ((im = inputRegex.exec(chosenForm)) !== null) {
      const tag = im[0];
      const type = (parseAttr(tag, "type") || "text").toLowerCase();
      const name = parseAttr(tag, "name");
      const value = parseAttr(tag, "value");
      if (!name) continue;
      if (type === "file") {
        if (!fileFieldName) fileFieldName = name;
      } else if (type === "hidden") {
        hiddenFields.push({ name, value });
        if (name === "__RequestVerificationToken" && !bodyToken && value) {
          bodyToken = value;
        }
      }
    }

    return {
      actionUrl,
      fileFieldName: fileFieldName || "ReplayFile",
      hiddenFields,
      bodyToken
    };
  }

  // TMX renders <input type="file" name="ReplayFile"> outside a <form> tag and submits via FormData POST.
  let standaloneFileField = "";
  let hiddenAntiForgery = "";
  const allInputs = /<input\b[^>]*>/gi;
  let im;
  while ((im = allInputs.exec(html)) !== null) {
    const tag = im[0];
    const type = (parseAttr(tag, "type") || "text").toLowerCase();
    const name = parseAttr(tag, "name");
    const value = parseAttr(tag, "value");
    if (type === "file" && !standaloneFileField) {
      standaloneFileField = name || "ReplayFile";
    } else if (type === "hidden" && name === "__RequestVerificationToken" && value && !hiddenAntiForgery) {
      hiddenAntiForgery = value;
    }
  }

  if (!standaloneFileField) return null;

  const tokenVal = bodyToken || hiddenAntiForgery;
  const hiddenFields = [];
  if (tokenVal) {
    hiddenFields.push({ name: "__RequestVerificationToken", value: tokenVal });
  }

  return {
    actionUrl: extractInlineUploadUrl(html, pageUrl),
    // TMX's ASP.NET Core /replayupload/{trackId} endpoint binds the uploaded file parameter as "file"
    fileFieldName: "file",
    hiddenFields,
    bodyToken: tokenVal
  };
}

function extractTmxError(html) {
  const patterns = [
    /<div[^>]*class="[^"]*validation-summary-errors[^"]*"[^>]*>([\s\S]*?)<\/div>/i,
    /<div[^>]*class="[^"]*alert-danger[^"]*"[^>]*>([\s\S]*?)<\/div>/i,
    /<span[^>]*class="[^"]*field-validation-error[^"]*"[^>]*>([\s\S]*?)<\/span>/i
  ];
  for (const re of patterns) {
    const m = html.match(re);
    if (m && m[1]) {
      const cleaned = stripTags(m[1]);
      if (cleaned) return cleaned;
    }
  }
  return "";
}

function normalizeUrlForMatch(rawUrl) {
  try {
    const u = new URL(rawUrl);
    return `${u.origin}${u.pathname.replace(/\/+$/, "").toLowerCase()}`;
  } catch (_) {
    return (rawUrl || "").replace(/\/+$/, "").toLowerCase();
  }
}

async function openUrlInBrowserTab(url, reuseExisting = false) {
  let normalWindows = [];
  try {
    normalWindows = await chrome.windows.getAll({ populate: true, windowTypes: ["normal"] });
  } catch (_) {
    normalWindows = [];
  }

  if (reuseExisting && normalWindows.length > 0) {
    const targetNorm = normalizeUrlForMatch(url);
    for (const win of normalWindows) {
      const tabs = Array.isArray(win.tabs) ? win.tabs : [];
      const existing = tabs.find((t) => {
        const candidate = t.url || t.pendingUrl || "";
        return candidate && normalizeUrlForMatch(candidate) === targetNorm;
      });
      if (existing && typeof existing.id === "number") {
        try {
          await chrome.tabs.update(existing.id, { active: true });
          if (typeof win.id === "number") {
            await chrome.windows.update(win.id, { focused: true });
          }
          return existing;
        } catch (_) {
          // Fall through to creating a tab/window
        }
      }
    }
  }

  const targetWin = normalWindows.find((w) => w.focused) || normalWindows[0];
  if (targetWin && typeof targetWin.id === "number") {
    try {
      const tab = await chrome.tabs.create({ windowId: targetWin.id, url, active: true });
      try {
        await chrome.windows.update(targetWin.id, { focused: true });
      } catch (_) {}
      return tab;
    } catch (_) {
      // Fall through to creating a new normal window
    }
  }

  // No normal browser window is open (e.g. browser closed / Edge background or standalone sidebar mode):
  // create a new normal browser window instead of calling chrome.tabs.create directly.
  const win = await chrome.windows.create({ url, focused: true, type: "normal" });
  if (win && Array.isArray(win.tabs) && win.tabs.length > 0) {
    return win.tabs[0];
  }
  throw new Error("Could not open a browser window.");
}

async function openTabWithFilePreloaded(uploadUrl, filename, byteArray) {
  const tab = await openUrlInBrowserTab(uploadUrl, true);
  if (!tab || typeof tab.id !== "number") return;

  let injected = false;
  let cleanupTimer = null;

  const tryInject = async () => {
    if (injected) return;
    injected = true;
    if (cleanupTimer) {
      clearTimeout(cleanupTimer);
      cleanupTimer = null;
    }
    try {
      await chrome.scripting.executeScript({
        target: { tabId: tab.id },
        args: [filename, byteArray],
        func: (fname, bytes) => {
          const attach = () => {
            const input = document.querySelector('input[type="file"]');
            if (!input) return false;
            const file = new File([new Uint8Array(bytes)], fname, { type: "application/octet-stream" });
            const dt = new DataTransfer();
            dt.items.add(file);
            input.files = dt.files;
            input.dispatchEvent(new Event("change", { bubbles: true }));
            return true;
          };
          if (!attach()) {
            let attempts = 0;
            const timer = setInterval(() => {
              attempts++;
              if (attach() || attempts >= 20) clearInterval(timer);
            }, 250);
          }
        }
      });
    } catch (_) {
      // User can still pick file manually if scripting fails
    }
  };

  if (tab.status === "complete") {
    await tryInject();
    return;
  }

  const listener = async (tabId, changeInfo) => {
    if (tabId !== tab.id || changeInfo.status !== "complete") return;
    chrome.tabs.onUpdated.removeListener(listener);
    await tryInject();
  };
  chrome.tabs.onUpdated.addListener(listener);

  cleanupTimer = setTimeout(() => {
    chrome.tabs.onUpdated.removeListener(listener);
  }, 15000);

  // Guard against the tab completing before the listener was attached
  try {
    const latest = await chrome.tabs.get(tab.id);
    if (latest && latest.status === "complete") {
      chrome.tabs.onUpdated.removeListener(listener);
      await tryInject();
    }
  } catch (_) {}
}

async function processJob(job, token) {
  isProcessingJob = true;
  const uploadUrl = `${TMX_BASE}/replayupload/${job.trackId}`;
  try {
    await saveStatus({
      lastStatus: `Fetching ${job.filename} from TMNF...`,
      lastStatusOk: true
    });

    const fileResp = await fetch(`${BRIDGE_BASE}/job/${job.id}/file`, {
      headers: { "X-Bridge-Token": token }
    });
    if (!fileResp.ok) {
      throw new Error(`Could not read replay from TMNF (HTTP ${fileResp.status}).`);
    }
    const arrayBuf = await fileResp.arrayBuffer();
    const replayBlob = new Blob([arrayBuf], { type: "application/octet-stream" });

    // Load the official replay upload page using the user's active browser session
    const pageResp = await fetch(uploadUrl, {
      credentials: "include",
      cache: "no-store",
      redirect: "follow"
    });
    const pageHtml = await pageResp.text();
    const uidMatch = pageHtml.match(/data-userid="(\d+)"/i);

    if (pageResp.status === 401 || pageResp.status === 403 || !uidMatch) {
      await saveStatus({
        tmxLoggedIn: false,
        tmxUser: "",
        lastStatus: "Not signed into tmnf.exchange. Opened login tab.",
        lastStatusOk: false
      });
      await openUrlInBrowserTab(`${TMX_BASE}/trackshow/${job.trackId}`, false);
      await postJobResult(job.id, token, {
        ok: false,
        needsLogin: true,
        message: "Sign into tmnf.exchange in your browser first, then click Upload again."
      });
      return;
    }

    const sessionInfo = await checkTmxSession(true);

    // Safety guard: if TMX ever adds a CAPTCHA/Turnstile gate on replay upload,
    // never attempt to bypass it; open the real page with the file pre-attached for the user.
    if (/cf-turnstile|g-recaptcha|h-captcha|challenges\.cloudflare\.com/i.test(pageHtml)) {
      const byteArray = Array.from(new Uint8Array(arrayBuf));
      await openTabWithFilePreloaded(uploadUrl, job.filename, byteArray);
      const msg = "Verification required on tmnf.exchange. File attached in opened tab.";
      await saveStatus({ lastStatus: msg, lastStatusOk: false });
      await postJobResult(job.id, token, {
        ok: false,
        needsLogin: false,
        message: msg,
        tmxUser: sessionInfo.user
      });
      return;
    }

    const formInfo = parseUploadForm(pageHtml, pageResp.url || uploadUrl);
    if (!formInfo) {
      // Fallback: open the upload tab with the file attached so the user can submit in 1 click
      const byteArray = Array.from(new Uint8Array(arrayBuf));
      let msg = "Opened TMX upload tab with your replay attached; click Submit.";
      let statusOk = true;
      try {
        await openTabWithFilePreloaded(uploadUrl, job.filename, byteArray);
      } catch (openErr) {
        msg = `Could not open browser tab (${openErr && openErr.message ? openErr.message : String(openErr)})`;
        statusOk = false;
      }
      await saveStatus({ lastStatus: msg, lastStatusOk: statusOk });
      await postJobResult(job.id, token, {
        ok: false,
        needsLogin: false,
        message: msg,
        tmxUser: sessionInfo.user
      });
      return;
    }

    await saveStatus({
      lastStatus: `Uploading ${job.filename} to TMX #${job.trackId}...`,
      lastStatusOk: true
    });

    const formData = new FormData();
    for (const field of formInfo.hiddenFields) {
      formData.append(field.name, field.value);
    }
    formData.append(formInfo.fileFieldName, replayBlob, job.filename);

    const postHeaders = {};
    if (formInfo.bodyToken) {
      postHeaders["RequestVerificationToken"] = formInfo.bodyToken;
    }

    const submitResp = await fetch(formInfo.actionUrl, {
      method: "POST",
      body: formData,
      headers: postHeaders,
      credentials: "include",
      redirect: "follow"
    });
    const submitText = await submitResp.text();
    const finalUrl = submitResp.url || "";
    const contentType = (submitResp.headers.get("content-type") || "").toLowerCase();

    let jsonBody = null;
    if (contentType.includes("application/json") || /^\s*\{/.test(submitText)) {
      try {
        jsonBody = JSON.parse(submitText);
      } catch (_) {}
    }

    let errText = extractTmxError(submitText);
    if (!errText && jsonBody) {
      if (jsonBody.errors && typeof jsonBody.errors === "object") {
        const parts = [];
        for (const [k, v] of Object.entries(jsonBody.errors)) {
          const val = Array.isArray(v) ? v.join("; ") : String(v);
          parts.push(`${k}: ${val}`);
        }
        if (parts.length > 0) errText = parts.join(" | ");
      }
      if (!errText && typeof jsonBody.error === "string" && jsonBody.error) errText = jsonBody.error;
      else if (!errText && typeof jsonBody.Error === "string" && jsonBody.Error) errText = jsonBody.Error;
      else if (!errText && typeof jsonBody.message === "string" && jsonBody.ok === false) errText = jsonBody.message;
      else if (!errText && typeof jsonBody.Message === "string" && jsonBody.Success === false) errText = jsonBody.Message;
    }

    const redirectedToTrack = /\/trackshow\/\d+/i.test(finalUrl);
    const hasSuccessText = /replay.*uploaded|successfully uploaded|record.*submitted/i.test(submitText);
    const jsonSuccess = !!(
      jsonBody &&
      !jsonBody.errors &&
      jsonBody.ok !== false &&
      jsonBody.success !== false &&
      jsonBody.Success !== false
    );
    const okEmpty = submitResp.ok && !errText && (submitText.trim() === "" || submitResp.status === 201 || submitResp.status === 204);

    if (submitResp.ok && !errText && (redirectedToTrack || jsonSuccess || hasSuccessText || okEmpty)) {
      const okMsg = `Uploaded ${job.filename} to TMX #${job.trackId}!`;
      await saveStatus({ lastStatus: okMsg, lastStatusOk: true });
      await postJobResult(job.id, token, {
        ok: true,
        needsLogin: false,
        message: okMsg,
        tmxUser: sessionInfo.user
      });
    } else {
      const snippet = !errText && submitText
        ? stripTags(submitText).slice(0, 140)
        : "";
      const failMsg = errText
        ? `TMX rejected replay: ${errText}`
        : `Upload did not complete (HTTP ${submitResp.status}${snippet ? ": " + snippet : ""}).`;
      await saveStatus({ lastStatus: failMsg, lastStatusOk: false });
      await postJobResult(job.id, token, {
        ok: false,
        needsLogin: false,
        message: failMsg,
        tmxUser: sessionInfo.user
      });
    }
  } catch (err) {
    const msg = `Bridge upload error: ${err && err.message ? err.message : String(err)}`;
    await saveStatus({ lastStatus: msg, lastStatusOk: false });
    await postJobResult(job.id, token, {
      ok: false,
      needsLogin: false,
      message: msg
    });
  } finally {
    isProcessingJob = false;
  }
}

async function pollOnce() {
  if (isProcessingJob) return;
  const cfg = await getConfig();
  if (!cfg.enabled || !cfg.token || cfg.token.trim().length < 16) {
    if (lastGameConnected) {
      lastGameConnected = false;
      await saveStatus({ gameConnected: false });
    }
    return;
  }

  const token = cfg.token.trim();
  const headers = { "X-Bridge-Token": token };
  const storedValidUser = (cfg.tmxLoggedIn && cfg.tmxUser && !isGenericTmxLabel(cfg.tmxUser) && !/^tmx user #/i.test(cfg.tmxUser))
    ? cfg.tmxUser
    : "";
  const effectiveTmxUser = (cachedTmxUser && !isGenericTmxLabel(cachedTmxUser)) ? cachedTmxUser : storedValidUser;
  if (effectiveTmxUser) {
    headers["X-Tmx-User"] = effectiveTmxUser;
  }

  try {
    const resp = await fetch(`${BRIDGE_BASE}/poll`, {
      method: "GET",
      headers,
      cache: "no-store"
    });
    if (resp.status === 403) {
      lastGameConnected = false;
      await saveStatus({
        gameConnected: false,
        lastStatus: "Invalid pairing token. Copy the token from TMNFPlanet Leaderboard.",
        lastStatusOk: false
      });
      return;
    }
    if (!resp.ok) {
      throw new Error(`HTTP ${resp.status}`);
    }
    const data = await resp.json();
    if (!lastGameConnected) {
      lastGameConnected = true;
      await saveStatus({ gameConnected: true });
      checkTmxSession(true);
    } else if (!cachedTmxUser || isGenericTmxLabel(cachedTmxUser)) {
      checkTmxSession(false);
    }
    if (data && data.job && data.job.id) {
      await processJob(data.job, token);
    }
  } catch (_) {
    if (lastGameConnected) {
      lastGameConnected = false;
      await saveStatus({ gameConnected: false });
    }
  }
}

function startPollingLoop() {
  if (pollTimer) clearInterval(pollTimer);
  pollTimer = setInterval(pollOnce, POLL_INTERVAL_MS);
  chrome.alarms.create("bridge_keepalive", { periodInMinutes: 0.5 });
  pollOnce();
}

chrome.runtime.onInstalled.addListener(() => {
  startPollingLoop();
});

chrome.runtime.onStartup.addListener(() => {
  startPollingLoop();
});

chrome.alarms.onAlarm.addListener((alarm) => {
  if (alarm.name === "bridge_keepalive") {
    if (!pollTimer) {
      startPollingLoop();
    } else {
      pollOnce();
    }
  }
});

chrome.runtime.onMessage.addListener((msg, _sender, sendResponse) => {
  if (msg && msg.type === "refresh") {
    (async () => {
      await checkTmxSession(true);
      await pollOnce();
      const cfg = await getConfig();
      sendResponse(cfg);
    })();
    return true;
  }
  if (msg && msg.type === "config_updated") {
    startPollingLoop();
    sendResponse({ ok: true });
    return false;
  }
  return false;
});

startPollingLoop();
