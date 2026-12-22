const gameBadge = document.getElementById("gameBadge");
const tmxBadge = document.getElementById("tmxBadge");
const enabledChk = document.getElementById("enabledChk");
const tokenInput = document.getElementById("tokenInput");
const saveBtn = document.getElementById("saveBtn");
const loginBtn = document.getElementById("loginBtn");
const statusText = document.getElementById("statusText");

function renderState(cfg) {
  enabledChk.checked = !!cfg.enabled;
  if (document.activeElement !== tokenInput) {
    tokenInput.value = cfg.token || "";
  }

  if (cfg.gameConnected) {
    gameBadge.textContent = "Connected";
    gameBadge.className = "badge ok";
  } else if (!cfg.token) {
    gameBadge.textContent = "Needs Token";
    gameBadge.className = "badge warn";
  } else {
    gameBadge.textContent = "Waiting for TMNF";
    gameBadge.className = "badge warn";
  }

  if (cfg.tmxLoggedIn) {
    tmxBadge.textContent = cfg.tmxUser || "Signed in";
    tmxBadge.className = "badge ok";
  } else {
    tmxBadge.textContent = "Not signed in";
    tmxBadge.className = "badge err";
  }

  statusText.textContent = cfg.lastStatus || "Idle.";
}

async function refresh() {
  const cfg = await chrome.storage.local.get({
    enabled: true,
    token: "",
    lastStatus: "Idle.",
    tmxLoggedIn: false,
    tmxUser: "",
    gameConnected: false
  });
  renderState(cfg);
  chrome.runtime.sendMessage({ type: "refresh" }, (updated) => {
    if (!chrome.runtime.lastError && updated) {
      renderState(updated);
    }
  });
}

saveBtn.addEventListener("click", async () => {
  await chrome.storage.local.set({
    enabled: enabledChk.checked,
    token: tokenInput.value.trim(),
    lastStatus: "Saved settings. Connecting to TMNFPlanet..."
  });
  chrome.runtime.sendMessage({ type: "config_updated" }, () => {
    setTimeout(refresh, 400);
  });
});

enabledChk.addEventListener("change", async () => {
  await chrome.storage.local.set({ enabled: enabledChk.checked });
  chrome.runtime.sendMessage({ type: "config_updated" });
});

loginBtn.addEventListener("click", () => {
  chrome.tabs.create({ url: "https://tmnf.exchange/", active: true });
});

refresh();
